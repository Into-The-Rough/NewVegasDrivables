import json
import os
import sys
from pathlib import Path

if os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable,[sys.executable,*sys.argv],dict(os.environ,PYTHONHASHSEED='0'))

from pyffi.formats.nif import NifFormat as N
import numpy as np
from build_vehicle_onebody import load, new_shape, set_bound, lamp_properties
from build_highwayman_bonnet import detached_data, copy_properties
from author_vehicle_doors import welded_components, component_bounds, make_node
from repair_car_doors import carve, same_surface
from split_truck_doors import area_moments
from build_vehicle_door_props import door_parts, box_body
import add_vehicle_headlights as headlights
import add_vehicle_headlamp_lenses as lenses
import build_fleet_punctures as punctures
import build_fleet_rear_lights as rear_lights
import build_interceptor_glass as glass

ROOT = Path(__file__).resolve().parents[1]
MESH = ROOT/'mod/meshes/drivables/interceptor'
WORK = ROOT/'assets/work/interceptor'
PARTS = {
    'DoorFL':dict(pivot=(48,75,60),mass=45,prop=0xC8E,file='door_left'),
    'DoorFR':dict(pivot=(48,-75,60),mass=45,prop=0xC8F,file='door_right'),
    'Hood':dict(pivot=(70,0,84),mass=28,prop=0xC90,file='bonnet'),
    'BumperFront':dict(pivot=(199,0,45),mass=20,prop=0xC91,file='bumper_front'),
    'BumperRear':dict(pivot=(-202,0,57),mass=22,prop=0xC92,file='bumper_rear'),
    'SteeringWheel':dict(pivot=(23.96590662,-35.70295334,78.31878853)),
}
AXIS = (.8599175599,0,-.5104329439)


def save(model,path):
    with path.open('wb') as stream:
        model.write(stream)


def attach_part(model,source,triangles,node,label,inner=False):
    if not triangles:
        return
    mesh = detached_data(source.data, [(a,c,b) for a,b,c in triangles] if inner else triangles)
    offset = node.translation.as_tuple()
    for v,n in zip(mesh.vertices,mesh.normals):
        for axis,key in enumerate('xyz'):
            setattr(v,key,getattr(v,key)-offset[axis]-(.12*getattr(n,key) if inner else 0))
            if inner:
                setattr(n,key,-getattr(n,key))
    set_bound(mesh)
    shape = new_shape(source,label,mesh)
    copy_properties(shape,source,model)
    shape.translation.x = shape.translation.y = shape.translation.z = 0
    shape.rotation.set_identity()
    shape.update_tangent_space()
    node.add_child(shape)


