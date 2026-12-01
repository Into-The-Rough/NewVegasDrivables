"""Bake measured tyre support hulls and a private burnout smoke emitter."""
import argparse
import numpy as np
from scipy.spatial import ConvexHull
from pyffi.formats.nif import NifFormat as N
from author_motorcycle_mudguard import TARGET, load, find, parent, points
from build_small_plane_effects import system, node, BSA
from bsa_archive import BSAReader

MARKER = b"DrvMotorcycleContact"
SOURCE = b"DrvMotorcycleBurnout"
SYSTEM = b"MotorcycleBurnoutSmoke"
MAX_POINTS = 1024


def author(root):
    for wheel_name, shape_name in ((b"WheelFL", b"Moto_Wheel_Front_"),
                                   (b"WheelRL", b"Moto_Wheel_Rear_")):
        wheel = find(root, wheel_name)
        for child in list(wheel.children):
            if child and child.name == MARKER:
                wheel.remove_child(child)
        vertices = points(find(root, shape_name), wheel)
        hull = vertices[ConvexHull(vertices).vertices]
        assert len(hull) <= MAX_POINTS
        marker = node(MARKER.decode())
        extra = N.NiFloatsExtraData()
        extra.name = b"TyreHullXYZ"
        extra.num_floats = hull.size
        extra.data.update_size()
        for i, value in enumerate(hull.ravel()):
            extra.data[i] = float(value)
        marker.add_extra_data(extra)
        wheel.add_child(marker)
    rear_parent = parent(root, find(root, b"WheelRL"))
    for child in list(rear_parent.children):
        if child and child.name == SOURCE:
            rear_parent.remove_child(child)
    source = node(SOURCE.decode())
    donor = BSAReader(BSA).extract(r"meshes\vehicles\vertibirdencount01.nif")
    smoke = system(donor, b"pTornadoWisps", SYSTEM.decode(), source, True)
    smoke.data.bs_max_vertices = 160
    emitter, = [m for m in smoke.modifiers if isinstance(m, N.NiPSysEmitter)]
    emitter.width, emitter.height, emitter.depth = 14, 14, 2
    emitter.speed, emitter.speed_variation = 22, 8
    emitter.declination, emitter.declination_variation = 0, .9
    emitter.planar_angle_variation = np.pi
    emitter.initial_radius, emitter.radius_variation = 24, 6
    emitter.life_span, emitter.life_span_variation = 2.8, .4
    radius = N.NiPSysEmitterInitialRadiusCtlr()
    radius.flags = 72
    radius.frequency = 1
    radius.start_time, radius.stop_time = 0, 3600
    radius.target = smoke
    radius.modifier_name = emitter.name
    radius.interpolator = N.NiFloatInterpolator()
    radius.interpolator.float_value = emitter.initial_radius
    radius.next_controller = smoke.controller.next_controller
    smoke.controller.next_controller = radius
    for modifier in smoke.modifiers:
        if isinstance(modifier, N.NiPSysGrowFadeModifier):
            modifier.grow_time, modifier.fade_time, modifier.base_scale = .2, 1.3, 1.5
        if isinstance(modifier, N.BSPSysSimpleColorModifier):
            modifier.fade_in_percent, modifier.fade_out_percent = .08, .45
            for i, color in enumerate(modifier.colors):
                color.r = color.g = color.b = .78
                color.a = .65 if i < 2 else 0
    rear_parent.add_child(source)


def validate(root):
    for wheel_name, shape_name in ((b"WheelFL", b"Moto_Wheel_Front_"),
                                   (b"WheelRL", b"Moto_Wheel_Rear_")):
        wheel = find(root, wheel_name)
        marker = find(wheel, MARKER)
        assert parent(root, marker) is wheel and marker.get_transform().is_identity()
        extra, = marker.get_extra_datas()
        hull = np.array(list(extra.data)).reshape(-1, 3)
        assert len(hull) <= MAX_POINTS and np.isfinite(hull).all()
        mesh = points(find(root, shape_name), wheel)
        rng = np.random.default_rng(41)
        for axis in np.vstack((np.eye(3), -np.eye(3), rng.normal(size=(300, 3)))):
            axis /= np.linalg.norm(axis)
            assert abs((hull @ axis).min() - (mesh @ axis).min()) < .001
    source = find(root, SOURCE)
    smoke = find(source, SYSTEM)
    assert parent(root, source) is parent(root, find(root, b"WheelRL"))
    assert smoke.world_space and smoke.data.bs_max_vertices == 160
    assert smoke.controller.interpolator.float_value == 0
    assert smoke.controller.interpolator.data is None
    radius = smoke.controller.next_controller
    assert isinstance(radius, N.NiPSysEmitterInitialRadiusCtlr)
    assert radius.target is smoke and radius.interpolator.data is None
    assert radius.interpolator.float_value == 24
    assert isinstance(radius.next_controller, N.NiPSysUpdateCtlr)
    emitter, = [m for m in smoke.modifiers if isinstance(m, N.NiPSysEmitter)]
    assert radius.modifier_name == emitter.name
    assert emitter.emitter_object is source
    assert emitter.life_span + emitter.life_span_variation < 3.21


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    data = load(TARGET)
    if not args.check:
        author(data.roots[0])
        with TARGET.open("wb") as stream:
            data.write(stream)
    validate(load(TARGET).roots[0])
    print("motorcycle tyre hulls and bounded burnout emitter: PASS")
