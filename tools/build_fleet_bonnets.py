#!/usr/bin/env python3
"""Author the remaining covered engine bays without rebuilding the calibrated cars."""

import argparse
import io
import json
import math
import mmap
from collections import Counter
from pathlib import Path
from pyffi.formats.nif import NifFormat as N
from build_vehicle_onebody import load, new_shape, set_bound
from build_old_rusty_bonnet import save, cut_data
from build_vehicle_door_props import rigid_owner, box_body, door_parts
from build_highwayman_bonnet import copy_properties
from build_corvega_bonnet import ceiling
from repair_car_doors import name, carve, bind, same_surface
from split_truck_doors import area_moments
from split_highwayman_door import make_node
from extract_patrol_car import bsa_entries, extract
from make_esp import write_atomic
from shared_engine_bays import apply as optimise_bay, refresh_crush

ROOT=Path(__file__).resolve().parents[1]
SPECS={
    'truck_flatbed':dict(stem='Truck',profile=0x000AFE,prop=0x000B9C,mass=65,hinge=(178,0,210),target=(225,0,165),span=340,
        source='Body_CabBed',planes=((1,0,0,-178),(-1,0,0,265),(0,0,1,-132),(0,0,-1,211),(0,1,0,106.5),(0,-1,0,106.5)),floor=131,
        engine_low=(184,-58,106),engine_high=(254,58,184),gutter=(179,133)),
    #the army truck is the flatbed cab, so the same cut, bay and gutter, under its own panel names
    'truck_army':dict(stem='TruckArmy',bay='Truck',profile=0x000CF7,prop=0x000CFE,mass=65,hinge=(178,0,210),target=(225,0,165),span=340,
        source='Body_CabBed',planes=((1,0,0,-178),(-1,0,0,265),(0,0,1,-132),(0,0,-1,211),(0,1,0,106.5),(0,-1,0,106.5)),floor=131,
        engine_low=(184,-58,106),engine_high=(254,58,184),gutter=(179,133)),
    #the fire engine's cab is the flatbed cab inflated 1.6 units along its normals, the cut lines still hold
    'truck_fire':dict(stem='TruckFire',bay='Truck',profile=0x000CFC,prop=0x000CFF,mass=65,hinge=(178,0,210),target=(225,0,165),span=340,
        source='Body_CabBed',planes=((1,0,0,-178),(-1,0,0,265),(0,0,1,-132),(0,0,-1,211),(0,1,0,106.5),(0,-1,0,106.5)),floor=131,
        engine_low=(184,-58,106),engine_high=(254,58,184),gutter=(179,133)),
    'death_car':dict(stem='DeathCar',profile=0x000B17,prop=0x000B9D,mass=40,hinge=(51.5,0,125.5),target=(115,0,100),span=250,
        source='DeathCarBody',planes=((1,0,0,-51.5),(-1,0,0,187.5),(0,0,1,-109),(0,1,0,62),(0,-1,0,62)),floor=50,
        engine_low=(57,-28,56),engine_high=(178,28,113)),
}
ALPHA_BLEND = 1
ENCLOSURE_TILE_UNITS = 128.0


def opaque_death_car_cowl(model):
    shape = next(n for n in model.roots[0].tree()
        if getattr(n, 'name', b'') == b'DeathCarChrome_Body')
    alpha = next(p for p in shape.properties if isinstance(p, N.NiAlphaProperty))
    alpha.flags &= ~ALPHA_BLEND


def model_path(vehicle):
    return ROOT/f'mod/meshes/drivables/{vehicle}/{vehicle}_onebody.nif'


def work(vehicle):
    return ROOT/f'assets/work/{vehicle.replace("_","-")}-bonnet'


