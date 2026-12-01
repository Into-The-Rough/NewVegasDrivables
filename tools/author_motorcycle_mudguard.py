"""Give the motorcycle mudguard a translation-only suspension follower."""

import argparse
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat

ROOT = Path(__file__).resolve().parents[1]
TARGET = ROOT / "mod/meshes/drivables/motorcycle/motorcycle_onebody.nif"
GUARD = b"DrvMotorcycleMudguard"
SHAPE = b"Anims_Steer_Fendr_2"
LAMPS = (b"Anims_Steer_FrontLamp_2_", b"70_LightReflectors_Right_Turn_Lamp",
         b"70_LightReflectors_Right_Turn_Lamp_Glow_")
#the tyre's outer ring is centred here in the donor wheel's local x/z plane
AXLE_CENTRE = (0.29218, 0, -0.79530)


def load(path):
    data = NifFormat.Data()
    with path.open("rb") as stream:
        data.read(stream)
    return data


def find(root, name):
    hits = [n for n in root.tree() if getattr(n, "name", None) == name]
    assert len(hits) == 1, (name, len(hits))
    return hits[0]


def parent(root, child):
    return next(n for n in root.tree() if child in getattr(n, "children", []))


def points(shape, root):
    matrix = np.array(shape.get_transform(root).as_list())
    vertices = np.array([v.as_list() + [1] for v in shape.data.vertices])
    return (vertices @ matrix)[:, :3]


def author(root):
    if any(getattr(n, "name", None) == GUARD for n in root.tree()):
        attach_lamp(root)
        validate(root)
        return
    wheel = find(root, b"WheelFL")
    steer = parent(root, wheel)
    shape = find(root, SHAPE)
    before = points(shape, root)
    tyre = find(root, b"Moto_Wheel_Front_")
    tyre_before = points(tyre, root)
    shift = NifFormat.Matrix44()
    shift.set_identity()
    shift.m_41, shift.m_42, shift.m_43 = AXLE_CENTRE
    for child in wheel.children:
        child.set_transform(child.get_transform() * shift.get_inverse())
    wheel.set_transform(shift * wheel.get_transform())
    assert np.allclose(points(tyre, root), tyre_before, atol=0.0001, rtol=0)
    local = shape.get_transform(steer)
    node = NifFormat.NiNode()
    node.name = GUARD
    node.flags = 14
    node.rotation.set_identity()
    node.scale = 1
    node.translation.x, node.translation.y, node.translation.z = wheel.translation.as_list()
    shape.set_transform(local * node.get_transform().get_inverse())
    parent(root, shape).remove_child(shape)
    node.add_child(shape)
    steer.set_children([node, *steer.get_children()])
    assert np.allclose(points(shape, root), before, atol=0.0001, rtol=0)
    attach_lamp(root)
    validate(root)


def attach_lamp(root):
    owner = parent(root, find(root, SHAPE))
    for name in LAMPS:
        shape = find(root, name)
        previous = parent(root, shape)
        if previous is owner:
            continue
        before = points(shape, root)
        local = shape.get_transform(root) * owner.get_transform(root).get_inverse()
        previous.remove_child(shape)
        owner.add_child(shape)
        shape.set_transform(local)
        assert np.allclose(points(shape, root), before, atol=.0001, rtol=0)


def validate(root):
    wheel = find(root, b"WheelFL")
    guard = find(root, GUARD)
    shape = find(root, SHAPE)
    steer = parent(root, wheel)
    assert parent(root, guard) is steer and steer.name == b"SteerFL"
    owner = parent(root, shape)
    if owner is not guard:
        assert owner.name == b"DrvMotorcycleMudguardDamage"
        assert owner.get_transform().is_identity() and not owner.controller
        assert list(guard.children) == [owner]
    assert list(owner.children) == [shape, *(find(root, name) for name in LAMPS)]
    assert not guard.controller
    assert not shape.controller and not shape.skin_instance
    assert np.allclose(guard.rotation.as_list(), np.eye(3), atol=0.000001)
    assert guard.scale == 1 and np.allclose(guard.translation.as_list(), wheel.translation.as_list())
    assert np.allclose(wheel.translation.as_list(), AXLE_CENTRE, atol=0.000001)
    assert guard is steer.children[0]
    for name in LAMPS:
        lamp = find(root, name)
        assert parent(root, lamp) is owner and not lamp.controller and not lamp.skin_instance


