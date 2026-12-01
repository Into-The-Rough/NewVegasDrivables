"""Build a short vegetation impact from vanilla particle artwork."""
import argparse
import io
import math
from pathlib import Path
import time

if not hasattr(time, "clock"):
    time.clock = time.perf_counter
from pyffi.formats.nif import NifFormat as N
from bsa_archive import BSAReader

ROOT = Path(__file__).resolve().parents[1]
BSA = Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Meshes.bsa')
OUTPUT = ROOT / 'mod/meshes/drivables/effects/plant_crush.nif'
DEBRIS = 'meshes/effects/impactexplosiondirt.nif'
DUST = 'meshes/vehicles/vertibirdencount01.nif'
SPEEDS = tuple(range(0, 65, 5))
FORWARD_KICK = 4
LIFETIME = 3.0
LEAF_SIDE, LEAF_UP = 340, 460
STALK_SIDE, STALK_UP = 300, 360
APP_INIT = 1
CYCLE_CLAMP = 4
ACTIVE = 8
COMPUTE_SCALED_TIME = 64
PARTICLE_FLAGS = APP_INIT | CYCLE_CLAMP | ACTIVE | COMPUTE_SCALED_TIME


def read(blob):
    data = N.Data()
    data.read(io.BytesIO(blob))
    return data


def node(name):
    result = N.NiNode()
    result.name = name.encode()
    result.flags = 14
    result.scale = 1
    result.rotation.set_identity()
    return result


def build_system(blob, donor, name, root, gravity_node, count, velocity, radius, life, color, dust=False):
    speed = math.sqrt(sum(v*v for v in velocity))
    source = read(blob)
    obj = next(o for o in source.get_global_iterator()
               if isinstance(o, N.NiParticleSystem) and o.name == donor)
    obj.name = name.encode()
    obj.controller = None
    obj.translation.x = obj.translation.y = obj.translation.z = 0
    obj.rotation.set_identity()
    obj.scale = 1
    obj.flags = 14
    obj.world_space = True
    obj.data.bs_max_vertices = count + 4
    obj.data.num_active = 0
    keep = []
    emitter = None
    for m in obj.modifiers:
        if isinstance(m, (N.NiPSysEmitter, N.NiPSysSpawnModifier, N.NiPSysBombModifier,
                          N.NiPSysGravityModifier, N.NiPSysColliderManager, N.NiPSysDragModifier)):
            if isinstance(m, N.NiPSysEmitter):
                emitter = N.NiPSysCylinderEmitter()
                emitter.name = name.encode() + b'Emitter'
                emitter.order = m.order
                emitter.target = obj
                emitter.active = True
                emitter.emitter_object = root
                emitter.radius = 15 if dust else 11
                emitter.height = 8
                emitter.speed = speed
                emitter.speed_variation = speed * .3 if dust else 70
                emitter.declination = math.acos(velocity[2] / speed)
                emitter.declination_variation = .9 if dust else min(.08, (math.pi/2 - emitter.declination) * .35)
                emitter.planar_angle = math.atan2(velocity[1], velocity[0])
                emitter.planar_angle_variation = math.tau if dust else min(.08, math.atan2(abs(velocity[0]), velocity[1]) * .35)
                emitter.initial_radius = radius
                emitter.radius_variation = radius * .4
                emitter.life_span = life
                emitter.life_span_variation = .15
                emitter.initial_color.r, emitter.initial_color.g, emitter.initial_color.b, emitter.initial_color.a = color
                keep.append(emitter)
            continue
        m.target = obj
        m.active = True
        if isinstance(m, N.NiPSysAgeDeathModifier):
            m.spawn_on_death = False
            m.spawn_modifier = None
        if isinstance(m, N.NiPSysGrowFadeModifier):
            m.grow_time = 0
            m.fade_time = .3
            m.base_scale = 1
        if isinstance(m, N.BSPSysSimpleColorModifier):
            m.fade_in_percent = 0
            m.fade_out_percent = .55
            m.color_1_end_percent = m.color_1_start_percent = 0
            m.color_2_start_percent = .55
            m.color_2_end_percent = 1
            for i, c in enumerate(m.colors):
                c.r, c.g, c.b = color[:3]
                c.a = color[3] if i < 2 else 0
        keep.append(m)
    if not emitter:
        raise ValueError('missing donor emitter')
    if not dust:
        gravity = N.NiPSysGravityModifier()
        gravity.name = name.encode() + b'Gravity'
        gravity.order = 4000
        gravity.target = obj
        gravity.active = True
        #0x68aa50 reorients gravity objects; using the emitter root flips the whole burst
        gravity.gravity_object = gravity_node
        gravity.gravity_axis.z = 1
        gravity.strength = 700
        gravity.force_type = 0
        gravity.unknown_byte = 1
        keep.append(gravity)
    keep.sort(key=lambda m: m.order)
    obj.num_modifiers = len(keep)
    obj.modifiers.update_size()
    for i, modifier in enumerate(keep):
        obj.modifiers[i] = modifier

    birth = N.NiPSysEmitterCtlr()
    #0xa6cd60 uses absolute application time on the first tick unless app_init is set
    birth.flags = PARTICLE_FLAGS
    birth.frequency = 1
    birth.start_time = 0
    birth.stop_time = LIFETIME
    birth.target = obj
    birth.modifier_name = emitter.name
    birth.interpolator = N.NiFloatInterpolator()
    rate = birth.interpolator.data = N.NiFloatData()
    rate.data.num_keys = 4
    rate.data.interpolation = 1
    rate.data.keys.update_size()
    for key, (t, value) in zip(rate.data.keys, ((0, count/.12), (.12, count/.12), (.121, 0), (LIFETIME, 0))):
        key.time, key.value = t, value
    birth.visibility_interpolator = N.NiBoolInterpolator()
    birth.visibility_interpolator.bool_value = True
    update = N.NiPSysUpdateCtlr()
    update.flags = PARTICLE_FLAGS
    update.frequency = 1
    update.start_time = 0
    update.stop_time = LIFETIME
    update.target = obj
    birth.next_controller = update
    obj.controller = birth
    root.add_child(obj)


