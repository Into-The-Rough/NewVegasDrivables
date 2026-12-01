"""Build speed-matched wood chips and lingering dust for the decorative NV crate."""
import argparse
import io
import os
from pathlib import Path
import sys

if os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable, [sys.executable]+sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

from build_roadside_burst import (BSA, BSAReader, N, read, node, build_system,
    SPEEDS, DUST, forward_velocity, variant_path, mean_velocity, PARTICLE_FLAGS, LIFETIME)
from make_esp import write_atomic

ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT/'mod/meshes/drivables/effects/crate_smash.nif'
WOOD = 'meshes/mps/mpswooddebris01.nif'


def build(speed, archive):
    wood, dust = archive.extract(WOOD), archive.extract(DUST)
    data = read(wood)
    root = node('CrateSmash')
    data.roots = [root]
    gravity = node('Gravity')
    root.add_child(gravity)
    for suffix, side in (('Left', -1), ('Right', 1)):
        build_system(wood, b'PCloudWoodDebris', 'Wood'+suffix, root, gravity,
            18, (side*340, forward_velocity(speed), 460), 18, 1.2, (1, 1, 1, 1))
    build_system(dust, b'pTornadoWisps', 'Dust', root, gravity,
        8, (0, 0, 45), 32, 2.4, (.65, .52, .34, .45), True)
    stream = io.BytesIO()
    data.write(stream)
    blob = stream.getvalue()
    check = read(blob)
    root, = check.roots
    systems = [o for o in root.children if isinstance(o, N.NiParticleSystem)]
    assert len(root.children) == 4 and len(systems) == 3
    assert sum(o.data.bs_max_vertices for o in systems) == 56
    assert not any(isinstance(o, (N.BSMasterParticleSystem, N.bhkCollisionObject)) for o in check.get_global_iterator())
    for obj in systems:
        assert obj.world_space and not obj.flags & 1 and not obj.data.num_active
        assert obj.controller.flags == obj.controller.next_controller.flags == PARTICLE_FLAGS
        assert obj.controller.stop_time == obj.controller.next_controller.stop_time == LIFETIME
        assert obj.controller.interpolator.data.data.keys[2].value == 0
        emitter = next(m for m in obj.modifiers if isinstance(m, N.NiPSysEmitter))
        assert emitter.emitter_object is root
        assert emitter.life_span+emitter.life_span_variation*.5+.121 < LIFETIME
        velocity = mean_velocity(emitter)
        if obj.name == b'Dust':
            assert abs(velocity[0])+abs(velocity[1]) < .001 and abs(velocity[2]-45) < .001
            assert emitter.initial_radius == 32 and emitter.life_span > 2.3
        else:
            side = -1 if obj.name.endswith(b'Left') else 1
            assert abs(velocity[0]-side*340) < .002
            assert abs(velocity[1]-forward_velocity(speed)) < .002 and abs(velocity[2]-460) < .002
            texture = next(p.base_texture.source.file_name for p in obj.properties if isinstance(p,N.NiTexturingProperty))
            assert texture.lower() == b'textures\\effects\\fximpwooddebris.dds'
            force = next(m for m in obj.modifiers if isinstance(m,N.NiPSysGravityModifier))
            assert force.gravity_object is root.children[0] and force.gravity_object is not root
        assert all(m.target is obj for m in obj.modifiers)
        assert not any(isinstance(m,N.NiPSysSpawnModifier) for m in obj.modifiers)
    return blob


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    archive = BSAReader(str(BSA))
    for speed in SPEEDS:
        path, blob = variant_path(OUTPUT,speed), build(speed,archive)
        if args.check:
            assert path.read_bytes() == blob, f'{path} is stale'
        else:
            write_atomic(path,blob)
    print('crate smash PASS: 13 speed bands, native wood-chip artwork, 56 particle cap, finite burst, stationary dust, isolated gravity')
