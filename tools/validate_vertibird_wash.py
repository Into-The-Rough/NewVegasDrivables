"""check the serialized native emitter contract and preservation of the hull."""
import argparse
import hashlib
import io
from pathlib import Path

from build_vertibird_wash import MESH, N, read, install_wash


def packed(data):
    stream = io.BytesIO()
    data.write(stream)
    return stream.getvalue()


def validate(path, before=None):
    data = read(path.read_bytes())
    root = data.roots[0]
    rates = []
    systems = []
    for side in "LR":
        patch = next(c for c in root.children if c and c.name == ("RotorWash" + side).encode())
        assert patch.controller is None and patch.collision_object is None
        assert patch.scale == 1 and not (patch.flags & 1)
        particles = [c for c in patch.children if isinstance(c, N.NiParticleSystem)]
        assert len(particles) == 2
        for name, emitter_type in (("RotorDust", N.NiPSysMeshEmitter),
                                   ("RotorSpray", N.NiPSysCylinderEmitter)):
            obj = next(c for c in particles if c.name == (name + side).encode())
            assert obj.world_space and obj.scale == 1 and not (obj.flags & 1)
            assert obj.data.num_active == 0 and obj.data.bs_max_vertices == 64
            birth = obj.controller
            assert type(birth) is N.NiPSysEmitterCtlr and birth.target is obj
            assert birth.flags & 8 and not (birth.flags & 32)
            assert birth.start_time == 0 and birth.stop_time >= 3600 and birth.frequency == 1
            assert type(birth.interpolator) is N.NiFloatInterpolator
            assert birth.interpolator.data is None and birth.interpolator.float_value == 0
            assert type(birth.visibility_interpolator) is N.NiBoolInterpolator
            assert birth.visibility_interpolator.bool_value and birth.visibility_interpolator.data is None
            update = birth.next_controller
            assert type(update) is N.NiPSysUpdateCtlr and update.target is obj
            assert update.next_controller is None and update.flags & 8
            modifiers = list(obj.modifiers)
            assert all(m.target is obj and m.active for m in modifiers)
            assert not any(isinstance(m, (N.NiPSysColliderManager, N.NiPSysGravityModifier,
                                         N.NiPSysSpawnModifier, N.NiPSysDragModifier)) for m in modifiers)
            emitter = next(m for m in modifiers if isinstance(m, emitter_type))
            assert birth.modifier_name == emitter.name
            assert 0 < emitter.life_span + emitter.life_span_variation <= 1.61
            assert any(isinstance(m, N.NiPSysAgeDeathModifier) and not m.spawn_on_death for m in modifiers)
            assert any(isinstance(m, N.NiPSysPositionModifier) for m in modifiers)
            assert any(isinstance(m, N.NiPSysBoundUpdateModifier) for m in modifiers)
            if isinstance(emitter, N.NiPSysMeshEmitter):
                source, = emitter.emitter_meshes
                assert source in patch.children and source.flags & 1
                assert any(isinstance(e, N.NiStringExtraData) and e.string_data == b"NiOptimizeKeep"
                           for e in source.extra_data_list)
                assert source.data.has_normals and len(source.data.vertices) == 32
                for vertex, normal in zip(source.data.vertices, source.data.normals):
                    assert vertex.x * normal.x + vertex.y * normal.y > 160
                assert int(emitter.initial_velocity_type) == 0
            else:
                assert emitter.emitter_object is patch and emitter.radius >= 150
            rates.append(birth.interpolator)
            systems.append(obj)
    assert len(set(map(id, rates))) == 4, "per-patch rate ownership"
    assert len(set(map(id, (p.data for p in systems)))) == 4, "per-system particle state"
    assert sum(p.data.bs_max_vertices for p in systems) == 256
    original = packed(data)
    install_wash(data)
    assert packed(data) == original, "builder must be idempotent"
    if before:
        for child in list(root.children):
            if child and child.name in (b"RotorWashL", b"RotorWashR"):
                root.remove_child(child)
        assert packed(data) == packed(read(before.read_bytes())), "all non-wash assets must remain identical"
    print("PASS serialized emitter ownership, silent defaults, continuous clocks, lifetime, radial sources and 256-particle cap")
    print("PASS idempotent build" + (", original hull/collision/gear unchanged" if before else ""))
    print("SHA256", hashlib.sha256(path.read_bytes()).hexdigest())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mesh", type=Path, default=MESH)
    parser.add_argument("--before", type=Path)
    args = parser.parse_args()
    validate(args.mesh, args.before)
