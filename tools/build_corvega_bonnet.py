#!/usr/bin/env python3
"""Promote the existing hood skin to a pickable panel and fit the approved bay."""

import io
import json
import math
from collections import Counter
from pathlib import Path

from pyffi.formats.nif import NifFormat as N
from build_vehicle_onebody import load, copy_vertex_data, new_shape, set_bound
from build_vehicle_door_props import rigid_owner, box_body
from build_highwayman_bonnet import copy_properties
from repair_car_doors import bind, name
from make_esp import write_atomic
from shared_engine_bays import apply as optimise_bay, refresh_crush

ROOT = Path(__file__).resolve().parents[1]
MODEL = ROOT/'mod/meshes/drivables/corvega/corvega_onebody.nif'
PROP = MODEL.with_name('corvega_hoodprop.nif')
HEADER = ROOT/'drivables/CorvegaBonnetProfile.h'
WORK = ROOT/'assets/work/corvega-bonnet'
PANEL = b'CorvegaBonnetPanel'
BAY = b'CorvegaEngineBay'


def panel_surface(panel, hinge):
    points = [tuple(getattr(v,a)+hinge[i] for i,a in enumerate('xyz')) for v in panel.data.vertices]
    triangles = list(panel.data.get_triangles())[:panel.data.num_triangles//2]
    return points, triangles


def ceiling(points, triangles, x, y):
    heights = []
    for tri in triangles:
        a,b,c = [points[i] for i in tri]
        det = (b[1]-c[1])*(a[0]-c[0])+(c[0]-b[0])*(a[1]-c[1])
        if abs(det)<1e-8: continue
        u = ((b[1]-c[1])*(x-c[0])+(c[0]-b[0])*(y-c[1]))/det
        v = ((c[1]-a[1])*(x-c[0])+(a[0]-c[0])*(y-c[1]))/det
        if min(u,v,1-u-v)>=-1e-5: heights.append(u*a[2]+v*b[2]+(1-u-v)*c[2])
    return max(heights) if heights else None


def add_inner_shell(model, bay, panel, hinge):
    root = model.roots[0]
    body = next(s for s in root.tree() if getattr(s,'name',b'')==b'CorvegaBodyBody')
    owners = rigid_owner(body)
    triangles = [t for t in body.data.get_triangles()
                 if name(body.skin_instance.bones[owners[t[0]]])=='Body'
                 and min(body.data.vertices[v].x for v in t)>100]
    used = sorted({v for t in triangles for v in t})
    remap = {old:new for new,old in enumerate(used)}
    data = copy_vertex_data(body.data,used,[(remap[a],remap[c],remap[b]) for a,b,c in triangles])
    for vertex,normal in zip(data.vertices,data.normals):
        for axis in 'xyz':
            setattr(vertex,axis,getattr(vertex,axis)-getattr(normal,axis)*.7)
            setattr(normal,axis,-getattr(normal,axis))
    set_bound(data)
    liner = new_shape(body,'CorvegaInnerFrontShell',data)
    copy_properties(liner,body,model)
    liner.update_tangent_space()
    bay.add_child(liner)

    points, triangles = panel_surface(panel,hinge)
    key = lambda p: tuple(round(v,4) for v in p)
    edges = Counter(tuple(sorted((key(points[a]),key(points[b]))))
                    for t in triangles for a,b in zip(t,t[1:]+t[:1]))
    boundary = [edge for edge,count in edges.items() if count==1]
    def silhouette(edge):
        a,b=edge
        dx,dy=b[0]-a[0],b[1]-a[1]
        length=math.hypot(dx,dy)
        if length<.001:return False
        x,y=(a[0]+b[0])*.5,(a[1]+b[1])*.5
        nx,ny=-dy/length*.05,dx/length*.05
        #uv seams and raised trim have open edges too, but aren't the bay perimeter
        return (ceiling(points,triangles,x+nx,y+ny) is None) != (ceiling(points,triangles,x-nx,y-ny) is None)
    boundary = [edge for edge in boundary if silhouette(edge)]
    vertices, normals, faces, uv = [], [], [], []
    def face(corners):
        a,b,c=corners[:3]
        u=[b[i]-a[i] for i in range(3)];v=[c[i]-a[i] for i in range(3)]
        normal=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]]
        length=math.sqrt(sum(v*v for v in normal))
        if length<1e-6:return
        normal=[v/length for v in normal]
        #the tub has an inside and an outside, with explicit winding and normals
        for side in (1,-1):
            start=len(vertices)
            vertices.extend(corners);normals.extend([tuple(v*side for v in normal)]*len(corners))
            uv.extend([(0.72+(p[0]-120)*.00015,.78+(p[2]-18)*.00015) for p in corners])
            for i in range(1,len(corners)-1):
                faces.append((start,start+i,start+i+1) if side==1 else (start,start+i+1,start+i))
    #the bonnet overhangs the recessed grille; its footprint cannot extend to the floor
    front_lip=max(p[0] for p in points)
    def upper(p):
        return (122+(p[0]-122)*.97,p[1],p[2]-1.5)
    def lower(p,z):
        front=186-max(0,abs(p[1])-50)*1.6
        return (122+(p[0]-122)*(front-122)/(front_lip-122),p[1],z)
    for a,b in boundary:
        face([upper(a),upper(b),lower(b,54),lower(a,54)])
        face([lower(a,54),lower(b,54),lower(b,18),lower(a,18)])
    for t in triangles:
        face([lower(points[v],18) for v in t])
    tubdata = N.NiTriShapeData()
    tubdata.num_vertices=len(vertices);tubdata.has_vertices=tubdata.has_normals=tubdata.has_uv=True
    tubdata.num_uv_sets=1
    tubdata.vertices.update_size();tubdata.normals.update_size();tubdata.uv_sets.update_size()
    for i,(p,n,t) in enumerate(zip(vertices,normals,uv)):
        tubdata.vertices[i].x,tubdata.vertices[i].y,tubdata.vertices[i].z=p
        tubdata.normals[i].x,tubdata.normals[i].y,tubdata.normals[i].z=n
        tubdata.uv_sets[0][i].u,tubdata.uv_sets[0][i].v=t
    tubdata.set_triangles(faces)
    set_bound(tubdata)
    tub = new_shape(body,'CorvegaBayEnclosure',tubdata)
    copy_properties(tub,body,model)
    tub.update_tangent_space()
    bay.add_child(tub)
    print('inner shell',len(triangles),'bonnet surface triangles;',len(boundary),'enclosure edges')


