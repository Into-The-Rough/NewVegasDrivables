#!/usr/bin/env python3
"""Export an original procedural road-car example from dimensions; no donor assets."""
import argparse
import json
import math
import os
from pathlib import Path
import struct
import subprocess
import sys

if os.environ.get('PYTHONHASHSEED') != '0':
    raise SystemExit(subprocess.call([sys.executable] + sys.argv, env={**os.environ, 'PYTHONHASHSEED': '0'}))

TOOLS = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(TOOLS))
import numpy as np
from author_kit.pyffi_compat import load_nif
N = load_nif()
from build_phys_proxy import convex_shape, UNITS_PER_HAVOK
from make_esp import build_record
from drivables_author import create, locate, FORM
from author_kit.assets import inspect_nif, find_file


def node(name, parent=None, position=(0, 0, 0)):
    value = N.NiNode()
    value.name = name.encode()
    value.flags = 14
    value.translation.x, value.translation.y, value.translation.z = position
    if parent:
        parent.add_child(value)
    return value


def texture(path, colour):
    #uncompressed 4x4 rgba dds, authored here instead of depending on game art
    rgba = bytes((*colour, 255)) * 16
    header = [124, 0x100F, 4, 4, 16, 0, 0] + [0] * 11
    header += [32, 0x41, 0, 32, 0xFF, 0xFF00, 0xFF0000, 0xFF000000]
    header += [0x1000, 0, 0, 0, 0]
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(b'DDS ' + struct.pack('<31I', *header) + rgba)