def author_panel(model,vehicle):
    root=model.roots[0];spec=SPECS[vehicle]
    nodes={name(n):n for n in root.tree() if isinstance(n,N.NiNode)}
    if 'Hood' in nodes:return nodes['Hood']
    source=next(n for n in root.tree() if getattr(n,'name',b'').decode()==spec['source'])
    assert source.skin_instance and source.get_transform().is_identity()
    assert source.skin_instance.data.skin_transform.get_transform().is_identity()
    owners=rigid_owner(source);before=area_moments(source.data)
    fixed={i:name(source.skin_instance.bones[owners[t[0]]]) for i,t in enumerate(source.data.get_triangles())
        if name(source.skin_instance.bones[owners[t[0]]])!='Body'}
    owned=carve(source,{'Hood':[spec['planes']]},fixed=fixed)
    same_surface(before,area_moments(cut_data(source.data,[t for group in owned.values() for t in group])))
    selected=owned.pop('Hood');assert selected
    hood=make_node('Hood',spec['hinge']);nodes['Body'].add_child(hood)
    for inner in (False,True):
        data=cut_data(source.data,[(a,c,b) for a,b,c in selected] if inner else selected)
        for v,n in zip(data.vertices,data.normals):
            for i,a in enumerate('xyz'):
                setattr(v,a,getattr(v,a)-spec['hinge'][i]-(.5*getattr(n,a) if inner else 0))
                if inner:setattr(n,a,-getattr(n,a))
        if inner:
            data.has_vertex_colors=True;data.vertex_colors.update_size()
            for c in data.vertex_colors:c.r=c.g=c.b=.3;c.a=1
        set_bound(data)
        panel=new_shape(source,spec['stem']+('BonnetInner' if inner else 'BonnetPanel'),data)
        copy_properties(panel,source,model)
        if inner:
            for p in panel.properties:
                if isinstance(p,N.BSShaderPPLightingProperty):p.shader_flags_2.sf_2_vertex_colors=True
        panel.update_tangent_space();hood.add_child(panel)
    bind(source,nodes,owned)
    print(vehicle,'bonnet triangles',len(selected),'hinge',spec['hinge'])
    return hood


def panel_surface(hood,root):
    panel=hood.children[0];transform=panel.get_transform(root)
    return [(v*transform).as_tuple() for v in panel.data.vertices],list(panel.data.get_triangles())


def finish_enclosure(shape):
    data=shape.data
    points=[v.as_tuple() for v in data.vertices]
    low=[min(p[a] for p in points) for a in range(3)]
    uv=data.uv_sets[0]
    #tile worn metal at a fixed scale instead of stretching a flat atlas swatch over the bay
    for p,n,t in zip(points,data.normals,uv):
        dominant=max(range(3),key=lambda a:abs(n.as_tuple()[a]))
        a,b=[axis for axis in range(3) if axis!=dominant]
        t.u=(p[a]-low[a])/ENCLOSURE_TILE_UNITS
        t.v=(p[b]-low[b])/ENCLOSURE_TILE_UNITS
    shader=next(p for p in shape.properties if isinstance(p,N.BSShaderPPLightingProperty))
    shader.texture_set.textures[0]=b'textures\\dlc04\\architecture\\boardwalk\\ferriswheelmetal01.dds'
    shader.texture_set.textures[1]=b'textures\\dlc04\\architecture\\boardwalk\\ferriswheelmetal01_n.dds'
    shader.shader_flags.sf_specular=True
    shape.update_tangent_space()
    set_bay_specular(shape,.04,10)


def set_bay_specular(shape,strength,gloss):
    material=next(p for p in shape.properties if isinstance(p,N.NiMaterialProperty))
    material.name=shape.name+b'_Material'
    material.specular_color.r=material.specular_color.g=material.specular_color.b=strength
    material.glossiness=gloss


def finish_bay(bay):
    #the copied atlas material had white specular on rubber, painted metal and alloy alike
    settings={'bay':(.06,10),'rubber':(.015,8),'alloy':(.18,24),
              'block':(.08,12),'brass':(.14,20),'red':(.06,12)}
    for shape in bay.children:
        if shape.name.endswith(b'BayEnclosure'):
            finish_enclosure(shape)
        else:
            kind=shape.name.decode().rsplit('_',1)[-1]
            set_bay_specular(shape,*settings[kind])