def check_motion(root):
    wheel = find(root, b"WheelFL")
    guard = find(root, GUARD)
    steer = parent(root, wheel)
    shape = find(root, SHAPE)
    lamps = [find(root, name) for name in LAMPS]
    headlight = find(root, b"Anims_Steer_FrontLamp_")
    saved = [(n, n.get_transform()) for n in (wheel, guard, steer)]
    cases = 0
    try:
        for turn in (-0.5236, 0, 0.5236):
            c, s = np.cos(turn), np.sin(turn)
            for row, values in enumerate(((c, s, 0), (-s, c, 0), (0, 0, 1)), 1):
                for col, value in enumerate(values, 1):
                    setattr(steer.rotation, f"m_{row}{col}", float(value))
            wheel.translation.z = guard.translation.z = AXLE_CENTRE[2]
            rest = points(shape, root)
            lights = [points(lamp, root) for lamp in lamps]
            main_light = points(headlight, root)
            origin = np.array(wheel.get_transform(root).get_translation().as_list())
            for travel in (-10, 0, 0.8, 5, 10):
                for angle in (0, 0.8, 2.4, 5.5):
                    c, s = np.cos(angle), np.sin(angle)
                    for row, values in enumerate(((c, 0, -s), (0, 1, 0), (s, 0, c)), 1):
                        for col, value in enumerate(values, 1):
                            setattr(wheel.rotation, f"m_{row}{col}", float(value))
                    for scale in (1, 0.82):
                        wheel.scale = scale
                        wheel.translation.z = guard.translation.z = AXLE_CENTRE[2] + travel
                        axle = np.array(wheel.get_transform(root).get_translation().as_list())
                        assert np.allclose(points(shape, root), rest + axle - origin, atol=0.0001, rtol=0)
                        for lamp, light in zip(lamps, lights):
                            assert np.allclose(points(lamp, root), light + axle - origin, atol=.0001, rtol=0)
                        assert np.allclose(points(headlight, root), main_light, atol=.0001, rtol=0)
                        cases += 1
    finally:
        for node, matrix in saved:
            node.set_transform(matrix)
    print(f"motorcycle mudguard: {cases} compression/droop, steering, spin and flat-scale poses passed")


def ray_heights(vertices, triangles, x, y):
    a, b, c = (vertices[triangles[:, i]] for i in range(3))
    denominator = (b[:, 1] - c[:, 1]) * (a[:, 0] - c[:, 0]) + (c[:, 0] - b[:, 0]) * (a[:, 1] - c[:, 1])
    valid = np.abs(denominator) > 1e-8
    a, b, c, denominator = a[valid], b[valid], c[valid], denominator[valid]
    u = ((b[:, 1] - c[:, 1]) * (x - c[:, 0]) + (c[:, 0] - b[:, 0]) * (y - c[:, 1])) / denominator
    v = ((c[:, 1] - a[:, 1]) * (x - c[:, 0]) + (a[:, 0] - c[:, 0]) * (y - c[:, 1])) / denominator
    hits = (u >= 0) & (v >= 0) & (u + v <= 1)
    return (u * a[:, 2] + v * b[:, 2] + (1 - u - v) * c[:, 2])[hits]


def check_clearance(root):
    wheel = find(root, b"WheelFL")
    steer = parent(root, wheel)
    tyre = find(root, b"Moto_Wheel_Front_")
    guard = find(root, SHAPE)
    guard_points = points(guard, steer)
    guard_triangles = np.array(guard.data.get_triangles())
    tyre_triangles = np.array(tyre.data.get_triangles())
    saved = wheel.get_transform()
    minimum = float("inf")
    samples = 0
    try:
        for angle in np.linspace(0, 2 * np.pi, 33):
            c, s = np.cos(angle), np.sin(angle)
            for row, values in enumerate(((c, 0, -s), (0, 1, 0), (s, 0, c)), 1):
                for col, value in enumerate(values, 1):
                    setattr(wheel.rotation, f"m_{row}{col}", float(value))
            tyre_points = points(tyre, steer)
            for x in np.linspace(-20, 20, 9):
                for y in (0, 3.8, 7):
                    top = ray_heights(tyre_points, tyre_triangles, x, y)
                    underside = ray_heights(guard_points, guard_triangles, x, y)
                    underside = underside[underside > wheel.translation.z]
                    assert len(top) and len(underside), (angle, x, y)
                    minimum = min(minimum, float(underside.min() - top.max()))
                    samples += 1
    finally:
        wheel.set_transform(saved)
    assert minimum > 0.1, minimum
    print(f"motorcycle mudguard: {samples} tread/guard rays through a full rotation, minimum local clearance {minimum:.3f}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    data = load(TARGET)
    if not args.check:
        author(data.roots[0])
        with TARGET.open("wb") as stream:
            data.write(stream)
    check = load(TARGET)
    validate(check.roots[0])
    check_motion(check.roots[0])
    check_clearance(check.roots[0])


if __name__ == "__main__":
    main()
