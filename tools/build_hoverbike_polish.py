"""Add compact surface wash, braking jets and cooling haze to the hoverbike."""
import io
from pathlib import Path

from build_vertibird_wash import BSA, DONORS, N, BSAReader, node, particle, read

MESH = Path('mod/meshes/drivables/hoverbike/hoverbike_onebody.nif')
ADDED = {b'HoverWash', b'HoverWashAnchor', b'HoverBrakeVentL', b'HoverBrakeVentR',
         b'HoverHeatVentL', b'HoverHeatVentR', b'HoverCatchVentL', b'HoverCatchVentR',
         b'HoverDodgeVentL', b'HoverDodgeVentR', b'HoverTrailVentL', b'HoverTrailVentR',
         b'HoverWakeL', b'HoverWakeR'}


def find(data, name):
    return next(b for b in data.roots[0].tree() if getattr(b, 'name', None) == name)


def packed(data):
    out = io.BytesIO()
    data.write(out)
    return out.getvalue()


def install(data):
    root = data.roots[0]
    for parent in [root, find(data, b'RotControl')]:
        for child in list(parent.children):
            if child and child.name in ADDED:
                parent.remove_child(child)
    source = packed(data)
    archive = BSAReader(str(BSA))
    blobs = [archive.extract(path) for path in DONORS]
    patch = node('HoverWash')
    for water, blob, donor, name in [(False, blobs[0], b'pTornadoWisps', 'HoverDust'),
                                    (True, blobs[1], b'pWater02', 'HoverSpray')]:
        particle(blob, donor, name, patch, water)
        obj = next(c for c in patch.children if c and c.name == name.encode())
        for m in obj.modifiers:
            if isinstance(m, N.NiPSysEmitter):
                m.speed = 95 if water else 115
                m.speed_variation = 25
                m.initial_radius = 8 if water else 20
                m.radius_variation = 4 if water else 7
                m.life_span = .55 if water else .9
                m.life_span_variation = .15
                if water:
                    m.radius = 30
                    m.height = 3
                else:
                    mesh = m.emitter_meshes[0]
                    for v in mesh.data.vertices:
                        v.x *= 30 / 165
                        v.y *= 30 / 165
                        v.z *= .25
                    mesh.data.update_center_radius()
            if isinstance(m, N.NiPSysGrowFadeModifier):
                m.grow_time = .08
                m.fade_time = .3
    root.add_child(patch)
    for side in 'LR':
        wake = node('HoverWake' + side)
        for water, blob, donor, name in [(False, blobs[0], b'pTornadoWisps', 'HoverWakeDust'),
                                        (True, blobs[1], b'pWater02', 'HoverWakeSpray')]:
            particle(blob, donor, name + side, wake, water)
            obj = next(c for c in wake.children if c and c.name == (name + side).encode())
            for m in obj.modifiers:
                if isinstance(m, N.NiPSysEmitter):
                    m.speed = 70
                    m.speed_variation = 15
                    m.initial_radius = 7 if water else 12
                    m.radius_variation = 3
                    m.life_span = .7
                    m.life_span_variation = .1
                    if water:
                        m.radius = 8; m.height = 2
                    else:
                        mesh = m.emitter_meshes[0]
                        for v in mesh.data.vertices:
                            v.x *= 8 / 165; v.y *= 8 / 165; v.z *= .15
                        mesh.data.update_center_radius()
                if isinstance(m, N.NiPSysGrowFadeModifier):
                    m.grow_time = .06; m.fade_time = .3
        root.add_child(wake)
    chassis = find(data, b'RotControl')
    anchor = node('HoverWashAnchor')
    anchor.translation.z = 15
    keep = N.NiStringExtraData()
    keep.name = b'NiStringED000'
    keep.string_data = b'NiOptimizeKeep'
    anchor.add_extra_data(keep)
    chassis.add_child(anchor)
    for side, y in [('L', 48), ('R', -48)]:
        donor = read(source)
        streak = find(donor, b'##JetLCore')
        streak.name = ('##HoverTrail' + side).encode()
        streak.scale = .001
        for shape in streak.tree():
            if isinstance(shape, N.NiTriBasedGeom):
                for v in shape.data.vertices:
                    v.x *= .2; v.y *= 3.5; v.z *= .2
                shape.data.update_center_radius()
        vent = node('HoverTrailVent' + side)
        vent.translation.x, vent.translation.y, vent.translation.z = -98, (17.7 if side == 'L' else -17.7), 25
        vent.rotation = find(donor, b'##JetVentL').rotation
        vent.add_child(streak)
        chassis.add_child(vent)
        for kind in ['Catch', 'Dodge']:
            donor = read(source)
            jet = find(donor, b'##JetLCore')
            jet.name = ('##Hover' + kind + side).encode()
            jet.scale = .001
            vent = node('Hover' + kind + 'Vent' + side)
            vent.translation.x, vent.translation.y, vent.translation.z = -10, y, 12
            if kind == 'Dodge':
                #local -z exhaust points outwards; the opposite vent pushes the dodge
                sign = 1 if side == 'L' else -1
                r = vent.rotation
                r.m_22 = 0; r.m_23 = sign
                r.m_32 = -sign; r.m_33 = 0
            vent.add_child(jet)
            chassis.add_child(vent)
        donor = read(source)
        jet = find(donor, b'##JetLCore')
        jet.name = ('##HoverBrake' + side).encode()
        jet.scale = .001
        vent = node('HoverBrakeVent' + side)
        vent.translation.x, vent.translation.y, vent.translation.z = 40, y, 25
        #the donor streams down local -z; this basis points its plume forwards
        r = vent.rotation
        r.m_11 = 0; r.m_12 = 0; r.m_13 = 1
        r.m_21 = 0; r.m_22 = 1; r.m_23 = 0
        r.m_31 = -1; r.m_32 = 0; r.m_33 = 0
        vent.add_child(jet)
        chassis.add_child(vent)
        donor = read(source)
        heat = find(donor, b'##JetL')
        for child in list(heat.children):
            if child and b'RefractCloudMesh' not in child.name:
                heat.remove_child(child)
        heat.name = ('##HoverHeat' + side).encode()
        heat.scale = .001
        vent = node('HoverHeatVent' + side)
        vent.translation.x, vent.translation.y, vent.translation.z = -98, (17.7 if side == 'L' else -17.7), 25
        vent.rotation = find(donor, b'##JetVentL').rotation
        vent.add_child(heat)
        chassis.add_child(vent)