def geometry(name, vertices, triangles, parent, texture_path):
    shape = N.NiTriShape()
    shape.name = name.encode()
    shape.flags = 14
    data = N.NiTriShapeData()
    shape.data = data
    data.num_vertices = len(vertices)
    data.has_vertices = True
    data.vertices.update_size()
    for item, xyz in zip(data.vertices, vertices):
        item.x, item.y, item.z = xyz
    data.has_normals = True
    data.normals.update_size()
    data.num_uv_sets = 1
    data.uv_sets.update_size()
    normals = np.zeros((len(vertices), 3))
    for a, b, c in triangles:
        normal = np.cross(np.array(vertices[b]) - vertices[a], np.array(vertices[c]) - vertices[a])
        for index in (a, b, c):
            normals[index] += normal
    for item, normal in zip(data.normals, normals):
        normal /= np.linalg.norm(normal)
        item.x, item.y, item.z = normal
    for index, uv in enumerate(data.uv_sets[0]):
        uv.u, uv.v = index % 2, (index // 2) % 2
    data.set_triangles(triangles)
    data.update_center_radius()
    material = N.NiMaterialProperty()
    material.name = name.encode()
    material.alpha = 1
    material.glossiness = 15
    material.emit_multi = 0
    material.diffuse_color.r = material.diffuse_color.g = material.diffuse_color.b = 1
    shader = N.BSShaderPPLightingProperty()
    shader.shader_flags.sf_z_buffer_test = 1
    shader.shader_flags.sf_skinned = 0
    shader.shader_flags.sf_specular = 0
    shader.shader_flags_2.sf_2_z_buffer_write = 1
    shader.shader_flags_2.sf_2_skip_normal_maps = 1
    textures = N.BSShaderTextureSet()
    textures.num_textures = 6
    textures.textures.update_size()
    textures.textures[0] = texture_path.encode()
    shader.texture_set = textures
    shape.add_property(material)
    shape.add_property(shader)
    parent.add_child(shape)
    return shape


def box(name, bounds, parent, texture_path):
    x0, y0, z0, x1, y1, z1 = bounds
    vertices = [(x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0),
                (x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)]
    triangles = [(0, 2, 1), (0, 3, 2), (4, 5, 6), (4, 6, 7),
                 (0, 1, 5), (0, 5, 4), (1, 2, 6), (1, 6, 5),
                 (2, 3, 7), (2, 7, 6), (3, 0, 4), (3, 4, 7)]
    return geometry(name, vertices, triangles, parent, texture_path)


def wheel(name, radius, half_width, parent, texture_path):
    steps = 16
    vertices = [(radius * math.cos(n * math.tau / steps), side * half_width,
                 radius * math.sin(n * math.tau / steps)) for side in (-1, 1) for n in range(steps)]
    vertices.extend([(0, -half_width, 0), (0, half_width, 0)])
    triangles = []
    for n in range(steps):
        after = (n + 1) % steps
        triangles += [(n, n + steps, after + steps), (n, after + steps, after),
                      (2 * steps, n, after), (2 * steps + 1, after + steps, n + steps)]
    return geometry(name, vertices, triangles, parent, texture_path)


def collision(root, mass, bounds, prop=False):
    x0, y0, z0, x1, y1, z1 = bounds
    points = np.array([[x, y, z] for x in (x0, x1) for y in (y0, y1) for z in (z0, z1)])
    body = N.bhkRigidBody() if prop else N.bhkRigidBodyT()
    body.shape, vertices, _ = convex_shape(points, 5)
    low, high = vertices.min(axis=0), vertices.max(axis=0)
    body.center.x, body.center.y, body.center.z = (low + high) * .5
    x, y, z = high - low
    body.inertia.m_11 = mass * (y * y + z * z) / 12
    body.inertia.m_22 = mass * (x * x + z * z) / 12
    body.inertia.m_33 = mass * (x * x + y * y) / 12
    body.mass = mass
    #matches the accepted onebody authoring contract in build_vehicle_onebody/build_phys_proxy
    body.motion_system = 3
    body.quality_type = 5
    body.havok_col_filter.layer = body.havok_col_filter_copy.layer = 35
    body.collision_response = 1
    body.deactivator_type = 1
    body.solver_deactivation = 1
    body.linear_damping = 0
    body.angular_damping = .05
    body.friction = .8
    body.restitution = .04
    body.max_linear_velocity = 1068
    body.max_angular_velocity = 31.57
    body.unknown_byte = 0
    body.unknown_3_ints[2] = -2147483648
    body.unknown_6_shorts[2] = 1
    body.unknown_6_shorts[3] = 65535
    body.unknown_int_6 = body.unknown_int_7 = body.unknown_int_8 = 0
    obj = N.bhkCollisionObject()
    obj.flags = 1
    obj.target, obj.body = root, body
    root.collision_object = obj
    flags = N.BSXFlags()
    flags.name, flags.integer_data = b'BSX', 130
    root.add_extra_data(flags)
    if prop:
        body.motion_system, body.quality_type = 4, 3
        body.deactivator_type = body.solver_deactivation = 2
        body.linear_damping, body.angular_damping, body.friction = .08, .2, .55
        body.havok_col_filter.layer = body.havok_col_filter_copy.layer = 10
        body.havok_col_filter.flags_and_part_number = body.havok_col_filter_copy.flags_and_part_number = 0x40
        obj.flags, flags.integer_data = 13, 322
        shape = N.bhkBoxShape()
        shape.material.material, shape.radius = 0, .05
        shape.dimensions.x, shape.dimensions.y, shape.dimensions.z = (high - low) * .5
        body.shape = shape


def write_model(spec, data):
    resource = 'textures/' + spec['id']
    texture(data / resource / 'body.dds', spec['bodyColour'])
    texture(data / resource / 'tyre.dds', [28, 29, 30])
    nif = N.Data(version=0x14020007, user_version=11, user_version_2=34)
    nif.header.endian_type = 1
    root = N.BSFadeNode()
    root.name, root.flags = spec['name'].encode(), 14
    nif.roots = [root]
    bip = node('Bip01', root)
    base = node('Base', bip)
    control = node('RotControl', base)
    body = node('Body', control)
    box('Chassis', spec['bodyBounds'], body, resource + '/body.dds')
    seat_x, seat_y, seat_z = spec['driverAnchor']
    box('SeatBack', [seat_x - 27, seat_y - 22, seat_z, seat_x - 19, seat_y + 22, seat_z + 42], body, resource + '/tyre.dds')
    node('DriverSeat', body, spec['driverAnchor'])
    if spec.get('bonnet'):
        hinge, bonnet_bounds, _, _ = bonnet_geometry(spec)
        hood = node('Hood', body, hinge)
        box('BonnetPanel', bonnet_bounds, hood, resource + '/body.dds')
    radius = spec['wheelRadius']
    for label, x, y in [('FL', spec['frontAxle'], spec['halfTrack']), ('FR', spec['frontAxle'], -spec['halfTrack']),
                         ('RL', spec['rearAxle'], spec['halfTrack']), ('RR', spec['rearAxle'], -spec['halfTrack'])]:
        parent = node('Steer' + label, control, (x, y, radius)) if label[0] == 'F' else control
        spin = node('Wheel' + label, parent, (0, 0, 0) if label[0] == 'F' else (x, y, radius))
        wheel('Tyre' + label, radius, spec['wheelHalfWidth'], spin, resource + '/tyre.dds')
    collision(root, spec['mass'], spec['bodyBounds'])
    path = data / 'meshes' / spec['id'] / 'coupe.nif'
    path.parent.mkdir(parents=True)
    with path.open('wb') as stream:
        nif.write(stream)
    inspect_nif(path, lambda value: find_file(data, value), road_rig=True)
    check = N.Data()
    with path.open('rb') as stream:
        check.read(stream)
    measured = check.roots[0].collision_object.body
    points = [(v.x * UNITS_PER_HAVOK, v.y * UNITS_PER_HAVOK, v.z * UNITS_PER_HAVOK) for v in measured.shape.vertices]
    expected = spec['bodyBounds']
    actual = [min(p[i] for p in points) for i in range(3)] + [max(p[i] for p in points) for i in range(3)]
    if any(abs(a - b) > .001 for a, b in zip(expected, actual)):
        raise ValueError('serialized collision bounds differ from authored dimensions')
    files = ['meshes/' + spec['id'] + '/coupe.nif', resource + '/body.dds', resource + '/tyre.dds']
    if spec.get('bonnet'):
        _, _, _, bounds = bonnet_geometry(spec)
        prop_root = N.BSFadeNode()
        prop_root.name, prop_root.flags = b'ExampleBlueBonnetDebris', 14
        box('BonnetPanel', bounds, prop_root, resource + '/body.dds')
        collision(prop_root, 25, bounds, prop=True)
        nif.roots = [prop_root]
        prop_path = path.with_name('bonnet.nif')
        with prop_path.open('wb') as stream:
            nif.write(stream)
        inspect_nif(prop_path, lambda value: find_file(data, value))
        files.append('meshes/' + spec['id'] + '/bonnet.nif')
    return files


def bonnet_geometry(spec):
    bounds = spec['bodyBounds']
    hinge = [spec['frontAxle'] * .3, 0, bounds[5] + 1]
    half_span = [(bounds[3] - 5 - hinge[0]) / 2, bounds[4] - 3, 2]
    offset = [half_span[0], 0, half_span[2]]
    panel = [0, -half_span[1], 0, half_span[0] * 2, half_span[1], half_span[2] * 2]
    prop = [-v for v in half_span] + half_span
    return hinge, panel, offset, prop


def esp_record(signature, form_id, items):
    return build_record({'signature': signature, 'form_id': f'{form_id:08X}', 'flags': '00000000',
        'revision': '00000000', 'version': 15, 'unknown': 0, 'subrecords': items})


def write_plugin(spec, data):
    header = esp_record('TES4', 0, [{'type': 'HEDR', 'hex': struct.pack('<fII', 1.34, 2 if spec.get('bonnet') else 1, 0x1236 if spec.get('bonnet') else 0x1235).hex()},
        {'type': 'CNAM', 'text': 'Drivables author kit\0'}, {'type': 'MAST', 'text': 'FalloutNV.esm\0'}, {'type': 'DATA', 'hex': bytes(8).hex()}])
    body = esp_record('CONT', 0x01001234, [{'type': 'EDID', 'text': spec['id'].replace('.', '_') + '_coupe\0'},
        {'type': 'OBND', 'hex': struct.pack('<6h', *[int(v) for v in spec['bodyBounds']]).hex()},
        {'type': 'FULL', 'text': spec['name'] + '\0'}, {'type': 'MODL', 'text': spec['id'] + '\\coupe.nif\0'},
        {'type': 'DATA', 'hex': struct.pack('<Bf', 0, 0.0).hex()}])
    group = b'GRUP' + struct.pack('<I', 24 + len(body)) + b'CONT' + bytes(12)
    content = header + group + body
    if spec.get('bonnet'):
        _, _, _, bounds = bonnet_geometry(spec)
        prop = esp_record('MSTT', 0x01001235, [{'type': 'EDID', 'text': spec['id'].replace('.', '_') + '_bonnet\0'},
            {'type': 'OBND', 'hex': struct.pack('<6h', *[int(v) for v in bounds]).hex()},
            {'type': 'MODL', 'text': spec['id'] + '\\bonnet.nif\0'}, {'type': 'DATA', 'hex': '00'}])
        content += b'GRUP' + struct.pack('<I', 24 + len(prop)) + b'MSTT' + bytes(12) + prop
    (data / spec['plugin']).write_bytes(content)


def export(source, output):
    spec = json.loads(source.read_text())
    if spec.get('format') != 1 or not FORM.fullmatch(spec.get('plugin', '') + '|001234'):
        raise ValueError('expected format 1 and a plain ESP/ESM filename')
    if any(ord(c) < 32 for c in spec.get('name', '')) or not spec.get('name', '').isascii() or not 1 <= len(spec['name']) <= 25:
        raise ValueError('name must be 1..25 ASCII characters')
    for key, count in (('bodyBounds', 6), ('driverAnchor', 3), ('bodyColour', 3)):
        if len(spec[key]) != count or not all(isinstance(v, (int, float)) and math.isfinite(v) for v in spec[key]):
            raise ValueError(key + ' has invalid components')
    if any(not isinstance(v, int) or not 0 <= v <= 255 for v in spec['bodyColour']):
        raise ValueError('bodyColour must have three integer RGB channels')
    if any(abs(v) > 32000 for v in spec['bodyBounds']):
        raise ValueError('bodyBounds exceed ESP short-coordinate range')
    if not math.isfinite(spec['rearAxle']) or not all(math.isfinite(r) and r > 0 for r in spec['gearRatios']):
        raise ValueError('rear axle and gear ratios must be finite')
    if any(b >= a for a, b in zip(spec['gearRatios'], spec['gearRatios'][1:])):
        raise ValueError('gear ratios must decrease')
    for key in ('mass', 'frontAxle', 'halfTrack', 'wheelRadius', 'wheelHalfWidth', 'engineTorque', 'brakeTorque'):
        if not math.isfinite(spec[key]) or spec[key] <= 0:
            raise ValueError(key + ' must be positive and finite')
    if spec['rearAxle'] >= 0 or not 1 <= len(spec['gearRatios']) <= 6:
        raise ValueError('rear axle must be negative; gear count must be 1..6')
    bounds = spec['bodyBounds']
    if len(bounds) != 6 or any(a >= b for a, b in zip(bounds[:3], bounds[3:])):
        raise ValueError('invalid body bounds')
    create('road-car-v1', spec['id'], output)
    data, folder = locate(output)
    (folder / 'pack.ini').write_text(f'[Pack]\niFormatVersion=1\nsID={spec["id"]}\nsName={spec["name"]}\nsRequiredPlugins={spec["plugin"]},FalloutNV.esm\n\n[Files]\nsVehicles=vehicles/coupe.ini\n')
    if spec.get('bonnet'):
        manifest = folder / 'pack.ini'
        manifest.write_text(manifest.read_text() + 'sParts=parts/body.ini\n')
        (folder / 'parts').mkdir()
        hinge, _, offset, _ = bonnet_geometry(spec)
        (folder / 'parts/body.ini').write_text('[Bonnet hood]\nsParts=' + spec['id'] + ':body\nsProp=' + spec['plugin'] + '|001235\nsNode=Hood\nsMarker=ExampleBlueBonnetDebris\nvCenterOffset=' + ','.join(str(v) for v in offset) + '\nfContactMinimumX=' + str(hinge[0] - 4) + '\n')
    assets = write_model(spec, data)
    license_name = spec['plugin'].rsplit('.', 1)[0] + '.LICENSE.txt'
    (data / license_name).write_text('Original Drivables author-kit example. Geometry, textures, generated ESP and source JSON: CC0-1.0. No donor assets.\n')
    assets.append(license_name)
    write_plugin(spec, data)
    radius, track = spec['wheelRadius'], spec['halfTrack']
    seat = spec['driverAnchor']
    fitted = {'sForm': spec['plugin'] + '|001234', 'sPrompt': 'Drive ' + spec['name'], 'sDriverIdleID': 'FalloutNV.esm|003BCB',
        'fMass': spec['mass'], 'fDynamicsFrontDistance': spec['frontAxle'], 'fDynamicsRearDistance': -spec['rearAxle'],
        'fDynamicsHalfTrack': track, 'fSuspensionHalfTrackF': track, 'fSuspensionHalfTrackR': track,
        'fDynamicsCGHeight': (bounds[2] + bounds[5]) / 2, 'wheelRadiusUnitF': radius, 'wheelRadiusUnitR': radius,
        'wheelHalfWidthUnitF': spec['wheelHalfWidth'], 'wheelHalfWidthUnitR': spec['wheelHalfWidth'],
        'restLengthF': radius, 'restLengthR': radius, 'WheelUpF': 0, 'WheelUpR': 0,
        'fProbeFrontPosX': spec['frontAxle'], 'fProbeFrontPosZ': radius * 2, 'fProbeRearPosX': spec['rearAxle'],
        'fProbeRear2PosX': spec['rearAxle'] / 2, 'fProbeRearPosZ': radius * 2, 'fProbeHalfWidth': track,
        'fProbeHeight': radius * 2, 'fProbeDepthTolerance': radius * 2,
        'fDriverSeatFwd': seat[0], 'fDriverSeatSide': seat[1], 'fDriverSeatZ': seat[2],
        'fSeat1stFwd': seat[0], 'fSeat1stZ': seat[2] + 72, 'fSeat1stCameraZOffset': 0,
        'fExitSideOffset': track + 70, 'camDistMin': (bounds[3] - bounds[0]) * 1.8, 'camOffsetZ': 35,
        'fEngineTorque': spec['engineTorque'], 'fBrakeTorque': spec['brakeTorque'], 'iGears': len(spec['gearRatios']),
        'fFinalDrive': 3.9, 'fReverseRatio': 3.4, 'fEngineIdleRPM': 850, 'fEngineRedlineRPM': 5800}
    if spec.get('bonnet'):
        fitted.update({'sParts': spec['id'] + ':body', 'bHoodDamage': 1})
    fitted.update({'fGearRatio' + str(i + 1): ratio for i, ratio in enumerate(spec['gearRatios'])})
    path = folder / 'vehicles/coupe.ini'
    lines = []
    for line in path.read_text().splitlines():
        key = line.split('=')[0]
        if line.startswith(';'):
            continue
        lines.append(f'{key}={fitted.pop(key)}' if key in fitted else line)
    lines.extend(f'{key}={value}' for key, value in fitted.items())
    path.write_text('\n'.join(lines) + '\n')
    (output / 'authoring.json').write_text(json.dumps({'format': 1, 'installFiles': [spec['plugin'], *assets]}, indent=2) + '\n')
    (output / 'source.json').write_text(json.dumps(spec, indent=2) + '\n')
    (output / 'README.txt').write_text('Original procedural author-kit example. No donor assets.\n'
        'Geometry, textures and source JSON may be used under CC0-1.0.\n'
        'The two examples deliberately use the same local FormID 001234 in different ESPs.\n'
        'Offline geometry and file checks passed during export; no in-game verification has been performed.\n'
        'Driver fit, camera fit, handling, collision and save/load still need a human playtest.\n'
        'No custom sound, wreck or transitions are provided. Blue includes a detachable bonnet.\n'
        'Install Data contents as a separate mod and activate this ESP.\n'
        'Spawn with player.placeatme <resolved form ID> using the ESP load index plus 001234.\n')
    print('Exported offline example:', output)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    export(args.source, args.output)
