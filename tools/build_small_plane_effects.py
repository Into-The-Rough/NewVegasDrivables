"""Install native wingtip vapour and propeller dust with private, silent emitters."""
import json
import math
from pathlib import Path
from build_vertibird_wash import N, BSA, read, node
from bsa_archive import BSAReader

ROOT = Path(__file__).resolve().parents[1]
MESH = ROOT / 'mod/meshes/drivables/smallplane/smallplane_onebody.nif'
REPORT = MESH.with_name('build_report.json')
BRANCHES = (b'PlaneTrailL', b'PlaneTrailR', b'PlaneWashL', b'PlaneWashR',
            b'PlaneWashSourceL', b'PlaneWashSourceR', b'PlaneSmokeSourceL', b'PlaneSmokeSourceR')
TRAIL_RATE = 6
TRAIL_POINTS = 48
DUST_RATE = 100
EXTRA = {
    'Spray': (96, 65, .8, .1, 22, (.80, .89, .95), .75, 300),
    'Grit': (24, 8, 1.1, .2, 5, (.72, .64, .50), 1, 240),
    'Sparks': (96, 100, .4, .1, 4, (1, .63, .18), 1, 600),
    'Smoke': (96, 30, 2.2, .3, 32, (.16, .14, .12), .8, 230),
}
VAPOUR_ALPHA_FLAGS = 0x10ED


def describe():
    return {'trail_births_per_second': TRAIL_RATE, 'dust_births_per_second': DUST_RATE,
            'trail_capacity_each': 32, 'dust_capacity_each': 192,
            'particle_capacity': 448 + 2 * sum(spec[0] for spec in EXTRA.values()),
            'extra_systems': EXTRA, 'trail_segments_each': TRAIL_POINTS,
            'trail_lifetime': 3.2, 'trail_peak_alpha': .75,
            'trail_radius': 14, 'trail_angle_fade': False,
            'wingtips': [[73, 514, 128], [73, -514, 128]],
            'wash_sources': [[-65, 110, 127], [-65, -110, 127]],
            'trail_donor': r'effects\ambient\fxwaterspray01.nif',
            'dust_donor': r'vehicles\vertibirdencount01.nif'}


def remove(root):
    for child in list(root.children):
        if child and child.name in BRANCHES:
            root.remove_child(child)


def system(blob, donor_name, name, mount, dust):
    donor = read(blob)
    obj = next(b for b in donor.get_global_iterator()
               if isinstance(b, N.NiParticleSystem) and b.name == donor_name)
    obj.name = name.encode()
    obj.controller = None
    obj.translation.x = obj.translation.y = obj.translation.z = 0
    obj.rotation.set_identity()
    obj.scale = 1
    obj.flags = 14
    obj.world_space = True
    obj.data.bs_max_vertices = 192 if dust else 32
    obj.data.num_active = 0
    if not dust:
        #native strip history advances each update; nine points made ~100-unit wisps
        obj.data.unknown_short_5 = TRAIL_POINTS
        for prop in obj.properties:
            if isinstance(prop, N.BSShaderNoLightingProperty):
                prop.shader_flags.sf_external_emittance = False
                prop.falloff_start_opacity = prop.falloff_stop_opacity = 1
            if isinstance(prop, N.NiMaterialProperty):
                prop.emissive_color.r = prop.emissive_color.g = prop.emissive_color.b = 1
            if isinstance(prop, N.NiAlphaProperty):
                prop.flags = VAPOUR_ALPHA_FLAGS
                prop.threshold = 0
    keep = []
    for modifier in obj.modifiers:
        if isinstance(modifier, (N.NiPSysEmitter, N.NiPSysSpawnModifier,
                                 N.NiPSysDragModifier, N.NiPSysGravityModifier,
                                 N.NiPSysColliderManager, N.NiPSysBombModifier)):
            if isinstance(modifier, N.NiPSysEmitter):
                emitter = N.NiPSysBoxEmitter()
                emitter.name = name.encode() + b'Emitter'
                emitter.order = modifier.order
                emitter.target = obj
                emitter.active = True
                emitter.emitter_object = mount
                emitter.width, emitter.height, emitter.depth = (38, 54, 12) if dust else (1, 1, 1)
                emitter.speed = 360 if dust else 900
                emitter.speed_variation = 100 if dust else 30
                emitter.declination = 1.05 if dust else math.pi / 2
                emitter.declination_variation = .18 if dust else .005
                emitter.planar_angle = math.pi
                emitter.planar_angle_variation = .45 if dust else .005
                emitter.initial_radius = 58 if dust else 14
                emitter.radius_variation = 20 if dust else .5
                emitter.life_span = 1.4 if dust else 3.2
                emitter.life_span_variation = .3 if dust else .2
                emitter.initial_color.r = emitter.initial_color.g = emitter.initial_color.b = emitter.initial_color.a = 1
                keep.append(emitter)
            continue
        modifier.target = obj
        modifier.active = True
        if isinstance(modifier, N.BSPSysStripUpdateModifier):
            modifier.update_delta_time = .08
        if isinstance(modifier, N.NiPSysAgeDeathModifier):
            modifier.spawn_on_death = False
            modifier.spawn_modifier = None
        if isinstance(modifier, N.NiPSysGrowFadeModifier):
            modifier.grow_time = .3 if dust else .08
            modifier.fade_time = .45
            modifier.base_scale = .55 if dust else .8
        if isinstance(modifier, N.BSPSysSimpleColorModifier):
            modifier.fade_in_percent = .06
            modifier.fade_out_percent = .55 if dust else .35
            modifier.color_1_start_percent = modifier.color_1_end_percent = 0
            modifier.color_2_start_percent = modifier.fade_out_percent
            modifier.color_2_end_percent = 1
            rgb = (.60, .49, .35) if dust else (.86, .93, 1)
            for i, color in enumerate(modifier.colors):
                color.r, color.g, color.b = rgb
                color.a = (.62 if dust else .75) if i < 2 else 0
        if isinstance(modifier, N.NiPSysRotationModifier):
            modifier.initial_rotation_speed = .8 if dust else .15
            modifier.initial_rotation_speed_variation = .35 if dust else .1
        keep.append(modifier)
    keep.sort(key=lambda m: m.order)
    obj.num_modifiers = len(keep)
    obj.modifiers.update_size()
    for i, modifier in enumerate(keep):
        obj.modifiers[i] = modifier
    birth = N.NiPSysEmitterCtlr()
    birth.flags = 72
    birth.frequency = 1
    birth.start_time = 0
    birth.stop_time = 3600
    birth.target = obj
    birth.modifier_name = emitter.name
    birth.interpolator = N.NiFloatInterpolator()
    birth.interpolator.float_value = 0
    birth.visibility_interpolator = N.NiBoolInterpolator()
    birth.visibility_interpolator.bool_value = True
    update = N.NiPSysUpdateCtlr()
    update.flags = 72
    update.frequency = 1
    update.start_time = 0
    update.stop_time = 3600
    update.target = obj
    birth.next_controller = update
    obj.controller = birth
    mount.add_child(obj)
    return obj