def validate(data):
    blocks = set(data.get_global_iterator())
    for parent in [data.roots[0], find(data, b'RotControl')]:
        for child in parent.children:
            if child and child.name in ADDED:
                assert child.collision_object is None
                for block in child.tree():
                    if isinstance(block, N.NiTimeController) and block.target:
                        assert block.target in blocks, 'controller target must belong to the exported asset'
    rates = []
    for name in [b'HoverDust', b'HoverSpray', b'HoverWakeDustL', b'HoverWakeDustR',
                 b'HoverWakeSprayL', b'HoverWakeSprayR']:
        obj = find(data, name)
        assert type(obj) is N.NiParticleSystem and obj.world_space
        assert obj.data.num_active == 0 and obj.data.bs_max_vertices == 64
        birth = obj.controller
        assert type(birth) is N.NiPSysEmitterCtlr and birth.target is obj
        assert birth.flags & 8 and not birth.flags & 32
        assert birth.interpolator.data is None and birth.interpolator.float_value == 0
        assert birth.visibility_interpolator.bool_value
        assert type(birth.next_controller) is N.NiPSysUpdateCtlr
        assert birth.next_controller.next_controller is None
        assert all(m.target is obj for m in obj.modifiers)
        assert not any(isinstance(m, (N.NiPSysSpawnModifier, N.NiPSysColliderManager,
                                     N.NiPSysGravityModifier)) for m in obj.modifiers)
        rates.append(birth.interpolator)
    assert len(set(map(id, rates))) == 6
    for side in 'LR':
        for name in ['##HoverBrake', '##HoverHeat', '##HoverCatch', '##HoverDodge', '##HoverTrail']:
            obj = find(data, (name + side).encode())
            assert abs(obj.scale - .001) < .00001
        for kind in ['Catch', 'Dodge']:
            r = find(data, ('Hover' + kind + 'Vent' + side).encode()).rotation
            exhaust = (-r.m_31, -r.m_32, -r.m_33)
            expected = (0, 0, -1) if kind == 'Catch' else (0, 1 if side == 'L' else -1, 0)
            assert exhaust == expected, (kind, side, exhaust)
    before = packed(data)
    install(data)
    assert packed(data) == before, 'idempotent rebuild'


if __name__ == '__main__':
    data = read(MESH.read_bytes())
    install(data)
    MESH.write_bytes(packed(data))
    validate(read(MESH.read_bytes()))
    print('hoverbike polish: native particle contracts, 384-particle cap and idempotent build passed')
