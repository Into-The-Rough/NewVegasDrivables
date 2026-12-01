"""Check the serialized engine contract, particle budgets and untouched plane rig."""
import argparse
import io
import math
from pathlib import Path
from build_small_plane_effects import MESH, BRANCHES, N, read, install, remove, TRAIL_RATE, DUST_RATE, EXTRA
from bsa_archive import BSAReader


def packed(data):
    stream = io.BytesIO()
    data.write(stream)
    return stream.getvalue()


def validate(path=MESH, before=None):
    data = read(path.read_bytes())
    root = data.roots[0]
    systems = []
    root_children = {c.name: c for c in root.children if c}
    assert all(name in root_children for name in BRANCHES)
    for side, sign in [('L', 1), ('R', -1)]:
        source = root_children[('PlaneWashSource' + side).encode()]
        assert list(source.translation.as_list()) == [-65, sign * 110, 127]
        assert source.controller is None and source.collision_object is None
        for dust in [False, True]:
            mount = root_children[(('PlaneWash' if dust else 'PlaneTrail') + side).encode()]
            assert mount.controller is None and mount.collision_object is None
            assert mount.scale == 1 and not mount.flags & 1
            assert list(mount.translation.as_list()) == ([-65, sign * 110, 24] if dust else [73, sign * 514, 128])
            obj, = [c for c in mount.children if c.name == (('PlaneDust' if dust else 'PlaneVapour') + side).encode()]
            assert type(obj) is (N.NiParticleSystem if dust else N.BSStripParticleSystem)
            assert obj.name == (('PlaneDust' if dust else 'PlaneVapour') + side).encode()
            assert obj.world_space and obj.scale == 1 and not obj.flags & 1
            assert obj.collision_object is None and obj.data.num_active == 0
            birth = obj.controller
            assert type(birth) is N.NiPSysEmitterCtlr and birth.target is obj
            assert birth.flags & 8 and not birth.flags & 32
            assert birth.start_time == 0 and birth.stop_time >= 3600 and birth.frequency == 1
            assert type(birth.interpolator) is N.NiFloatInterpolator
            assert birth.interpolator.data is None and birth.interpolator.float_value == 0
            assert type(birth.visibility_interpolator) is N.NiBoolInterpolator
            assert birth.visibility_interpolator.bool_value and birth.visibility_interpolator.data is None
            update = birth.next_controller
            assert type(update) is N.NiPSysUpdateCtlr and update.target is obj
            assert update.flags & 8 and update.next_controller is None
            assert update.start_time == 0 and update.stop_time >= 3600 and update.frequency == 1
            modifiers = list(obj.modifiers)
            assert all(m.target is obj and m.active for m in modifiers)
            assert not any(isinstance(m, (N.NiPSysSpawnModifier, N.NiPSysGravityModifier,
                                         N.NiPSysDragModifier, N.NiPSysColliderManager)) for m in modifiers)
            emitter, = [m for m in modifiers if isinstance(m, N.NiPSysEmitter)]
            assert type(emitter) is N.NiPSysBoxEmitter and emitter.emitter_object is mount
            assert birth.modifier_name == emitter.name
            assert 0 < emitter.life_span + emitter.life_span_variation <= (1.701 if dust else 3.401)
            rate = DUST_RATE if dust else TRAIL_RATE
            assert math.ceil(rate * (emitter.life_span + emitter.life_span_variation)) <= obj.data.bs_max_vertices
            assert math.cos(emitter.planar_angle) < -.99
            assert math.sin(emitter.declination) > .8
            assert any(isinstance(m, N.NiPSysAgeDeathModifier) and not m.spawn_on_death and m.spawn_modifier is None for m in modifiers)
            assert any(isinstance(m, N.NiPSysPositionModifier) for m in modifiers)
            assert any(isinstance(m, N.NiPSysBoundUpdateModifier) for m in modifiers)
            color, = [m for m in modifiers if isinstance(m, N.BSPSysSimpleColorModifier)]
            assert color.colors[0].a > .6 if dust else .74 < color.colors[0].a < .76
            assert color.colors[2].a == 0
            assert color.colors[0].r > color.colors[0].b if dust else color.colors[0].b >= color.colors[0].r
            if not dust:
                assert type(obj.data) is N.BSStripPSysData and obj.data.unknown_short_5 == 48
                strip, = [m for m in modifiers if isinstance(m, N.BSPSysStripUpdateModifier)]
                assert .079 < strip.update_delta_time < .081
                assert 13 <= emitter.initial_radius <= 15 and emitter.life_span >= 3
                assert .059 < color.fade_in_percent < .061
                #the authored interval is not a reliable measure of native ribbon length
                assert emitter.speed * (obj.data.unknown_short_5 - 1) / 75 > 550
                assert math.ceil(rate * (emitter.life_span + emitter.life_span_variation
                                         + obj.data.unknown_short_5 / 30)) <= obj.data.bs_max_vertices
                assert any(isinstance(p, N.BSShaderNoLightingProperty) and p.file_name.lower().endswith(b'spraystream01.dds') for p in obj.properties)
                shader, = [p for p in obj.properties if isinstance(p, N.BSShaderNoLightingProperty)]
                assert shader.falloff_start_opacity == shader.falloff_stop_opacity == 1, 'chase views cannot fade the strip away'
                assert not shader.shader_flags.sf_external_emittance
                material, = [p for p in obj.properties if isinstance(p, N.NiMaterialProperty)]
                assert all(getattr(material.emissive_color, c) == 1 for c in 'rgb')
                alpha, = [p for p in obj.properties if isinstance(p, N.NiAlphaProperty)]
                assert alpha.flags & 1 and (alpha.flags >> 1) & 15 == 6 and (alpha.flags >> 5) & 15 == 7
                assert not alpha.flags & 512, 'soft vapour must blend instead of alpha-testing away'
            systems.append(obj)
        for kind, spec in EXTRA.items():
            mount = root_children[(('PlaneSmokeSource' if kind == 'Smoke' else 'PlaneWash') + side).encode()]
            obj, = [c for c in mount.children if c.name == ('Plane' + kind + side).encode()]
            assert type(obj) is N.NiParticleSystem and obj.world_space
            assert obj.collision_object is None and obj.data.num_active == 0
            assert obj.data.bs_max_vertices == spec[0]
            birth = obj.controller
            assert type(birth) is N.NiPSysEmitterCtlr and birth.target is obj
            assert type(birth.interpolator) is N.NiFloatInterpolator
            assert birth.interpolator.data is None and birth.interpolator.float_value == 0
            assert type(birth.next_controller) is N.NiPSysUpdateCtlr
            assert birth.next_controller.target is obj and birth.next_controller.next_controller is None
            assert birth.flags & 8 and not birth.flags & 32 and birth.stop_time >= 3600
            assert birth.visibility_interpolator.bool_value
            emitter, = [m for m in obj.modifiers if isinstance(m, N.NiPSysEmitter)]
            assert type(emitter) is N.NiPSysBoxEmitter and emitter.emitter_object is mount
            assert birth.modifier_name == emitter.name
            assert math.ceil(spec[1] * (emitter.life_span + emitter.life_span_variation)) <= spec[0]
            assert all(m.target is obj and m.active for m in obj.modifiers)
            assert not any(isinstance(m, (N.NiPSysSpawnModifier, N.NiPSysColliderManager)) for m in obj.modifiers)
            color, = [m for m in obj.modifiers if isinstance(m, N.BSPSysSimpleColorModifier)]
            assert color.colors[2].a == 0
            if kind == 'Smoke':
                assert color.colors[0].r < .2 and list(mount.translation.as_list()) == [-45, sign * 110, 140]
            systems.append(obj)
    for owner in [lambda p: p.data, lambda p: p.controller, lambda p: p.controller.interpolator,
                  lambda p: p.controller.visibility_interpolator, lambda p: p.controller.next_controller]:
        assert len({id(owner(p)) for p in systems}) == 12, 'each system must own its mutable state'
    assert {id(b) for b in root.tree() if isinstance(b, N.NiParticleSystem)} == set(map(id, systems))
    assert sum(p.data.bs_max_vertices for p in systems) == 1072
    textures = [BSAReader(Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data') / f)
                for f in ['Fallout - Textures.bsa', 'Fallout - Textures2.bsa']]
    shaders = set()
    for obj in systems:
        for prop in obj.properties:
            assert id(prop) not in shaders, 'private shader/property state'
            shaders.add(id(prop))
        for block in obj.tree():
            if isinstance(block, N.NiSourceTexture):
                assert any(a.extract(block.file_name.decode()) is not None for a in textures), block.file_name
    original = packed(data)
    install(data)
    assert packed(data) == original, 'idempotent installer'
    if before:
        remove(root)
        original_data = read(before.read_bytes())
        remove(original_data.roots[0])
        assert packed(data) == packed(original_data), 'original hull, rig and collision must be untouched'
    wreck = read(path.with_name('smallplane_wreck.nif').read_bytes())
    assert not any(isinstance(b, N.NiParticleSystem) for b in wreck.roots[0].tree())
    print('PASS plane particles: private state, silent birth defaults, clocks, world-space strips/spray/grit/sparks/smoke, anchors, textures, 1072 slots, idempotence and wreck')
    if before:
        print('PASS original hull, moving parts and collision serialize identically after removing effects')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--before', type=Path)
    args = parser.parse_args()
    validate(before=args.before)