def variant_path(path, speed):
    return path if not speed else path.with_name(f'{path.stem}_{speed}{path.suffix}')


def mean_velocity(emitter):
    planar = emitter.speed * math.sin(emitter.declination)
    return (planar * math.cos(emitter.planar_angle),
            planar * math.sin(emitter.planar_angle),
            emitter.speed * math.cos(emitter.declination))


def forward_velocity(speed):
    #nearest-band selection includes cars 2.5 m/s faster than the label
    return (speed + 2.5 + FORWARD_KICK) * 70


def validate(path, speed):
    data = read(path.read_bytes())
    root, = data.roots
    systems = [o for o in root.children if isinstance(o, N.NiParticleSystem)]
    gravity_node, = [o for o in root.children if isinstance(o, N.NiNode)]
    assert gravity_node.name == b'Gravity' and not gravity_node.children
    assert len(root.children) == 6
    assert len(systems) == 5
    assert sum(p.data.bs_max_vertices for p in systems) == 60
    for obj in systems:
        assert isinstance(obj, N.NiParticleSystem) and obj.world_space
        assert not obj.flags & 1 and obj.data.num_active == 0
        birth = obj.controller
        assert type(birth) is N.NiPSysEmitterCtlr and birth.target is obj
        assert birth.start_time == 0 and birth.flags == PARTICLE_FLAGS
        assert birth.stop_time == birth.next_controller.stop_time == LIFETIME
        keys = birth.interpolator.data.data.keys
        assert keys[0].time == 0 and keys[0].value > 0
        assert keys[2].time < .13 and keys[2].value == keys[-1].value == 0
        assert birth.visibility_interpolator.bool_value
        assert type(birth.next_controller) is N.NiPSysUpdateCtlr
        assert birth.next_controller.flags == PARTICLE_FLAGS
        assert birth.next_controller.next_controller is None
        for m in obj.modifiers:
            assert m.target is obj and m.active
            assert not isinstance(m, (N.NiPSysSpawnModifier, N.NiPSysBombModifier, N.NiPSysColliderManager))
            if isinstance(m, N.NiPSysEmitter):
                assert m.emitter_object is root and .121 + m.life_span + m.life_span_variation * .5 < LIFETIME
                vx, vy, vz = mean_velocity(m)
                if obj.name == b'Dust':
                    assert abs(vx) < .001 and abs(vy) < .001 and abs(vz - 45) < .001
                    assert m.life_span - m.life_span_variation * .5 > 2.3
                    assert m.initial_radius == 28 and m.initial_color.a >= .39
                else:
                    side = -1 if obj.name.endswith(b'Left') else 1
                    leaf = obj.name.startswith(b'Leaves')
                    assert abs(vx - side * (LEAF_SIDE if leaf else STALK_SIDE)) < .001
                    assert abs(vy - forward_velocity(speed)) < .001
                    assert abs(vz - (LEAF_UP if leaf else STALK_UP)) < .001
                    assert m.initial_radius >= (14 if leaf else 8)
                    #mean ballistic displacement, not a rendered visibility test
                    assert abs(vx) * .25 >= 74.99 and vz * .25 - .5 * 700 * 1.6 * .25**2 >= 54.99
            if isinstance(m, N.NiPSysGravityModifier):
                assert m.gravity_object is gravity_node and m.gravity_object is not root
                assert m.gravity_axis.z == 1 and m.force_type == 0 and m.unknown_byte == 1
            if isinstance(m, N.BSPSysSimpleColorModifier):
                assert m.fade_in_percent == 0 and m.colors[0].a > 0
            if isinstance(m, N.NiPSysGrowFadeModifier):
                assert m.grow_time == 0
        for p in obj.properties:
            if isinstance(p, N.NiTexturingProperty):
                assert p.base_texture.source.file_name.startswith(b'textures\\effects\\')
    assert not any(isinstance(o, (N.NiControllerManager, N.bhkCollisionObject)) for o in data.get_global_iterator())
    print(f'PASS plant fan {speed}m/s: left/right/up velocities, forward inheritance, stationary dust, 60 particle cap, finite burst')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, default=OUTPUT)
    parser.add_argument('--bsa', type=Path, default=BSA)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    if not args.check:
        archive = BSAReader(str(args.bsa))
        debris, dust = archive.extract(DEBRIS), archive.extract(DUST)
        for speed in SPEEDS:
            data = read(debris)
            root = node('PlantCrush')
            data.roots = [root]
            gravity_node = node('Gravity')
            root.add_child(gravity_node)
            forward = forward_velocity(speed)
            for suffix, side in (('Left', -1), ('Right', 1)):
                build_system(debris, b'pSmallDebrisFlying', 'Leaves' + suffix, root, gravity_node,
                             12, (side * LEAF_SIDE, forward, LEAF_UP), 14, 1.05, (.48, .52, .22, 1))
                build_system(debris, b'pSmallDebrisFlying', 'Stalks' + suffix, root, gravity_node,
                             5, (side * STALK_SIDE, forward, STALK_UP), 8, .9, (.6, .46, .25, 1))
            build_system(dust, b'pTornadoWisps', 'Dust', root, gravity_node,
                         6, (0, 0, 45), 28, 2.4, (.65, .52, .34, .4), True)
            args.output.parent.mkdir(parents=True, exist_ok=True)
            with variant_path(args.output, speed).open('wb') as stream:
                data.write(stream)
    for speed in SPEEDS:
        validate(variant_path(args.output, speed), speed)


if __name__ == '__main__':
    main()