def save(model, path):
    stream = io.BytesIO()
    model.write(stream)
    write_atomic(path, stream.getvalue())


def promote_panel(model):
    root = model.roots[0]
    nodes = {name(n): n for n in root.tree() if isinstance(n, N.NiNode)}
    hood = nodes['Hood']
    hinge = hood.translation.as_tuple()
    panel = next((s for s in hood.children if s and s.name == PANEL), None)
    body = next(s for s in root.tree() if getattr(s, 'name', b'') == b'CorvegaBodyBody')
    owners = rigid_owner(body)
    owned = {name(b): [] for b in body.skin_instance.bones}
    for tri in body.data.get_triangles():
        keys = {name(body.skin_instance.bones[owners[v]]) for v in tri}
        assert len(keys) == 1
        owned[keys.pop()].append(tri)
    selected = owned['Hood']
    if selected:
        assert len(selected) == 656
        if panel: hood.remove_child(panel)
        used = sorted({v for t in selected for v in t})
        remap = {old: new for new, old in enumerate(used)}
        data = copy_vertex_data(body.data, used, [tuple(remap[v] for v in t) for t in selected])
        panel = new_shape(body, PANEL.decode(), data)
        copy_properties(panel, body, model)
        for v in data.vertices:
            for a, axis in enumerate('xyz'): setattr(v, axis, getattr(v, axis)-hinge[a])
        set_bound(data)
        hood.add_child(panel)
        owned['Hood'] = []
        bind(body, nodes, owned)
    assert panel is not None and panel.data.num_triangles == 656
    return panel