def author_parts(model):
    root = model.roots[0]
    body = next(n for n in root.tree() if getattr(n,'name',b'')==b'Body')
    assert not any(getattr(n,'name',b'')==b'DoorFL' for n in root.tree()),'parts already built'
    nodes = {name:make_node(name,spec['pivot']) for name,spec in PARTS.items()}
    for node in nodes.values():
        body.add_child(node)
    rows = []
    for source in list(body.children):
        if not isinstance(source,N.NiTriShape) or source.name not in (b'InterceptorExterior',b'InterceptorInterior'):
            continue
        original = area_moments(source.data)
        cutters = {name:[[(1,0,0,53),(-1,0,0,48),(0,side,0,-64),(0,0,1,-32),(0,0,-1,114)]]
                   for name,side in (('DoorFL',1),('DoorFR',-1))}
        fixed = {}
        for indices in welded_components(source):
            low,high = component_bounds(source,indices)
            if source.name==b'InterceptorInterior' and len(indices)==576:
                assert 14 < low[0] < 15 and high[0]<34
                fixed.update({index:'SteeringWheel' for index in indices})
            if source.name==b'InterceptorExterior':
                if len(indices)==268 and low[0]>148 and high[2]<47:
                    fixed.update({index:'BumperFront' for index in indices})
                elif low[0]>95 and high[0]<160 and low[1]>-40 and high[1]<40 and high[2]>90:
                    fixed.update({index:'Body' for index in indices})
                elif low[0]>35 and high[0]<68 and low[2]>83 and high[2]<105:
                    if low[1]>64:
                        fixed.update({index:'DoorFL' for index in indices})
                    elif high[1]<-64:
                        fixed.update({index:'DoorFR' for index in indices})
        if source.name==b'InterceptorExterior':
            cutters['Hood'] = [[(1,0,0,-70),(-1,0,0,191),(0,1,0,58),(0,-1,0,58),(0,0,1,-74),(0,0,-1,90)]]
            cutters['BumperRear'] = [[(-1,0,0,-197),(0,0,-1,63)]]
        owned = carve(source,cutters,fixed=fixed)
        combined = detached_data(source.data,[t for triangles in owned.values() for t in triangles])
        same_surface(original,area_moments(combined))
        for name,triangles in owned.items():
            if name=='Body':
                continue
            attach_part(model,source,triangles,nodes[name],source.name.decode()+'_'+name)
            if triangles and source.name==b'InterceptorExterior' and name in ('Hood','DoorFL','DoorFR','BumperFront','BumperRear'):
                attach_part(model,source,triangles,nodes[name],source.name.decode()+'_'+name+'Inner',True)
        source.data = detached_data(source.data,owned['Body'])
        source.update_tangent_space()
        rows.append(dict(shape=source.name.decode(),triangles={key:len(value) for key,value in owned.items()}))
    for name,node in nodes.items():
        assert node.num_children,(name,'empty part')
    return rows


def make_lights(model):
    root = model.roots[0]
    body = next(n for n in root.tree() if getattr(n,'name',b'')==b'Body')
    for child in list(body.children):
        if getattr(child,'name',b'') in (b'HeadlightL',b'HeadlightR',b'BrakeLights'):
            body.remove_child(child)
    faces = [tri for shape in body.tree() if isinstance(shape,N.NiTriShape) for tri in headlights.tri_list(shape,root)]
    #the source right lamp is smashed open, use the intact opposite bezel's depth
    x = headlights.face_x(faces,53.5,56.7)
    assert x is not None and 190 < x < 205
    for side,y in (('L',53.5),('R',-53.5)):
        anchor = make_node('Headlight'+side,(x-2,y,56.7))
        body.add_child(anchor)
        donor = headlights.fresh_donor()
        cone = new_shape(donor,'HeadlightCone'+side,donor.data)
        cone.flags |= 1
        cone.scale = .75
        cone.translation.x = cone.translation.y = cone.translation.z = 0
        cone.rotation.set_identity()
        anchor.add_child(cone)
        for label,mesh,props,forward in (
            ('HeadlampDead',lenses.build_disc(6.5),lenses.fresh_dead_props(),2.5),
            ('HeadlampGlow',lenses.build_glow_disc(8),lamp_properties((1.0,.93,.72)),3.0)):
            for v in mesh.vertices:
                v.y *= 1.85
            set_bound(mesh)
            shape = N.NiTriShape()
            shape.name = (label+side).encode()
            shape.flags = 15
            shape.rotation.set_identity()
            shape.scale = 1
            shape.translation.x = forward
            shape.data = mesh
            shape.num_properties = len(props)
            shape.properties.update_size()
            for index,prop in enumerate(props):
                shape.properties[index] = prop
            anchor.add_child(shape)
    source = next(s for s in body.children if getattr(s,'name',b'')==b'InterceptorLights')
    for reverse in (False,True):
        triangles = []
        for t in source.data.get_triangles():
            points = [source.data.vertices[i] for i in t]
            if all(v.x < -198 and 66 < v.z < 80 for v in points) and sum(source.data.normals[i].x for i in t)<-1.5:
                upper = sum(v.z for v in points)/3 > 74.5
                if upper==reverse:
                    triangles.append(t)
        mesh = detached_data(source.data,triangles)
        mesh.has_vertex_colors=True
        mesh.vertex_colors.update_size()
        for c in mesh.vertex_colors:
            c.r=c.g=c.b=c.a=1
        for v,n in zip(mesh.vertices,mesh.normals):
            v.x+=n.x*.25;v.y+=n.y*.25;v.z+=n.z*.25
        set_bound(mesh)
        part = new_shape(source,'RearLampReverseGlow' if reverse else 'RearLampBrakeGlow',mesh)
        props = lamp_properties((1,.95,.8) if reverse else (1,.055,.025))
        part.num_properties=len(props);part.properties.update_size()
        for i,p in enumerate(props):part.properties[i]=p
        marker=make_node('ReverseLights' if reverse else 'BrakeLights',(0,0,0))
        marker.flags|=1
        marker.add_child(part)
        body.add_child(marker)
    rear_lights.SPECS['interceptor']=0xC8A
    return rear_lights.author(model,'interceptor')


