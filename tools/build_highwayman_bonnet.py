#!/usr/bin/env python3
"""Author the Highwayman bonnet without opting into the Corvega damage runtime."""

import argparse
import hashlib
import io
import json
import os
import sys
import tempfile
from pathlib import Path

if os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

from pyffi.formats.nif import NifFormat
from build_vehicle_onebody import copy_vertex_data, load, new_shape, set_bound
from build_vehicle_door_props import rigid_owner
from split_highwayman_door import make_node, triangulate
from split_truck_doors import split, distance, EPSILON
from repair_car_doors import bind

ROOT = Path(__file__).resolve().parents[1]
MODEL = ROOT / 'mod/meshes/drivables/highwayman/highwayman_onebody.nif'
WORK = ROOT / 'assets/work/highwayman-bonnet'
HINGE = (78.0, 0.0, 85.0)
OUTLINE = ((78,-42), (83,-49), (159,-49), (166,-42),
           (166,42), (159,49), (83,49), (78,42))
INTAKE = ((81,-10), (84,-13), (135,-13), (139,-9),
          (139,9), (135,13), (84,13), (81,10))
NODE = b'HighwaymanBonnet'
BAY = b'HighwaymanEngineBay'


def name(node):
    return node.name.decode() if node.name else ''


def planes(outline):
    result = []
    for (x,y), (xx,yy) in zip(outline, outline[1:]+outline[:1]):
        dx, dy = xx-x, yy-y
        result.append((-dy, dx, 0, dy*x-dx*y))
    return result + [(0,0,1,-65)]


def carve(data, triangles, cutters):
    selected, rest, cache = [], [], {}
    for triangle in triangles:
        if any(all(distance(data.vertices[v], p) < -EPSILON for v in triangle) for p in cutters):
            rest.append(triangle)
            continue
        inside = list(triangle)
        for p in cutters:
            inside, outside = split(data, inside, p, cache)
            rest.extend(triangulate(data, outside))
            if len(inside) < 3:
                break
        selected.extend(triangulate(data, inside))
    return selected, rest


def detached_data(source, triangles):
    used = sorted({v for t in triangles for v in t})
    remap = {old: new for new, old in enumerate(used)}
    return copy_vertex_data(source, used, [tuple(remap[v] for v in t) for t in triangles])


def copy_properties(shape, source, model):
    #new_shape shares property pointers; clone via NIF serialization before clearing skin flags
    holder = NifFormat.NiNode()
    holder.num_properties = source.num_properties
    holder.properties.update_size()
    for i, prop in enumerate(source.properties):
        holder.properties[i] = prop
    stream = io.BytesIO()
    roots = model.roots
    try:
        model.roots = [holder]
        model.write(stream)
    finally:
        model.roots = roots
    stream.seek(0)
    clone = NifFormat.Data()
    clone.read(stream)
    shape.num_properties = clone.roots[0].num_properties
    shape.properties.update_size()
    for i, prop in enumerate(clone.roots[0].properties):
        shape.properties[i] = prop
        if isinstance(prop, NifFormat.BSShaderPPLightingProperty):
            prop.shader_flags.sf_skinned = False


def author_panel(model):
    root = model.roots[0]
    if any(getattr(n, 'name', b'') == NODE for n in root.tree()):
        return
    nodes = {name(n): n for n in root.tree() if isinstance(n, NifFormat.NiNode)}
    source = next(n for n in root.tree() if getattr(n, 'name', b'') == b'HighwaymanBody0')
    owners = rigid_owner(source)
    owned = {key: [] for key in ('Body', 'DoorFL', 'DoorFR')}
    for triangle in source.data.get_triangles():
        keys = {name(source.skin_instance.bones[owners[v]]) for v in triangle}
        assert len(keys) == 1
        owned[keys.pop()].append(triangle)
    bonnet, owned['Body'] = carve(source.data, owned['Body'], planes(OUTLINE))
    clearance, bonnet = carve(source.data, bonnet, planes(INTAKE))
    assert bonnet and clearance
    panel_data = detached_data(source.data, bonnet)
    panel = new_shape(source, 'HighwaymanBonnetOuter', panel_data)
    copy_properties(panel, source, model)
    for vertex in panel_data.vertices:
        vertex.x -= HINGE[0]
        vertex.y -= HINGE[1]
        vertex.z -= HINGE[2]
    set_bound(panel_data)
    marker = make_node(NODE.decode(), HINGE)
    marker.add_child(panel)
    nodes['Body'].add_child(marker)
    bind(source, nodes, owned)
    print('bonnet:', len(bonnet), 'outer triangles;', len(clearance), 'intake clearance triangles removed')


