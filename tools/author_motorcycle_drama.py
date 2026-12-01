"""Author private backfire/scrape particles and support hulls from the lower metal mesh."""
import argparse
import numpy as np
from scipy.spatial import ConvexHull
from author_motorcycle_contact import N, TARGET, load, find, points, MARKER
from author_motorcycle_exhaust import OUTLETS
from author_hotrod_exhaust import make_anchor
from build_small_plane_effects import system, node, BSA
from bsa_archive import BSAReader


def tune(obj, capacity, speed, radius, life, color):
    obj.data.bs_max_vertices = capacity
    emitter, = [m for m in obj.modifiers if isinstance(m, N.NiPSysEmitter)]
    emitter.width = emitter.height = emitter.depth = 1
    emitter.speed, emitter.speed_variation = speed, speed * .2
    emitter.initial_radius, emitter.radius_variation = radius, radius * .2
    emitter.life_span, emitter.life_span_variation = life, life * .15
    emitter.declination, emitter.declination_variation = 0, .22
    emitter.planar_angle, emitter.planar_angle_variation = 0, np.pi
    for m in obj.modifiers:
        if isinstance(m, N.NiPSysGrowFadeModifier):
            m.grow_time, m.fade_time, m.base_scale = .01, life * .6, 1
        if isinstance(m, N.BSPSysStripUpdateModifier):
            m.update_delta_time = .015
        if isinstance(m, N.BSPSysSimpleColorModifier):
            m.fade_in_percent, m.fade_out_percent = 0, .25
            for i, c in enumerate(m.colors):
                c.r, c.g, c.b = color
                c.a = 1 if i < 2 else 0
    for p in obj.properties:
        if isinstance(p, N.BSShaderNoLightingProperty):
            p.shader_flags.sf_external_emittance = False
            p.falloff_start_opacity = p.falloff_stop_opacity = 1


def metal(root, side):
    body = find(root, b'Body')
    shape = find(root, b'Moto_Body_Base_')
    vertices = points(shape, body)
    world = points(shape, root)
    mask = (world[:, 2] < 32) & (world[:, 1] * side > 8)
    return vertices[mask]


def author(root):
    body = find(root, b'Body')
    for child in list(body.children):
        if child and child.name.startswith((b'DrvBackfire', b'DrvScrape')):
            body.remove_child(child)
    archive = BSAReader(BSA)
    fire = archive.extract(r'meshes\projectiles\flamerflame01.nif')
    sparks = archive.extract(r'meshes\effects\trapcomputersparksfx.nif')
    for i, side in enumerate(('L', 'R')):
        outlet = make_anchor(i + 1, OUTLETS[i])
        outlet.name = ('DrvBackfire' + side).encode()
        outlet.rotation.m_13, outlet.rotation.m_31 = 1, -1
        flame = system(fire, b'FireStrips01', 'MotorcycleBackfire' + side, outlet, False)
        flame.world_space = False
        flame.data.unknown_short_5 = 8
        tune(flame, 24, 190, 5, .1, (1, .65, .24))
        body.add_child(outlet)
        contact = node('DrvScrapeMetal' + side)
        vertices = metal(root, -1 if i == 0 else 1)
        hull = vertices[ConvexHull(vertices).vertices]
        marker = node(MARKER.decode())
        extra = N.NiFloatsExtraData()
        extra.name = b'MetalHullXYZ'
        extra.num_floats = hull.size
        extra.data.update_size()
        for j, value in enumerate(hull.ravel()): extra.data[j] = float(value)
        marker.add_extra_data(extra)
        contact.add_child(marker)
        body.add_child(contact)
        source = node('DrvScrapeSource' + side)
        #rearward/upward shower in body space
        source.rotation.m_11, source.rotation.m_13 = .6, .8
        source.rotation.m_31, source.rotation.m_33 = -.8, .6
        spark = system(sparks, b'pShocks01', 'MotorcycleSparks' + side, source, True)
        tune(spark, 48, 260, 2, .24, (1, .6, .12))
        body.add_child(source)


def validate(root):
    for i, side in enumerate(('L', 'R')):
        for prefix, capacity in [('MotorcycleBackfire', 24), ('MotorcycleSparks', 48)]:
            obj = find(root, (prefix + side).encode())
            assert obj.data.bs_max_vertices == capacity
            assert obj.controller.target is obj and obj.controller.interpolator.data is None
            assert obj.controller.interpolator.float_value == 0
            assert isinstance(obj.controller.next_controller, N.NiPSysUpdateCtlr)
            emitter, = [m for m in obj.modifiers if isinstance(m, N.NiPSysEmitter)]
            assert emitter.emitter_object is not None
            assert emitter.life_span < .25
            basis = np.array(emitter.emitter_object.get_transform(root).as_list())
            assert (np.array([0, 0, 1, 0]) @ basis)[0] < -.5
            if prefix == 'MotorcycleBackfire':
                assert not obj.world_space and obj.data.unknown_short_5 == 8
        contact = find(root, ('DrvScrapeMetal' + side).encode())
        marker = find(contact, MARKER)
        extra, = marker.get_extra_datas()
        hull = np.array(list(extra.data)).reshape(-1, 3)
        assert 4 <= len(hull) <= 1024 and np.isfinite(hull).all()
        mesh = metal(root, -1 if i == 0 else 1)
        for axis in np.random.default_rng(73).normal(size=(100, 3)):
            assert abs((hull @ axis).min() - (mesh @ axis).min()) < .001


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    data = load(TARGET)
    if not args.check:
        author(data.roots[0])
        with TARGET.open('wb') as f: data.write(f)
    validate(load(TARGET).roots[0])
    print('PASS motorcycle backfire/scrape assets, silent rates and measured metal hulls')