def make_faces(model,source,label,faces):
    vertices=[];normals=[];uv=[];triangles=[]
    for corners in faces:
        a,b,c=corners[:3];u=[b[i]-a[i] for i in range(3)];v=[c[i]-a[i] for i in range(3)]
        normal=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]]
        length=math.sqrt(sum(n*n for n in normal))
        if length<1e-6:continue
        normal=[n/length for n in normal]
        for side in (1,-1):
            start=len(vertices);vertices.extend(corners);normals.extend([tuple(n*side for n in normal)]*len(corners))
            uv.extend([(.72+p[0]*.00012,.78+p[2]*.00012) for p in corners])
            triangles.extend((start,start+i,start+i+1) if side==1 else (start,start+i+1,start+i) for i in range(1,len(corners)-1))
    data=N.NiTriShapeData();data.num_vertices=len(vertices);data.has_vertices=data.has_normals=data.has_uv=True
    data.num_uv_sets=1;data.vertices.update_size();data.normals.update_size();data.uv_sets.update_size()
    data.has_vertex_colors=True;data.vertex_colors.update_size()
    for i,(p,n,t) in enumerate(zip(vertices,normals,uv)):
        data.vertices[i].x,data.vertices[i].y,data.vertices[i].z=p
        data.normals[i].x,data.normals[i].y,data.normals[i].z=n
        data.uv_sets[0][i].u,data.uv_sets[0][i].v=t
        c=data.vertex_colors[i];c.r=c.g=c.b=.45;c.a=1
    data.set_triangles(triangles);set_bound(data)
    part=new_shape(source,label,data);copy_properties(part,source,model)
    for p in part.properties:
        if isinstance(p,N.BSShaderPPLightingProperty):p.shader_flags_2.sf_2_vertex_colors=True
    finish_enclosure(part);return part


def add_bay(model,vehicle,hood):
    spec=SPECS[vehicle];root=model.roots[0];bay_stem=spec.get('bay',spec['stem'])
    body=next(n for n in root.tree() if getattr(n,'name',b'')==b'Body')
    label=bay_stem+'EngineBay'
    existing=next((n for n in body.children if getattr(n,'name',b'')==label.encode()),None)
    if existing:
        finish_bay(existing)
        return
    donor=load(ROOT/'mod/meshes/drivables/highwayman/highwayman_onebody.nif')
    bay=next(n for n in donor.roots[0].tree() if getattr(n,'name',b'')==b'HighwaymanEngineBay')
    bay.name=label.encode();points,triangles=panel_surface(hood,root)
    src_low,src_high=(72.5,-53.5,32),(169,53.5,89.4)
    low,high=spec['engine_low'],spec['engine_high']
    scale=[(high[a]-low[a])/(src_high[a]-src_low[a]) for a in range(3)]
    for shape in bay.children:
        shape.name=shape.name.replace(b'Highwayman',bay_stem.encode())
        assert shape.get_transform().is_identity()
        for v in shape.data.vertices:
            for i,a in enumerate('xyz'):setattr(v,a,low[i]+(getattr(v,a)-src_low[i])*scale[i])
            cap=ceiling(points,triangles,v.x,v.y);assert cap is not None,(vehicle,v.as_tuple())
            v.z=min(v.z,cap-3)
        for n in shape.data.normals:
            value=[getattr(n,a)/scale[i] for i,a in enumerate('xyz')];length=math.sqrt(sum(v*v for v in value))
            n.x,n.y,n.z=[v/length for v in value]
        set_bound(shape.data);shape.update_tangent_space()
    body.add_child(bay)
    #only projected silhouette edges bound the opening; uv seams and trim stay out
    key=lambda p:tuple(round(v,3) for v in p)
    edges=Counter(tuple(sorted((key(points[a]),key(points[b])))) for t in triangles for a,b in zip(t,t[1:]+t[:1]))
    center=[sum(p[i] for p in points)/len(points) for i in range(2)]
    def inset(p,z=None):
        top=p[2]-1
        gutter=spec.get('gutter')
        if gutter and p[0]>gutter[0]:top=min(top,gutter[1])
        return (center[0]+(p[0]-center[0])*.988,center[1]+(p[1]-center[1])*.988,top if z is None else z)
    walls=[]
    for (a,b),count in edges.items():
        if count!=1:continue
        dx,dy=b[0]-a[0],b[1]-a[1];length=math.hypot(dx,dy)
        if length<.001:continue
        x,y=(a[0]+b[0])*.5,(a[1]+b[1])*.5;nx,ny=-dy/length*.05,dx/length*.05
        if (ceiling(points,triangles,x+nx,y+ny) is None)==(ceiling(points,triangles,x-nx,y-ny) is None):continue
        walls.append([inset(a),inset(b),inset(b,spec['floor']),inset(a,spec['floor'])])
    for t in triangles:walls.append([inset(points[v],spec['floor']) for v in t])
    enclosure=make_faces(model,bay.children[0],bay_stem+'BayEnclosure',walls)
    bay.add_child(enclosure)
    finish_bay(bay)