def preview(model, output):
    root = model.roots[0]
    parents = {id(child): node for node in root.tree() if isinstance(node, NifFormat.NiNode)
               for child in node.children if child}
    result = []
    for shape in root.tree():
        if not isinstance(shape, NifFormat.NiTriShape):
            continue
        if not shape.name.startswith(b'Highwayman') or shape.flags & 1:
            continue
        moving = False
        parent = parents.get(id(shape))
        while parent:
            moving |= parent.name == NODE
            parent = parents.get(id(parent))
        matrix = shape.get_transform(root)
        shader = next(p for p in shape.properties if isinstance(p, NifFormat.BSShaderPPLightingProperty))
        colour = [1,1,1]
        if shape.data.has_vertex_colors and shader.shader_flags_2.sf_2_vertex_colors:
            colour = [getattr(shape.data.vertex_colors[0],c) for c in 'rgb']
        result.append(dict(name=name(shape), moving=moving,
            vertices=[(v * matrix).as_list() for v in shape.data.vertices],
            normals=[n.as_list() for n in shape.data.normals],
            triangles=list(shape.data.get_triangles()),
            uv=[v.as_list() for v in shape.data.uv_sets[0]],
            texture=shader.texture_set.textures[0].decode().replace('\\','/'),
            colour=colour))
    output.write_text(json.dumps(dict(hinge=HINGE, outline=OUTLINE, intake=INTAKE, meshes=result)))


def add_details(model, path):
    root = model.roots[0]
    nodes = {name(n): n for n in root.tree() if isinstance(n, NifFormat.NiNode)}
    body, bonnet = nodes['Body'], nodes[NODE.decode()]
    for child in list(body.children):
        if child and getattr(child, 'name', b'') == BAY:
            body.remove_child(child)
    for child in list(bonnet.children):
        if child and child.name != b'HighwaymanBonnetOuter':
            bonnet.remove_child(child)
    bay = make_node(BAY.decode(), (0,0,0))
    body.add_child(bay)
    donor = next(n for n in root.tree() if getattr(n, 'name', b'') == b'HighwaymanBody3')
    records = json.loads(path.read_text())
    for record in records:
        data = NifFormat.NiTriShapeData()
        data.num_vertices = len(record['vertices'])
        assert data.num_vertices < 65536 and len(record['triangles']) < 65536
        data.has_vertices = data.has_normals = data.has_uv = True
        data.num_uv_sets = 1
        data.vertices.update_size()
        data.normals.update_size()
        data.uv_sets.update_size()
        data.has_vertex_colors = True
        data.vertex_colors.update_size()
        for i, (point, normal, uv) in enumerate(zip(record['vertices'], record['normals'], record['uv'])):
            data.vertices[i].x, data.vertices[i].y, data.vertices[i].z = point
            data.normals[i].x, data.normals[i].y, data.normals[i].z = normal
            data.uv_sets[0][i].u, data.uv_sets[0][i].v = uv
            data.vertex_colors[i].r, data.vertex_colors[i].g, data.vertex_colors[i].b = record['colour']
            data.vertex_colors[i].a = 1
        data.has_triangles = True
        data.num_triangles = len(record['triangles'])
        data.num_triangle_points = data.num_triangles * 3
        data.triangles.update_size()
        for slot, tri in zip(data.triangles, record['triangles']):
            slot.v_1, slot.v_2, slot.v_3 = tri
        set_bound(data)
        shape = new_shape(donor, record['name'], data)
        shape.update_tangent_space()
        copy_properties(shape, donor, model)
        for prop in shape.properties:
            if isinstance(prop, NifFormat.NiMaterialProperty):
                prop.emissive_color.r = prop.emissive_color.g = prop.emissive_color.b = 0
                prop.glossiness = 18 if record['material'] == 'alloy' else 6
            if isinstance(prop, NifFormat.BSShaderPPLightingProperty):
                prop.shader_flags_2.sf_2_vertex_colors = True
                prop.texture_set.textures[0] = b'textures\\drivables\\highwayman_d.dds'
                prop.texture_set.textures[1] = b'textures\\drivables\\highwayman_n.dds'
        if record['moving']:
            shape.translation.x, shape.translation.y, shape.translation.z = [-v for v in HINGE]
            bonnet.add_child(shape)
        else:
            bay.add_child(shape)
    print('engine bay and underside:', sum(len(r['triangles']) for r in records), 'triangles')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--input', type=Path, default=MODEL)
    parser.add_argument('--output', type=Path, default=WORK/'highwayman_bonnet.nif')
    parser.add_argument('--details', type=Path)
    parser.add_argument('--preview', type=Path, default=WORK/'preview_geometry.json')
    args = parser.parse_args()
    model = load(args.input)
    assert model.roots[0].rotation.is_identity() and model.roots[0].scale == 1
    before = model.roots[0].collision_object.get_hash()
    author_panel(model)
    if args.details:
        add_details(model, args.details)
    assert model.roots[0].collision_object.get_hash() == before
    args.output.parent.mkdir(parents=True, exist_ok=True)
    stream = io.BytesIO()
    model.write(stream)
    payload = stream.getvalue()
    stream.seek(0)
    check = NifFormat.Data()
    check.read(stream)
    with tempfile.NamedTemporaryFile(dir=args.output.parent, prefix=args.output.name+'.', delete=False) as temp:
        temp.write(payload)
        pending = Path(temp.name)
    try:
        os.replace(pending,args.output)
    finally:
        pending.unlink(missing_ok=True)
    preview(check, args.preview)
    print(args.output, hashlib.sha256(args.output.read_bytes()).hexdigest())


if __name__ == '__main__':
    main()
