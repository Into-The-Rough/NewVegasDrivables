#!/usr/bin/env python3
"""Check the army jeep's models, textures, profile and registrations against its build report."""

import configparser
import hashlib
import json
import math
import os
import re
import struct
import sys
from pathlib import Path

if os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

import numpy as np
from pyffi.formats.nif import NifFormat as N

import add_jeep_army_records as records
from build_jeep_army import MASS, PROFILE, PROPS, VARIANTS
from car_driver_profiles import CAR_DRIVER_PROFILES

ROOT = Path(__file__).resolve().parents[1]
MESHES = ROOT / 'mod/meshes/drivables'
WORK = ROOT / 'assets/work/jeep_army'
VANILLA = ('textures\\vehicles\\', 'textures\\clutter\\', 'textures\\dlc04\\')
CORE = ('Bip01', 'Base', 'RotControl', 'Body', 'SteerFL', 'SteerFR', 'WheelFL', 'WheelFR', 'WheelRL', 'WheelRR',
        'Hood', 'BumperFront', 'BumperRear', 'HeadlightL', 'HeadlightR', 'BrakeLights', 'TowHitch', 'EngineSmoke',
        'Roadjeep_army_Speed', 'Roadjeep_army_Rpm', 'Roadjeep_army_Fuel')
SHAPES = ('JeepArmyBody', 'JeepArmyParts', 'JeepArmyBonnetPanel', 'JeepArmyBonnetInner', 'JeepArmyBayShell',
          'JeepArmyBayEngine_block', 'JeepArmyFrontBumperPanel', 'JeepArmyRearBumperPanel', 'JeepArmySeatPads',
          'JeepArmyRearSeatPads', 'JeepArmySteering', 'JeepArmyPedals', 'JeepArmyLamps', 'JeepArmyLampHousings',
          'HeadlampGlowL', 'HeadlampDeadL', 'RearLampBrakeGlowL', 'RearLampBrakeGlowR', 'RearLampDead0Brake',
          'RearLampDead1Brake', 'DrvDirtJeepArmyBody', 'DrvDirtJeepArmyBonnetPanel')
failures = []


def check(ok, message):
    if not ok:
        failures.append(message)


def load(path):
    data = N.Data()
    with path.open('rb') as stream:
        data.read(stream)
    return data


def names(root, kind):
    return [b.name.decode() for b in root.tree() if isinstance(b, kind) and b.name]


def world(shape, root):
    m = np.array(shape.get_transform(root).as_list()).reshape(4, 4)
    return (np.array([(v.x, v.y, v.z, 1.0) for v in shape.data.vertices]) @ m)[:, :3]


def textures(root, label):
    owners = {}
    for shape in root.tree():
        if not isinstance(shape, N.NiTriBasedGeom):
            continue
        for prop in shape.properties:
            if isinstance(prop, N.BSShaderPPLightingProperty):
                check(owners.setdefault(id(prop), shape.name) == shape.name,
                      f'{label}: {shape.name.decode()} shares a lighting property')
                #the fleet's lamp faces and dust skins are authored without tangents fleet-wide
                check(shape.data.extra_vectors_flags == 16 or not shape.name.startswith((b'JeepArmy', b'Wheel')),
                      f'{label}: {shape.name.decode()} has no tangents')
                for slot in (0, 1):
                    path = prop.texture_set.textures[slot].decode()
                    if path and not path.lower().startswith(VANILLA):
                        check((ROOT / 'mod' / path.replace('\\', '/')).is_file(), f'{label}: missing {path}')


