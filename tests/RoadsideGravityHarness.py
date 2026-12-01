"""Exercise serialized emitters after the native temp-effect gravity reset."""
import math
from pathlib import Path
import re
import sys

root_dir = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root_dir / 'tools'))
from build_roadside_burst import LIFETIME, N, OUTPUT, SPEEDS, mean_velocity, read, variant_path


def multiply(a, b):
    return tuple(tuple(sum(a[r][k] * b[k][c] for k in range(3)) for c in range(3)) for r in range(3))


def transform(a, v):
    return tuple(sum(a[r][k] * v[k] for k in range(3)) for r in range(3))


def transpose(a):
    return tuple(zip(*a))


identity = ((1, 0, 0), (0, 1, 0), (0, 0, 1))
gravity_rotation = ((-1, 0, 0), (0, 1, 0), (0, 0, -1))
directions = ((0, 1), (1, 0), (0, -1), (-1, 0),
              (-.416, -.909), (-.612, -.791), (.686, -.727), (.996, .084))


def reset_effect(root, direction, broken=False, previous=None):
    parents, rotations = {}, {}

    def collect(obj, parent):
        parents[obj] = parent
        rotations[obj] = tuple(tuple(getattr(obj.rotation, f'm_{r+1}{c+1}') for c in range(3)) for r in range(3))
        if isinstance(obj, N.NiNode):
            for child in obj.children:
                collect(child, obj)

    collect(root, None)
    if previous:
        rotations.update(previous)
    dx, dy = direction
    length = math.hypot(dx, dy)
    dx, dy = dx / length, dy / length
    requested = rotations[root] = ((dy, dx, 0), (-dx, dy, 0), (0, 0, 1))

    def world(obj):
        return identity if obj is None else multiply(world(parents[obj]), rotations[obj])

    objects = set()
    for obj in parents:
        if isinstance(obj, N.NiParticleSystem):
            for modifier in obj.modifiers:
                if isinstance(modifier, N.NiPSysGravityModifier):
                    objects.add(root if broken else modifier.gravity_object)
    #0x68a8f0 deduplicates gravity objects; 0x68aa50 replaces their local rotations
    #with inverse(parent world) * rotation_y(pi). it does not preserve their old yaw.
    for obj in objects:
        rotations[obj] = multiply(transpose(world(parents[obj])), gravity_rotation)
    return requested, rotations, world, (dx, dy, 0)


header = (root_dir / 'drivables/RoadsideFx.h').read_text()
assert float(re.search(r'kLifetime = ([\d.]+)f', header)[1]) == LIFETIME
cases = 0
for band in SPEEDS:
    data = read(variant_path(OUTPUT, band).read_bytes())
    root, = data.roots
    systems = [o for o in root.children if isinstance(o, N.NiParticleSystem)]
    for direction in directions:
        requested, rotations, world, travel = reset_effect(root, direction)
        assert world(root) == requested
        for system in systems:
            emitter = next(m for m in system.modifiers if isinstance(m, N.NiPSysEmitter))
            velocity = transform(world(emitter.emitter_object), mean_velocity(emitter))
            assert velocity[2] > 0, (band, direction, system.name, velocity)
            if system.name == b'Dust':
                assert abs(velocity[0]) + abs(velocity[1]) < .001
                assert emitter.life_span - emitter.life_span_variation * .5 > 2.3
                color = next(m for m in system.modifiers if isinstance(m, N.BSPSysSimpleColorModifier))
                #0xc602e0 fades alpha by normalized age after fade_out_percent
                shortest_life = emitter.life_span - emitter.life_span_variation * .5
                alpha = color.colors[1].a * (1 - 2 / shortest_life) / (1 - color.fade_out_percent)
                assert alpha > .1, alpha
            else:
                forward = sum(a * b for a, b in zip(velocity, travel)) / 70
                assert forward > band + 2.5 + 3.99, (band, direction, forward)
                gravity = next(m for m in system.modifiers if isinstance(m, N.NiPSysGravityModifier))
                axis = transform(rotations[gravity.gravity_object], (0, 0, 1))
                assert axis == (0, 0, -1) and gravity.force_type == 0 and gravity.unknown_byte == 1
                #0xc22b70: planar acceleration = strength * 1.6 * axis.
                #0xc28bc0: position += velocity * elapsed, with no attraction to the car.
                dt, z, vz = 1 / 60, 0, velocity[2]
                for _ in range(15):
                    vz += axis[2] * gravity.strength * 1.6 * dt
                    z += vz * dt
                assert z > 50, (system.name, z)
            latest_death = .121 + emitter.life_span + emitter.life_span_variation * .5
            assert latest_death < system.controller.stop_time == LIFETIME

        #the shipped root-as-gravity layout loses direction and sends even dust down
        _, _, broken_world, _ = reset_effect(root, direction, broken=True)
        assert broken_world(root) != requested
        for system in systems:
            emitter = next(m for m in system.modifiers if isinstance(m, N.NiPSysEmitter))
            assert transform(broken_world(emitter.emitter_object), mean_velocity(emitter))[2] < 0
        #resetting a pooled effect again must leave the emitter yaw untouched
        assert reset_effect(root, direction, previous=rotations)[2](root) == requested
        cases += 1

print(f'PASS native gravity reset: {cases} band/heading cases; isolated gravity, preserved yaw, '
      'upward launch/dust, downward acceleration, dust visible-alpha budget at 2s; old layout fails')