def extra(blob, donor_name, kind, side, mount):
    obj = system(blob, donor_name, 'Plane' + kind + side, mount, True)
    capacity, rate, life, variation, radius, rgb, alpha, speed = EXTRA[kind]
    obj.data.bs_max_vertices = capacity
    emitter, = [m for m in obj.modifiers if isinstance(m, N.NiPSysEmitter)]
    emitter.life_span, emitter.life_span_variation = life, variation
    emitter.initial_radius, emitter.radius_variation = radius, radius * .25
    emitter.speed, emitter.speed_variation = speed, speed * .25
    emitter.width, emitter.height, emitter.depth = (30, 70, 8) if kind != 'Smoke' else (12, 12, 12)
    emitter.declination, emitter.declination_variation = 1.05, .2
    emitter.planar_angle_variation = .65 if kind == 'Grit' else .35
    for modifier in obj.modifiers:
        if isinstance(modifier, N.NiPSysGrowFadeModifier):
            modifier.grow_time = .05 if kind == 'Sparks' else .15
            modifier.fade_time = life * .4
        if isinstance(modifier, N.NiPSysRotationModifier):
            modifier.initial_rotation_speed = 4 if kind == 'Grit' else .5
        if isinstance(modifier, N.BSPSysSimpleColorModifier):
            modifier.fade_in_percent = .03
            for i, color in enumerate(modifier.colors):
                color.r, color.g, color.b = rgb
                color.a = alpha if i < 2 else 0
    for prop in obj.properties:
        if isinstance(prop, N.BSShaderNoLightingProperty):
            prop.shader_flags.sf_external_emittance = False
            prop.falloff_start_opacity = prop.falloff_stop_opacity = 1


def install(data):
    root = data.roots[0]
    remove(root)
    archive = BSAReader(BSA)
    trail = archive.extract(r'meshes\effects\ambient\fxwaterspray01.nif')
    dust = archive.extract(r'meshes\vehicles\vertibirdencount01.nif')
    spray = archive.extract(r'meshes\effects\watersplash.nif')
    sparks = archive.extract(r'meshes\effects\trapcomputersparksfx.nif')
    for side, sign in [('L', 1), ('R', -1)]:
        tip = node('PlaneTrail' + side)
        tip.translation.x, tip.translation.y, tip.translation.z = 73, sign * 514, 128
        system(trail, b'Strips', 'PlaneVapour' + side, tip, False)
        root.add_child(tip)
        source = node('PlaneWashSource' + side)
        source.translation.x, source.translation.y, source.translation.z = -65, sign * 110, 127
        root.add_child(source)
        patch = node('PlaneWash' + side)
        patch.translation.x, patch.translation.y, patch.translation.z = -65, sign * 110, 24
        system(dust, b'pTornadoWisps', 'PlaneDust' + side, patch, True)
        extra(spray, b'pWater02', 'Spray', side, patch)
        extra(dust, b'pTornadoDebris', 'Grit', side, patch)
        extra(sparks, b'pShocks01', 'Sparks', side, patch)
        root.add_child(patch)
        smoke = node('PlaneSmokeSource' + side)
        smoke.translation.x, smoke.translation.y, smoke.translation.z = -45, sign * 110, 140
        extra(dust, b'pTornadoWisps', 'Smoke', side, smoke)
        root.add_child(smoke)


if __name__ == '__main__':
    data = read(MESH.read_bytes())
    install(data)
    with MESH.open('wb') as stream:
        data.write(stream)
    report = json.loads(REPORT.read_text())
    report['effects'] = describe()
    REPORT.write_text(json.dumps(report, indent=2) + '\n')
    print('installed plane flight/contact/damage effects;', describe()['particle_capacity'], 'native particle slots')