def live(key, report):
    path = MESHES / key / f'{key}_onebody.nif'
    root = load(path).roots[0]
    nodes, shapes = names(root, N.NiNode), names(root, N.NiTriBasedGeom)
    for name in CORE:
        check(nodes.count(name) + names(root, N.BSValueNode).count(name) >= 1 and nodes.count(name) <= 1,
              f'{key}: node {name} is missing or repeated')
    for name in SHAPES:
        check(shapes.count(name) == 1, f'{key}: shape {name} occurs {shapes.count(name)} times')
    check(('JeepArmyGlass_Front' in shapes) == (key == 'jeep_army'), f'{key}: windscreen pane presence')
    bodies = [b for b in root.tree() if isinstance(b, N.bhkRigidBody)]
    check(len(bodies) == 1, f'{key}: {len(bodies)} rigid bodies')
    body = bodies[0]
    check(abs(body.mass - MASS) < 0.01 and body.motion_system == 3 and body.quality_type == 5
          and body.havok_col_filter.layer == 35, f'{key}: body is not the {MASS:.0f} kg moving hull')
    floor = min(v.z for shape in body.shape.sub_shapes for v in shape.vertices) * 7
    check(floor > 15, f'{key}: hull floor {floor:.1f} drags on the ground')
    #a shell with a pane carries the screen slab, a bent or broken frame holds no glass to shoot
    glazed = key == 'jeep_army'
    check(body.shape.num_sub_shapes == (4 if glazed else 3), f'{key}: {body.shape.num_sub_shapes} hull pieces')
    bumper = world(next(s for s in root.tree() if isinstance(s, N.NiTriShape) and s.name == b'JeepArmyFrontBumperPanel'), root)
    nose = max(v.x for v in body.shape.sub_shapes[-1].vertices) * 7
    check(abs(nose - bumper[:, 0].max()) < 0.01, f'{key}: collision nose ends at x {nose:.2f}, the bumper face at {bumper[:, 0].max():.2f}')
    chassis = np.array([(v.x, v.y, v.z) for shape in list(body.shape.sub_shapes)[:2] for v in shape.vertices])
    span = chassis.max(axis=0) - chassis.min(axis=0)
    centre = (chassis.min(axis=0) + chassis.max(axis=0)) / 2
    inertia = [MASS * (span[a] ** 2 + span[b] ** 2) / 12 for a, b in ((1, 2), (0, 2), (0, 1))]
    check(np.allclose((body.center.x, body.center.y, body.center.z), centre, atol=1e-4)
          and np.allclose((body.inertia.m_11, body.inertia.m_22, body.inertia.m_33), inertia, rtol=1e-5),
          f'{key}: centre of mass or inertia is not the chassis pieces\' own')
    if glazed:
        screen_shots(root, body)
    for wheel, spec in report['wheels'].items():
        node = next(b for b in root.tree() if isinstance(b, N.NiNode) and b.name == f'Wheel{wheel}'.encode())
        tyre = next(b for b in node.tree() if isinstance(b, N.NiTriShape) and b.name == f'Wheel{wheel}_Tire'.encode())
        check(tyre.skin_instance is not None, f'{key}: {wheel} tyre is not rigged')
        check(sum(1 for b in node.tree() if isinstance(b, N.NiNode) and re.fullmatch(rb'DrvTyre\d\d', b.name)) == 16,
              f'{key}: {wheel} tyre ring is incomplete')
        check(f'DrvTyreSparks{wheel}' in nodes, f'{key}: {wheel} has no spark mount')
        check(all(f'{kind}{wheel}' in names(root, N.BSValueNode) for kind in ('TireSmoke', 'TireDust')),
              f'{key}: {wheel} has no smoke or dust emitter')
        #tread normals must face away from the axle, a mirrored wheel passes every other normal check
        vertices, normals = tyre.get_skin_deformation()[:2]
        radial = np.array([(v.x, v.y, v.z) for v in vertices])
        radial[:, 1] = 0
        reach = np.linalg.norm(radial, axis=1)
        tread = reach > 0.93 * spec['radius']
        outward = np.einsum('ij,ij->i', np.array([(n.x, n.y, n.z) for n in normals])[tread],
                            radial[tread] / reach[tread, None])
        check(np.median(outward) > 0.8, f'{key}: {wheel} tread normals face inward ({np.median(outward):.2f})')
    points = np.vstack([world(s, root) for s in root.tree() if isinstance(s, N.NiTriShape) and not s.skin_instance
                        and not s.name.startswith((b'HeadlightCone', b'TowHitch', b'Headlamp', b'RearLamp'))])
    check(-1 < points[:, 2].min() and abs(points[:, 1].min() + points[:, 1].max()) < 12,
          f'{key}: model is off the ground plane or off centre')
    textures(root, key)
    return root


