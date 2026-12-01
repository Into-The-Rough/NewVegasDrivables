"""Author the stand, detachable trim and independently breakable rear lenses."""

import argparse
import copy
import io
import json
import math
import re
import struct
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat as N
from author_motorcycle_mudguard import ROOT, TARGET, load, find, parent, points, LAMPS, author as author_mudguard
from build_vehicle_onebody import new_shape, set_bound
from build_vehicle_door_props import box_body
from build_highwayman_bonnet import copy_properties, detached_data
from make_esp import DEFAULT_MANIFEST, manifest_records, update_metadata, write_atomic

PARTS = (
    ('Mudguard', b'Anims_Steer_Fendr_2', 0xBC5, 35, 3),
    ('Rack', b'Moto_Trunk_', 0xBC6, 55, 5),
)


def save(model, path):
    stream = io.BytesIO()
    model.write(stream)
    write_atomic(path, stream.getvalue())


def node(name):
    n = N.NiNode()
    n.name = name.encode()
    n.flags = 14
    n.rotation.set_identity()
    n.scale = 1
    return n


def mesh(source, name, vertices, triangles):
    data = N.NiTriShapeData()
    data.num_vertices = len(vertices)
    data.has_vertices = True
    data.vertices.update_size()
    for v, xyz in zip(data.vertices, vertices):
        v.x, v.y, v.z = xyz
    data.set_triangles(triangles)
    normals = np.zeros((len(vertices), 3))
    for a, b, c in triangles:
        normal = np.cross(np.array(vertices[b])-vertices[a], np.array(vertices[c])-vertices[a])
        for i in (a, b, c):
            normals[i] += normal
    data.has_normals = True
    data.normals.update_size()
    for n, value in zip(data.normals, normals):
        n.x, n.y, n.z = value/np.linalg.norm(value)
    set_bound(data)
    shape = new_shape(source, name, data)
    shape.rotation.set_identity()
    shape.translation.x = shape.translation.y = shape.translation.z = 0
    shape.scale = 1
    data.num_uv_sets = 1
    data.uv_sets.update_size()
    for i, uv in enumerate(data.uv_sets[0]):
        uv.u = .52+(i%8)*.005
        uv.v = .52+(i//8)*.04
    copy_properties(shape, source, load(TARGET))
    shape.update_tangent_space()
    return shape


def rod(source, name, start, end, radius):
    a, b = np.array(start, dtype=float), np.array(end, dtype=float)
    axis = b-a
    axis /= np.linalg.norm(axis)
    u = np.cross(axis, [0, 1, 0] if abs(axis[0]) > .9 else [1, 0, 0])
    u /= np.linalg.norm(u)
    v = np.cross(axis, u)
    vertices = [p+radius*(u*math.cos(t)+v*math.sin(t))
                for p in (a, b) for t in np.arange(8)*math.pi/4]
    triangles = []
    for i in range(8):
        j = (i+1) % 8
        triangles += [(i, j, j+8), (i, j+8, i+8)]
    triangles += [(0, i+1, i) for i in range(1, 7)]
    triangles += [(8, i+8, i+9) for i in range(1, 7)]
    return mesh(source, name, vertices, triangles)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--trim-only", action="store_true")
    args = parser.parse_args()
    model = load(TARGET)
    root = model.roots[0]
    collision = root.collision_object.get_hash()
    author_mudguard(root)
    #derive debris and hit bounds from the float precision actually stored in the nif
    stream = io.BytesIO()
    model.write(stream)
    stream.seek(0)
    model = N.Data()
    model.read(stream)
    root = model.roots[0]
    body = find(root, b'Body')
    rows = []
    manifest = json.loads(DEFAULT_MANIFEST.read_text())
    donor = load(ROOT/'mod/meshes/drivables/clutter/jerry_can.nif')
    for label, shape_name, prop, health, mass in PARTS:
        shape = find(root, shape_name)
        wrapper_name = 'DrvMotorcycle'+label+'Damage'
        shapes = [shape, *(find(root, name) for name in LAMPS)] if label == "Mudguard" else [shape]
        owner = parent(root, shape)
        if owner.name != wrapper_name.encode():
            wrapper = node(wrapper_name)
            for part in shapes:
                assert parent(root, part) is owner
                owner.remove_child(part)
                wrapper.add_child(part)
            owner.add_child(wrapper)
        else:
            wrapper = owner
        #debris keeps the wrapper's axes and unit scale, even under the scaled fork
        assert list(wrapper.children) == shapes
        local = np.concatenate([points(part, wrapper) for part in shapes])
        world = np.concatenate([points(part, root) for part in shapes])
        center = (local.min(0)+local.max(0))*.5
        scale = np.linalg.norm(np.array(wrapper.get_transform(root).as_list())[0, :3])
        debris_root = N.BSFadeNode()
        debris_root.name = ('Motorcycle'+label+'Debris').encode()
        debris_root.flags = 14
        debris_root.rotation.set_identity()
        debris_root.scale = 1
        flags = N.BSXFlags()
        flags.name = b'BSX'
        flags.integer_data = 2|64|256
        debris_root.add_extra_data(flags)
        for index, shape in enumerate(shapes):
            data = detached_data(shape.data, list(shape.data.get_triangles()))
            transform = shape.get_transform(wrapper)
            for v in data.vertices:
                p = v*transform
                v.x, v.y, v.z = (np.array(p.as_list())-center)*scale
            for normal in data.normals:
                p = normal*transform.get_matrix_33()
                p.normalize()
                normal.x, normal.y, normal.z = p.as_list()
            set_bound(data)
            piece = new_shape(shape, label+'DebrisMesh' if index == 0 else shape.name.decode(), data)
            piece.rotation.set_identity()
            piece.translation.x = piece.translation.y = piece.translation.z = 0
            piece.scale = 1
            copy_properties(piece, shape, model)
            piece.update_tangent_space()
            debris_root.add_child(piece)
        co = N.bhkCollisionObject()
        co.target = debris_root
        co.flags = 13
        co.body = box_body(donor.roots[0].collision_object.body, mass, (local.max(0)-local.min(0))*scale)
        co.body.havok_col_filter.flags_and_part_number = co.body.havok_col_filter_copy.flags_and_part_number = 0x40
        debris_root.collision_object = co
        out = load(TARGET)
        out.roots = [debris_root]
        filename = 'motorcycle_'+label.lower()+'_debris.nif'
        save(out, TARGET.with_name(filename))
        row = dict(label=label, prop=prop, node=wrapper_name, marker=debris_root.name.decode(),
                   offset=center.tolist(), minimum=world.min(0).tolist(), maximum=world.max(0).tolist(), health=health)
        rows.append(row)
        records = list(manifest_records(manifest))
        record = copy.deepcopy(next(r for r in records if r.get('editor_id') == 'DrvHighwaymanBonnet'))
        editor = 'DrvMotorcycle'+label+'Debris'
        form = f'{0x01000000|prop:08X}'
        bounds = [math.floor(x) for x in (local.min(0)-center)*scale]+[math.ceil(x) for x in (local.max(0)-center)*scale]
        record.update(form_id=form, editor_id=editor)
        record['subrecords'] = [{'type':'EDID','text':editor+'\0'},
            {'type':'OBND','hex':struct.pack('<6h', *bounds).hex()},
            {'type':'MODL','text':'drivables\\motorcycle\\'+filename+'\0'}, {'type':'DATA','text':'\0'}]
        existing = next((r for r in records if r['form_id'] == form), None)
        if existing:
            assert existing.get('editor_id') == editor
            existing.update(record)
        else:
            next(g for g in manifest['groups'] if g['signature'] == 'MSTT')['records'].append(record)

    if not args.trim_only:
        for label in ('Up', 'Down'):
            existing = next((n for n in body.children if n.name == ('DrvMotorcycleStand'+label).encode()), None)
            if existing:
                body.remove_child(existing)
        source = find(root, b'Moto_Trunk_')
        #body's authored datum is 24 units above the hull origin
        for label, end in [('Down', (-15, 31, 4.2+31*math.tan(math.radians(10))-24)),
                           ('Up', (-36, 17, 1))]:
            stand = node('DrvMotorcycleStand'+label)
            if label == 'Down':
                stand.flags |= 1
            stand.add_child(rod(source, 'Stand'+label+'Steel', (-15, 15, 1), end, .9))
            stand.add_child(rod(source, 'Stand'+label+'Foot', (end[0]-3, end[1], end[2]),
                                (end[0]+3, end[1], end[2]), 1.2))
            body.add_child(stand)

        dead_model = load(ROOT/'mod/meshes/drivables/hotrod/hotrod_onebody.nif')
        dead_source = find(dead_model.roots[0], b'HeadlampDeadL')
        lamps = []
        for side, suffix, kind in [(0, 'L', 'Brake'), (1, 'R', 'Reverse')]:
            glow_name = ('RearLamp'+kind+'Glow'+suffix).encode()
            glow = next((n for n in root.tree() if getattr(n, 'name', b'') == glow_name), None)
            if glow is None:
                glow = find(root, ('RearLamp'+kind+'Glow').encode())
                glow.name = glow_name
            #the authored L and R are separate assemblies, not a mirrored pair
            bounds = points(glow, root)
            lamps.append(dict(minimum=bounds.min(0).tolist(), maximum=bounds.max(0).tolist()))
            dead_name = f'RearLampDead{side}'+kind
            old = next((n for n in body.children if n.name == dead_name.encode()), None)
            if old is not None:
                body.remove_child(old)
            dead = new_shape(glow, dead_name,
                             detached_data(glow.data, list(glow.data.get_triangles())))
            dead.set_transform(glow.get_transform(body))
            dead.flags |= 1
            copy_properties(dead, dead_source, dead_model)
            vertices = np.array([v.as_list() for v in dead.data.vertices])
            low, high = vertices.min(0), vertices.max(0)
            for uv, v in zip(dead.data.uv_sets[0], vertices):
                uv.u = .05+.9*(v[1]-low[1])/max(high[1]-low[1],.001)
                uv.v = .95-.9*(v[2]-low[2])/max(high[2]-low[2],.001)
            set_bound(dead.data)
            dead.update_tangent_space()
            body.add_child(dead)
            #all intact surfaces share the damage mask, including the original emissive layer
            for original in ('70_RearLights_Diffuser_'+suffix, '70_RearLights_Diffuser_'+suffix+'_Glow_'):
                layer = next((n for n in root.tree() if getattr(n, 'name', b'') == original.encode()), None)
                if layer is not None:
                    layer.name = (f'RearLampIntact{side}'+('Glow' if original.endswith('Glow_') else 'Lens')).encode()
        write_atomic(ROOT/'docs/motorcycle-research/rear_lamp_geometry.json', (json.dumps(lamps, indent=2)+'\n').encode())
    vec = lambda values: '{'+', '.join(f'{x:.6f}f' for x in values)+'}'
    lines = ['\t\t{0x000AE9, 2, {']
    for index, row in enumerate(rows):
        lines.append('\t\t\t{0x%06X, "%s", "%s", {}, %s, %s, %s, {1,0,0,0,1,0,0,0,1}, %.1ff, 6, true, %.2ff},' %
            (row['prop'], row['node'], row['marker'], vec(row['offset']), vec(row['minimum']),
             vec(row['maximum']), row['health'], .88 if index == 0 else 1))
    lines.append('\t\t}},')
    path = ROOT/'drivables/BumperProfiles.h'
    text = path.read_text()
    text = re.sub(r'\t\t\{0x000AE9, 2, \{\n.*?\n\t\t\}[^\n]*\n', '', text, flags=re.S)
    text = text.replace('\tinline constexpr Profile kProfiles[] = {',
                        '\tinline constexpr Profile kProfiles[] = {\n'+'\n'.join(lines))
    write_atomic(path, text.encode())
    if not args.trim_only:
        lamps = json.loads((ROOT/'docs/motorcycle-research/rear_lamp_geometry.json').read_text())
        lines = ['\t\t{0x000AE9, 2, {']+['\t\t\t{'+vec(r['minimum'])+', '+vec(r['maximum'])+'},' for r in lamps]+['\t\t}, true},']
        path = ROOT/'drivables/RearLightProfiles.h'
        text = re.sub(r'\t\t\{0x000AE9, 2, \{\n.*?\n\t\t\}[^\n]*\n', '', path.read_text(), flags=re.S)
        text = text.replace('\tinline constexpr Profile kProfiles[] = {',
                            '\tinline constexpr Profile kProfiles[] = {\n'+'\n'.join(lines))
        write_atomic(path, text.encode())
    assert root.collision_object.get_hash() == collision
    save(model, TARGET)
    update_metadata(manifest)
    write_atomic(DEFAULT_MANIFEST, (json.dumps(manifest, indent='\t')+'\n').encode())
    write_atomic(ROOT/'docs/motorcycle-research/trim_geometry.json', (json.dumps(rows, indent=2)+'\n').encode())
    print('motorcycle trim/debris authored; hull collision unchanged' if args.trim_only
          else 'motorcycle stand, trim, debris records and rear lenses authored; hull collision unchanged')


if __name__ == '__main__':
    main()