def clip_borrowed_bay(model,vehicle):
    #a bay reviewed under another cab is clipped again to this bonnet's own ceiling
    from shared_engine_bays import PACKS
    if vehicle not in PACKS:return
    spec=SPECS[vehicle];root=model.roots[0]
    hood=next(n for n in root.tree() if getattr(n,'name',b'')==b'Hood')
    points,triangles=panel_surface(hood,root)
    bay=next(n for n in root.tree() if getattr(n,'name',b'')==(spec.get('bay',spec['stem'])+'EngineBay').encode())
    clipped=0
    for shape in bay.children:
        if shape.name.endswith(b'BayEnclosure'):continue
        for v in shape.data.vertices:
            cap=ceiling(points,triangles,v.x,v.y);assert cap is not None,(vehicle,v.as_tuple())
            if v.z>cap-3:v.z=cap-3;clipped+=1
        set_bound(shape.data)
    print(vehicle,'borrowed bay clipped',clipped,'vertices to its own bonnet')
def debris(model,vehicle,install):
    spec=SPECS[vehicle];hinge,parts,points=door_parts(model,'Hood')
    assert len(parts)==2
    low=[min(p[a] for p in points) for a in range(3)]
    high=[max(p[a] for p in points) for a in range(3)]
    center=[(a+b)*.5 for a,b in zip(low,high)]
    root=N.BSFadeNode();root.name=(spec['stem']+'BonnetDebris').encode();root.flags=14
    root.rotation.set_identity();root.scale=1
    flags=N.BSXFlags();flags.name=b'BSX';flags.integer_data=2|64|256;root.add_extra_data(flags)
    for part in parts:
        for v in part.data.vertices:
            v.x-=center[0];v.y-=center[1];v.z-=center[2]
        set_bound(part.data);part.update_tangent_space();root.add_child(part)
    donor=load(ROOT/'mod/meshes/drivables/clutter/jerry_can.nif')
    co=N.bhkCollisionObject();co.target=root;co.flags=13
    co.body=box_body(donor.roots[0].collision_object.body,spec['mass'],[b-a for a,b in zip(low,high)])
    co.body.restitution=.04;co.body.angular_damping=.2
    co.body.havok_col_filter.flags_and_part_number=0x40
    co.body.havok_col_filter_copy.flags_and_part_number=0x40
    root.collision_object=co;model.roots=[root]
    prop=model_path(vehicle).with_name(vehicle+'_bonnetprop.nif')
    save(model,prop if install else work(vehicle)/prop.name)
    offset=[center[a]-hinge[a] for a in range(3)]
    vec=lambda values:'{'+', '.join(f'{v:.6f}f' for v in values)+'}'
    header='\n'.join(('#pragma once','',f'namespace Drivables::{spec["stem"]}Bonnet','{',
        f'\tconstexpr unsigned int kProfileLow = 0x{spec["profile"]:06X};',
        f'\tconstexpr unsigned int kPropLow = 0x{spec["prop"]:06X};',
        '\tconstexpr char kNode[] = "Hood";',
        f'\tconstexpr float kCenterOffset[3] = {vec(offset)};',
        f'\tconstexpr float kContactMinimumX = {low[0]-4:.6f}f;', '}', ''))
    path=ROOT/f'drivables/{spec["stem"]}BonnetProfile.h'
    write_atomic(path if install else work(vehicle)/path.name,header.encode())
    print(vehicle,'bounds',low,high,'center',center,'mass',spec['mass'])