def hull_entry(shape, origin, direction):
    """distance at which a ray enters one convex hull piece, game units, None on a miss"""
    enter, leave = -np.inf, np.inf
    for plane in shape.normals:
        normal = np.array((plane.x, plane.y, plane.z))
        height = normal @ origin / 7 + plane.w
        rate = normal @ direction / 7
        if abs(rate) < 1e-9:
            if height > 0:
                return None
        elif rate < 0:
            enter = max(enter, -height / rate)
        else:
            leave = min(leave, -height / rate)
    return enter if 0 <= enter <= leave else None


def visible_triangles(root):
    """world triangles of every shape the engine's pick would see, culled branches and lamp beams left out"""
    out = []

    def visit(node, hidden):
        hidden = hidden or bool(node.flags & 1)
        if isinstance(node, N.NiTriShape) and not hidden and not node.name.startswith(b'HeadlightCone'):
            if node.skin_instance:
                points = np.array([(v.x, v.y, v.z, 1.0) for v in node.get_skin_deformation()[0]])
                matrix = np.array(node.skin_instance.skeleton_root.get_transform(root).as_list()).reshape(4, 4)
                points = (points @ matrix)[:, :3]
            else:
                points = world(node, root)
            out.append((node.name.decode(), points[np.array(list(node.data.get_triangles()))]))
        for child in getattr(node, 'children', []):
            if child is not None:
                visit(child, hidden)

    visit(root, False)
    return out


def nearest_pick(shapes, origin, direction, limit):
    best = (np.inf, None)
    for name, tris in shapes:
        a, e1, e2 = tris[:, 0], tris[:, 1] - tris[:, 0], tris[:, 2] - tris[:, 0]
        h = np.cross(direction, e2)
        det = np.einsum('ij,ij->i', e1, h)
        ok = np.abs(det) > 1e-9
        inv = np.where(ok, 1 / np.where(ok, det, 1), 0)
        s = origin - a
        u = np.einsum('ij,ij->i', s, h) * inv
        q = np.cross(s, e1)
        v = (q @ direction) * inv
        t = np.einsum('ij,ij->i', e2, q) * inv
        #a ray along a shared edge must not slip between the two triangles
        hit = ok & (u >= -1e-6) & (v >= -1e-6) & (u + v <= 1 + 1e-6) & (t >= 0) & (t <= limit)
        if hit.any() and t[hit].min() < best[0]:
            best = (float(t[hit].min()), name)
    return best


def screen_shots(root, body):
    """rounds at the pane from the front, the front quarters, above and behind: each must land on the screen slab first,
    and the engine-side pick from that contact must name the pane as the nearest visible shape in reach"""
    pieces = list(body.shape.sub_shapes)
    shapes = visible_triangles(root)
    pane = next(tris for name, tris in shapes if name == 'JeepArmyGlass_Front').reshape(-1, 3)
    low, high = pane.min(axis=0), pane.max(axis=0)
    middle = (low + high) / 2
    radius = max(np.linalg.norm(tris.reshape(-1, 3), axis=1).max() for _, tris in shapes)
    shooters = [(300.0, 0.0, middle[2]), (260.0, 150.0, middle[2]), (260.0, -150.0, middle[2]),
                (260.0, 0.0, middle[2] + 70), (-300.0, 0.0, middle[2])]
    for shooter in shooters:
        for fy in (-0.7, -0.35, 0.0, 0.35, 0.7):
            for fz in (-0.6, 0.0, 0.6):
                #the pane leans, so its x at this height is read off its own corners
                z = middle[2] + fz * (high[2] - low[2]) / 2
                x = np.interp(z, (low[2], high[2]), (high[0], low[0]))
                target = np.array((x, middle[1] + fy * (high[1] - low[1]) / 2, z))
                origin = np.array(shooter)
                direction = (target - origin) / np.linalg.norm(target - origin)
                entries = [hull_entry(piece, origin, direction) for piece in pieces]
                label = f'shot from {shooter} at pane {fy:+.2f}/{fz:+.2f}'
                if entries[2] is None or any(e is not None and e <= entries[2] for e in entries[:2] + entries[3:]):
                    check(False, f'{label}: hull pieces met at {entries}, the screen slab is not first')
                    continue
                #BonnetDamage::MakeShotRay then CaptureGlassShot's reach
                backtrack = min(96.0, entries[2])
                contact = origin + direction * entries[2]
                distance, name = nearest_pick(shapes, contact - direction * backtrack, direction,
                                              backtrack + 96.0 + 2 * radius)
                check(name == 'JeepArmyGlass_Front', f'{label}: pick names {name} at {distance:.1f}, not the pane')