def make_props(model):
    donor = load(ROOT/'mod/meshes/drivables/hotrod/hotrod_door_left.nif').roots[0].collision_object.body
    rows = []
    for node,spec in PARTS.items():
        if 'mass' not in spec:
            continue
        hinge,parts,points=door_parts(model,node)
        points=[v.as_tuple() for p in parts if not p.name.startswith(b'InterceptorGlass') for v in p.data.vertices]
        low=np.min(points,axis=0);high=np.max(points,axis=0);centre=(low+high)*.5
        for part in parts:
            for v in part.data.vertices:
                v.x-=centre[0];v.y-=centre[1];v.z-=centre[2]
            set_bound(part.data)
            copy_properties(part,part,model)
        prop=N.BSFadeNode();prop.name=('interceptor_'+spec['file']).encode()
        prop.flags=14;prop.rotation.set_identity();prop.scale=1
        for part in parts:prop.add_child(part)
        collision=N.bhkCollisionObject();collision.target=prop;collision.flags=1
        collision.body=box_body(donor,spec['mass'],high-low)
        prop.collision_object=collision
        flags=N.BSXFlags();flags.name=b'BSX';flags.integer_data=202
        prop.add_extra_data(flags)
        target=MESH/('interceptor_'+spec['file']+'.nif')
        original=model.roots
        model.roots=[prop]
        save(model,target)
        model.roots=original
        hitlo=low-6;hithi=high+6
        if node=='DoorFL':hithi[1]=max(hithi[1],89.721)
        if node=='DoorFR':hitlo[1]=min(hitlo[1],-89.721)
        rows.append(dict(node=node,marker='interceptor_'+spec['file'],prop=spec['prop'],path=str(target.relative_to(ROOT/'mod/meshes')),
            minimum=low.tolist(),maximum=high.tolist(),hit_minimum=hitlo.tolist(),hit_maximum=hithi.tolist(),
            center_offset=(centre-np.array(hinge)).tolist(),pivot=list(hinge),mass=spec['mass'],shapes=len(parts)))
    return rows


def main():
    os.chdir(ROOT)
    target=MESH/'interceptor_onebody.nif'
    model=load(target)
    collision=model.roots[0].collision_object.get_hash()
    parts=author_parts(model)
    lights=make_lights(model)
    glass_report=glass.author(model)
    glass.REPORT.write_text(json.dumps(glass_report,indent=2)+'\n')
    import build_interceptor_windows as windows
    windows.REPORT.write_text(json.dumps(windows.author(model),indent=2)+'\n')
    import build_interceptor_engine_bay as bay
    bay.REPORT.write_text(json.dumps(bay.author(model),indent=2)+'\n')
    props=make_props(model)
    assert model.roots[0].collision_object.get_hash()==collision
    save(model,target)
    punctures.SPECS['interceptor']=('{wheel}Tyres',.65)
    tyre_report=punctures.process('interceptor')
    report=dict(profile=0xC8A,parts=props,splits=parts,rear_lights=lights,tyres=tyre_report,
        steering=dict(node='SteeringWheel',centre=PARTS['SteeringWheel']['pivot'],axis=AXIS,radius=16.5942),
        driver=dict(pelvis=(-10,-35.703,55),pivot=(-10,-35.703,18.2),door='DoorFR'))
    (WORK/'parts_report.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report,indent=2))


if __name__=='__main__':
    main()
