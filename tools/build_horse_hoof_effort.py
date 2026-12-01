"""Build bounded fast and directional braking variants from the confirmed hoof assets."""
import argparse, math, os, sys
if os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable, [sys.executable]+sys.argv, dict(os.environ, PYTHONHASHSEED='0'))
from build_horse_hoof_surfaces import DEST, LIFETIME, N, PARTICLE_FLAGS, read, serialize
from make_esp import write_atomic


def build(surface, variant):
    data = read((DEST/f'horse_hoof_{surface}.nif').read_bytes())
    root, = data.roots
    root.name += ('_'+variant).encode()
    parts = [o for o in data.get_global_iterator() if isinstance(o, N.NiParticleSystem)]
    for i, obj in enumerate(parts):
        count = (9 if variant == 'fast' else 7) + (2 if i else 0)
        obj.data.bs_max_vertices = count+4
        emitter = next(m for m in obj.modifiers if isinstance(m, N.NiPSysEmitter))
        birth = obj.controller
        for key in birth.interpolator.data.data.keys[:2]: key.value = count/.1
        if variant == 'fast':
            emitter.speed *= 1.15
        else:
            #local +x follows travel projected onto the ground; keep the spray above it
            horizontal, up = (65, 24) if surface != 'water' else (80-i*20, 45+i*10)
            emitter.speed = math.hypot(horizontal, up)
            emitter.speed_variation = emitter.speed*.15
            emitter.declination = math.atan2(horizontal, up)
            emitter.declination_variation = .18
            emitter.planar_angle = 0
            emitter.planar_angle_variation = .6
            emitter.radius = 3
    blob = serialize(data)
    validate(blob, surface, variant)
    return blob


def validate(blob, surface, variant):
    data = read(blob); root, = data.roots; objects = list(data.get_global_iterator())
    parts = [o for o in objects if isinstance(o, N.NiParticleSystem)]
    expected = (13 if variant == 'fast' else 11) if surface != 'water' else (28 if variant == 'fast' else 24)
    assert sum(p.data.bs_max_vertices for p in parts) == expected
    assert not any(isinstance(o, (N.NiControllerManager, N.BSMasterParticleSystem, N.BSValueNode,
        N.bhkCollisionObject, N.NiPSysSpawnModifier, N.NiPSysColliderManager)) for o in objects)
    for p in parts:
        assert p.world_space and p.data.num_active == 0
        birth = p.controller; update = birth.next_controller
        assert birth.flags == update.flags == PARTICLE_FLAGS
        assert birth.target is p and update.target is p
        assert abs(birth.stop_time-LIFETIME)<1e-6 and abs(update.stop_time-LIFETIME)<1e-6
        emitter = next(m for m in p.modifiers if isinstance(m, N.NiPSysEmitter))
        assert emitter.emitter_object is root and birth.modifier_name == emitter.name
        assert .101+emitter.life_span+emitter.life_span_variation*.5 < LIFETIME
        keys = birth.interpolator.data.data.keys
        count = sum((b.time-a.time)*(a.value+b.value)*.5 for a,b in zip(keys,keys[1:]))
        assert 6.9 < count < p.data.bs_max_vertices-3.8
        assert keys[-1].value == keys[-2].value == 0
        if variant == 'scuff':
            assert emitter.declination+emitter.declination_variation < math.pi/2
            assert emitter.planar_angle == 0 and emitter.planar_angle_variation < 1
        for m in p.modifiers:
            assert m.active and m.target is p
            if isinstance(m, N.NiPSysGravityModifier): assert m.gravity_object is not root and m.gravity_object in objects
            if isinstance(m, N.NiPSysAgeDeathModifier): assert not m.spawn_on_death and m.spawn_modifier is None
    if surface == 'water':
        ring = next(o for o in objects if isinstance(o, N.NiNode) and o.name == b'HoofRipple')
        assert ring.controller.target is ring and ring.controller.flags == PARTICLE_FLAGS
        alpha, = [o for o in objects if isinstance(o, N.NiAlphaController)]
        assert alpha.flags == PARTICLE_FLAGS and alpha.interpolator.data.data.keys[-1].value == 0
    print(f'PASS {surface} {variant}: {expected} slots, finite clocks, bound emitters, direction and expiry')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true'); args = parser.parse_args()
    for surface in ('dust', 'snow', 'water'):
        for variant in ('fast', 'scuff'):
            blob = build(surface, variant); path = DEST/f'horse_hoof_{surface}_{variant}.nif'
            if args.check: assert path.read_bytes() == blob, f'stale {path}'
            else: write_atomic(path, blob)