def wreck():
    root = load(MESHES / 'jeep_army/jeep_army_hulk.nif').roots[0]
    body = root.collision_object.body
    check(root.name == b'DrivablesDynamicWreck' and root.collision_object.flags == 13
          and body.motion_system == 3 and body.quality_type == 5 and body.shape.num_sub_shapes == 8,
          'wreck is not an eight hull dynamic wreck')
    shapes = [b for b in root.tree() if isinstance(b, N.NiTriBasedGeom)]
    check(not any(s.skin_instance for s in shapes), 'wreck carries skinned geometry')
    check(not any(s.name.endswith(b'_Tire') for s in shapes), 'wreck kept its tyres')
    textures(root, 'wreck')


def props(report):
    for part in report['parts']:
        filename, form, mass = PROPS[part['node']]
        root = load(MESHES / 'jeep_army' / filename).roots[0]
        body = root.collision_object.body
        check(root.name.decode() == part['marker'] and abs(body.mass - mass) < 0.01, f'{filename}: marker or mass')
        check(part['prop'] == form, f'{filename}: prop form')
        textures(root, filename)


def dds():
    for path in sorted((ROOT / 'mod/textures/drivables').glob('jeep_army_*.dds')):
        head = path.read_bytes()[:128]
        height, width = struct.unpack_from('<II', head, 12)
        mips = struct.unpack_from('<I', head, 28)[0]
        check(head[84:88] in (b'DXT1', b'DXT5') and width & (width - 1) == 0 and height & (height - 1) == 0
              and mips == int(math.log2(max(width, height))) + 1, f'{path.name}: format, size or mip chain')
        blocks = sum(max(1, (width >> i) + 3 >> 2) * max(1, (height >> i) + 3 >> 2)
                     * (8 if head[84:88] == b'DXT1' else 16) for i in range(mips))
        check(path.stat().st_size == 128 + blocks, f'{path.name}: payload size')


def source():
    text = (ROOT / 'assets/source/jeep_army/SOURCE.md').read_text()
    for name, digest in re.findall(r'\| `([^`]+)` \| `[^`]+` \| `([0-9a-f]{64})` \|', text):
        path = ROOT / 'assets/source/jeep_army/original' / name
        check(hashlib.sha256(path.read_bytes()).hexdigest() == digest, f'source {name} hash')