def build():
    model = load(MODEL)
    root = model.roots[0]
    collision = root.collision_object.get_hash()
    nodes = {name(n): n for n in root.tree() if isinstance(n, N.NiNode)}
    hinge = nodes['Hood'].translation.as_tuple()
    panel = promote_panel(model)
    points = [tuple(getattr(v, axis)+hinge[a] for a, axis in enumerate('xyz')) for v in panel.data.vertices]
    low = [min(p[a] for p in points) for a in range(3)]
    high = [max(p[a] for p in points) for a in range(3)]
    center = [(a+b)*.5 for a,b in zip(low, high)]
    offset = [center[a]-hinge[a] for a in range(3)]
    for child in list(nodes['Body'].children):
        if child and child.name == BAY: nodes['Body'].remove_child(child)
    donor = load(ROOT/'mod/meshes/drivables/highwayman/highwayman_onebody.nif')
    bay = next(n for n in donor.roots[0].tree() if getattr(n, 'name', b'') == b'HighwaymanEngineBay')
    bay.name = BAY
    #fit beneath the curved bonnet, not a flat ceiling taken from its low front lip
    source_low, source_high = (72.5,-53.5,32), (169,53.5,89.4)
    #the donor front wall/radiator must sit behind the recessed grille, not the bonnet lip
    target_low, target_high = (low[0]-1,-53.5,18), (186,53.5,82)
    scales = [(target_high[a]-target_low[a])/(source_high[a]-source_low[a]) for a in range(3)]
    surface, surface_triangles = panel_surface(panel,hinge)
    for shape in bay.children:
        shape.name = shape.name.replace(b'Highwayman', b'Corvega')
        for v in shape.data.vertices:
            for a, axis in enumerate('xyz'):
                setattr(v, axis, target_low[a]+(getattr(v, axis)-source_low[a])*scales[a])
            cap = ceiling(surface,surface_triangles,v.x,v.y)
            v.z = min(v.z,cap-3 if cap is not None else low[2]-3)
        for normal in shape.data.normals:
            values = [getattr(normal, axis)/scales[a] for a,axis in enumerate('xyz')]
            length = math.sqrt(sum(v*v for v in values))
            for a,axis in enumerate('xyz'): setattr(normal, axis, values[a]/length)
        set_bound(shape.data)
        shape.update_tangent_space()
    add_inner_shell(model,bay,panel,hinge)
    nodes['Body'].add_child(bay)
    assert root.collision_object.get_hash() == collision
    optimise_bay(model, "corvega", authored=True)
    save(model, MODEL)
    refresh_crush("corvega")

    prop_root = N.BSFadeNode()
    prop_root.name = b'CorvegaHoodProp'
    prop_root.flags = 14
    prop_root.rotation.set_identity()
    prop_root.scale = 1
    flags = N.BSXFlags(); flags.name = b'BSX'; flags.integer_data = 2|64|256
    prop_root.add_extra_data(flags)
    data = copy_vertex_data(panel.data, list(range(panel.data.num_vertices)), list(panel.data.get_triangles()))
    for v in data.vertices:
        for a,axis in enumerate('xyz'): setattr(v,axis,getattr(v,axis)-offset[a])
    set_bound(data)
    detached = new_shape(panel, 'CorvegaBonnetDebrisPanel', data)
    copy_properties(detached, panel, model)
    prop_root.add_child(detached)
    donor_body = load(ROOT/'mod/meshes/drivables/clutter/jerry_can.nif').roots[0].collision_object.body
    co = N.bhkCollisionObject(); co.target = prop_root; co.flags = 13
    co.body = box_body(donor_body,45,[high[a]-low[a] for a in range(3)])
    co.body.restitution = .04; co.body.angular_damping = .2
    co.body.havok_col_filter.flags_and_part_number = 0x40
    co.body.havok_col_filter_copy.flags_and_part_number = 0x40
    prop_root.collision_object = co
    model.roots = [prop_root]
    save(model, PROP)
    vec = lambda values: '{'+', '.join(f'{v:.6f}f' for v in values)+'}'
    header = '\n'.join(('#pragma once','','namespace Drivables::CorvegaBonnet','{',
        '\tconstexpr unsigned int kProfileLow = 0x000AFB;',
        '\tconstexpr unsigned int kPropLow = 0x000B24;',
        '\tconstexpr char kNode[] = "Hood";',
        f'\tconstexpr float kCenterOffset[3] = {vec(offset)};',
        f'\tconstexpr float kContactMinimumX = {low[0]-4:.6f}f;', '}', ''))
    write_atomic(HEADER,header.encode())
    model = load(MODEL); root = model.roots[0]
    moving = set(id(s) for s in next(n for n in root.tree() if getattr(n,'name',b'')==b'Hood').children)
    meshes=[]
    for shape in root.tree():
        if not isinstance(shape,N.NiTriShape) or shape.flags&1 or 'Wheel' in name(shape): continue
        shader = next((p for p in shape.properties if isinstance(p,N.BSShaderPPLightingProperty)),None)
        if not shader: continue
        matrix = shape.get_transform(root)
        colour=[1,1,1]
        if shape.data.has_vertex_colors and shader.shader_flags_2.sf_2_vertex_colors:
            colour=[getattr(shape.data.vertex_colors[0],a) for a in 'rgb']
        meshes.append(dict(name=name(shape),moving=id(shape) in moving,
            vertices=[(v*matrix).as_list() for v in shape.data.vertices],
            normals=[v.as_list() for v in shape.data.normals],triangles=list(shape.data.get_triangles()),
            uv=[v.as_list() for v in shape.data.uv_sets[0]],colour=colour,
            texture=shader.texture_set.textures[0].decode().replace('\\','/')))
    WORK.mkdir(parents=True,exist_ok=True)
    write_atomic(WORK/'preview_geometry.json',json.dumps(dict(hinge=hinge,meshes=meshes)).encode())
    print('Corvega bonnet:',dict(hinge=hinge,center=center,offset=offset,minimum=low,maximum=high,mass=45))


if __name__=='__main__': build()