def preview(model,vehicle,directory=None):
    root=model.roots[0];hood=next((n for n in root.tree() if getattr(n,'name',b'')==b'Hood'),None)
    moving={id(s) for s in hood.children} if hood else set();meshes=[];missing=set();directory=directory or work(vehicle)
    for s in root.tree():
        if not isinstance(s,N.NiTriShape) or s.flags&1 or s.name.startswith(b'HeadlightCone'):continue
        shader=next((p for p in s.properties if isinstance(p,N.BSShaderPPLightingProperty)),None)
        if not shader:continue
        matrix=s.get_transform(root);colour=[1,1,1]
        if s.data.has_vertex_colors and shader.shader_flags_2.sf_2_vertex_colors:
            colour=[getattr(s.data.vertex_colors[0],a) for a in 'rgb']
        texture=shader.texture_set.textures[0].decode().replace('\\','/').lower()
        if not (ROOT/'mod'/texture).is_file() and not (directory/'preview_textures'/texture).is_file():missing.add(texture)
        meshes.append(dict(name=name(s),moving=id(s) in moving,
            vertices=[(v*matrix).as_list() for v in s.data.vertices],normals=[v.as_list() for v in s.data.normals],
            triangles=list(s.data.get_triangles()),uv=[v.as_list() for v in s.data.uv_sets[0]],colour=colour,texture=texture))
    for archive in ('Fallout - Textures.bsa','Fallout - Textures2.bsa'):
        if not missing:break
        path=Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data')/archive
        with path.open('rb') as file,mmap.mmap(file.fileno(),0,access=mmap.ACCESS_READ) as data:
            entries,flags=bsa_entries(data);available={folder+'\\'+name for folder,name,*_ in entries}
            for texture in list(missing):
                key=texture.replace('/','\\')
                if key in available:
                    write_atomic(directory/'preview_textures'/texture,extract(data,entries,flags,key));missing.remove(texture)
    assert not missing,missing
    spec=SPECS.get(vehicle,dict(hinge=(32,0,80),target=(75,0,60),span=210))
    write_atomic(directory/'preview_geometry.json',json.dumps(dict(hinge=spec['hinge'],target=spec['target'],span=spec['span'],meshes=meshes)).encode())


def main():
    parser=argparse.ArgumentParser();parser.add_argument('vehicles',nargs='+',choices=(*SPECS,'hotrod'))
    parser.add_argument('--author',action='store_true');parser.add_argument('--install',action='store_true')
    args=parser.parse_args()
    for vehicle in args.vehicles:
        model=load(model_path(vehicle))
        if (args.author or args.install) and vehicle in SPECS:
            collision=model.roots[0].collision_object.get_hash();author_panel(model,vehicle)
            stream=io.BytesIO();model.write(stream);stream.seek(0);model=N.Data();model.read(stream)
            hood=next(n for n in model.roots[0].tree() if getattr(n,'name',b'')==b'Hood')
            add_bay(model,vehicle,hood)
            if vehicle == 'death_car':opaque_death_car_cowl(model)
            assert model.roots[0].collision_object.get_hash()==collision
            path=model_path(vehicle) if args.install else work(vehicle)/(vehicle+'_bonnet.nif')
            optimise_bay(model, vehicle, authored=True)
            clip_borrowed_bay(model,vehicle)
            save(model,path)
            if args.install:refresh_crush(vehicle)
            model=load(path)
        preview(model,vehicle)
        if (args.author or args.install) and vehicle in SPECS:debris(model,vehicle,args.install)


if __name__=='__main__':main()