def profile(report):
    parser = configparser.ConfigParser(interpolation=None, strict=False)
    parser.optionxform = str
    parser.read(ROOT / 'config/NewVegasDrivables.ini', encoding='utf-8')
    section = next((parser[s] for s in parser.sections() if parser[s].get('sForm', '').endswith(f'|{PROFILE:06X}')), None)
    if section is None:
        return check(False, 'no profile names the jeep form')
    wheels = report['wheels']
    expected = {
        'fDynamicsFrontDistance': wheels['FL']['centre'][0], 'fDynamicsRearDistance': -wheels['RL']['centre'][0],
        'fDynamicsHalfTrack': (wheels['FL']['centre'][1] - wheels['FR']['centre'][1]) / 2,
        'wheelRadiusUnitF': wheels['FL']['radius'], 'wheelRadiusUnitR': wheels['RL']['radius'],
        'fDriverSeatFwd': report['seat'][0], 'fDriverSeatSide': report['seat'][1], 'fDriverSeatZ': report['seat'][2],
        'fMass': MASS,
    }
    for key, value in expected.items():
        check(abs(float(section[key]) - value) < 0.01, f'profile {key}={section[key]} but the model gives {value:.3f}')
    neutral = -float(section['restLengthF']) + 58 - float(section['wheelRadiusUnitF'])
    check(abs(float(section['WheelUpF']) - (neutral - float(section['WheelTravelDownF']))) < 0.01,
          'profile WheelUpF is not the neutral wheel less its droop')
    liveries = [f'{form & 0xFFFFFF:06X}' for form in records.LIVERIES]
    check(section['sLiveryIDs'].split(',') == liveries, 'profile liveries do not match the records')
    check(section['sHulkID'] == f'{records.VEHICLES[1][0] & 0xFFFFFF:06X}', 'profile wreck does not match the records')
    driver = CAR_DRIVER_PROFILES.get('jeep_army')
    if driver is None:
        return check(False, 'no driver profile')
    check(np.allclose(driver['seat'], report['seat'], atol=0.01), 'driver seat differs from the model')
    for side, pedal in zip('LR', report['pedals']):
        check(np.allclose(driver['pedals'][side], pedal, atol=0.01), f'driver pedal {side} differs from the model')
    wheel = report['steering']
    for side, sign in (('L', 1), ('R', -1)):
        grip = np.array(driver['wheel_grips'][side]) - wheel['centre']
        check(abs(np.linalg.norm(grip) - wheel['radius']) < 1.0 and abs(grip @ np.array(wheel['axis'])) < 0.5
              and grip[1] * sign > 0, f'driver grip {side} is off the steering rim')


def registrations(report):
    manifest = json.loads((ROOT / 'tools/esp_manifest.json').read_text())
    found = {r.get('editor_id'): r for g in manifest['groups'] for r in g.get('records', [])}
    for form, _, edid, _, model in records.VEHICLES:
        record = found.get(edid)
        if record is None:
            check(False, f'{edid} is not in the plugin manifest')
            continue
        check(int(record['form_id'], 16) == form, f'{edid} form')
        if form in records.LIVERIES:
            mods = next((s['hex'] for s in record['subrecords'] if s['type'] == 'MODS'), None)
            check(mods == records.mods(model), f'{edid} loose panel swaps are stale')
    sources = {
        'drivables/VehicleGlass.h': ('"JeepArmyGlass_Front"', f'kJeepArmyProfile = 0x{PROFILE:06X}'),
        'drivables/CarAnim.cpp': (f'kJeepArmyBaseLow = 0x{PROFILE:08X}', '"jeep_army\\\\"'),
        'drivables/RoadInstrumentPolicy.h': ('"Roadjeep_army_Speed"',),
        'drivables/BonnetProfiles.h': (f'{{0x{PROFILE:06X}, 0x{PROPS["Hood"][1]:06X}, "Hood"',),
        'drivables/BumperProfiles.h': (f'{{0x{PROFILE:06X}, 2,',),
        'drivables/RearLightProfiles.h': (f'{{0x{PROFILE:06X}, 2,',),
    }
    for path, needles in sources.items():
        text = (ROOT / path).read_text()
        for needle in needles:
            check(needle in text, f'{path} lacks {needle}')


def main():
    report = json.loads((WORK / 'build_report.json').read_text())['live']
    source()
    dds()
    for key in VARIANTS.values():
        live(key, report)
    wreck()
    props(report)
    profile(report)
    registrations(report)
    if failures:
        print('\n'.join(failures))
        raise SystemExit(f'{len(failures)} army jeep checks failed')
    print('army jeep: source, textures, three shells, wreck, loose panels, profile and registrations pass')


if __name__ == '__main__':
    main()
