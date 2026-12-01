"""Build the development Marine LVTP-8A as a direct FNV onebody tracked transport."""
import hashlib
import json
import math
import os
import sys
from pathlib import Path
if os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable,[sys.executable]+sys.argv,dict(os.environ,PYTHONHASHSEED='0'))
import numpy as np
from pyffi.formats.nif import NifFormat as N
from build_alien_craft import Mesh, make_shape, clone_block, load, set_rows, local_matrix
from build_phys_proxy import convex_shape
from add_tire_fx_nodes import make_node, index_scene, ensure_emitter, ensure_engine_smoke
import build_marine_apc_ramp as ramp
ROOT=Path(__file__).resolve().parents[1]
SOURCE=ROOT/'assets/source/marine-apc'
WORK=ROOT/'assets/work/marine-apc'
OUT=ROOT/'mod/meshes/drivables/marine-apc'
SCALE=.85
MASS=26000.
ROT=np.array([[0,1,0],[-1,0,0],[0,0,1]],dtype=float)
LINKS=64


def shape_geometry(root):
    result=[]
    def walk(node,parent):
        world=parent@local_matrix(node)
        #dust skins are an overlay outside the shape and bound contracts
        if isinstance(node,N.NiTriShape) and not node.name.startswith(b'DrvDirt'):
            vertices=np.array([v.as_tuple() for v in node.data.vertices])@world[:3,:3].T+world[:3,3]
            result.append(dict(name=node.name.decode(),vertices=vertices.tolist(),
                uvs=[[uv.u,uv.v] for uv in node.data.uv_sets[0]],triangles=list(node.data.get_triangles())))
        for child in getattr(node,'children',[]):
            if child is not None:walk(child,world)
    walk(root,np.eye(4))
    return result


def scene_metrics(root):
    shapes=shape_geometry(root)
    positions=np.vstack([x['vertices'] for x in shapes])
    return sum(len(s['triangles']) for s in shapes),len(positions),positions.min(axis=0),positions.max(axis=0)


def transformed(points):
    result=np.asarray(points)@ROT.T
    result[:,0]-=25
    return result*SCALE


def components(points,triangles):
    #weld uv/normal seams for classification; render vertices remain untouched.
    parents=list(range(len(points)));seen={}
    def find(i):
        while parents[i]!=i:
            parents[i]=parents[parents[i]];i=parents[i]
        return i
    def join(a,b):parents[find(b)]=find(a)
    for i,p in enumerate(points):
        key=tuple(np.round(p,3))
        if key in seen:join(i,seen[key])
        else:seen[key]=i
    for a,b,c in triangles:join(a,b);join(a,c)
    groups={}
    for i in range(len(points)):groups.setdefault(find(i),[]).append(i)
    return list(groups.values())


def materials(donor,wreck=False):
    result=[]
    for prop in donor.get_properties():
        prop=clone_block(prop)
        if isinstance(prop,N.BSShaderPPLightingProperty):
            prop.shader_flags.sf_skinned=0
            prop.shader_flags.sf_environment_mapping=0
            prop.shader_flags.sf_specular=1
            prop.texture_set=clone_block(prop.texture_set)
            for i in range(prop.texture_set.num_textures):prop.texture_set.textures[i]=b''
            prop.texture_set.textures[0]=('textures\\drivables\\marine_apc_'+('hulk_d' if wreck else 'd')+'.dds').encode()
            prop.texture_set.textures[1]=b'textures\\drivables\\marine_apc_n.dds'
        if isinstance(prop,N.NiMaterialProperty):
            prop.name=b'marine_apc_hulk' if wreck else b'marine_apc'
            prop.glossiness=18.
            prop.specular_color.r=prop.specular_color.g=prop.specular_color.b=.12
        result.append(prop)
    return result


def subset(source,indices,properties):
    take=np.zeros(len(source['vertices']),dtype=bool);take[indices]=True
    triangles=np.asarray(source['triangles'],dtype=int)
    selected=take[triangles].sum(axis=1)
    assert not np.any((selected>0)&(selected<3)), 'component split crosses a source triangle'
    mesh=Mesh('',transformed(source['vertices']),np.asarray(source['normals'])@ROT.T,
        None,np.asarray(source['uvs']),triangles,properties)
    mesh.keep_triangles(selected==3)
    return mesh


def append_mesh(root,label,mesh,pivot=None):
    if pivot is None:pivot=np.zeros(3)
    shape=make_shape(label,mesh)
    #rigid wheel geometry retains model-space data, matching Tracks::GeometryRadius.
    shape.translation.x,shape.translation.y,shape.translation.z=-np.asarray(pivot)
    root.add_child(shape)
    return shape


def link_mesh(length,width,thickness,properties):
    pos=[];normals=[];uv=[];tri=[]
    half=np.array([length,width,thickness])/2
    faces=[(0,1),(0,-1),(1,1),(1,-1),(2,1),(2,-1)]
    for axis,sign in faces:
        other=[i for i in range(3) if i!=axis]
        points=[]
        for a,b in ((-1,-1),(1,-1),(1,1),(-1,1)):
            p=np.zeros(3);p[axis]=sign*half[axis];p[other[0]]=a*half[other[0]];p[other[1]]=b*half[other[1]];points.append(p)
        normal=np.zeros(3);normal[axis]=sign
        if np.dot(np.cross(points[1]-points[0],points[2]-points[0]),normal)<0:points.reverse()
        start=len(pos);pos.extend(points);normals.extend([normal]*4)
        uv.extend(((.2,.243),(.215,.243),(.215,.278),(.2,.278)))
        tri.extend(((start,start+1,start+2),(start,start+2,start+3)))
    return Mesh('',np.array(pos),np.array(normals),None,np.array(uv),np.array(tri),properties)


def route():
    points=np.array([((x-25)*SCALE,0,z*SCALE) for x,z in ramp.BELT]);steps=np.roll(points,-1,axis=0)-points
    distances=np.linalg.norm(steps,axis=1);ends=np.r_[0,np.cumsum(distances)];total=ends[-1]
    def sample(s):
        s=s%total;i=min(np.searchsorted(ends,s,side='right')-1,len(steps)-1)
        return points[i]+steps[i]*(s-ends[i])/distances[i]
    frames=[];pitch=total/LINKS
    for i in range(LINKS):
        center=sample((i+.5)*pitch);tangent=sample((i+1)*pitch)-sample(i*pitch);tangent/=np.linalg.norm(tangent)
        axle=np.array([0.,1.,0.]);normal=np.cross(tangent,axle)
        frames.append((center,np.column_stack((tangent,axle,normal))))
    return frames,pitch


def collision(root,donor,points,wreck):
    obj=N.bhkCollisionObject();obj.target=root;obj.flags=13 if wreck else 1
    body=clone_block(donor);obj.body=body;root.collision_object=obj
    shape,verts,_=convex_shape(np.array(points),5);body.shape=shape
    body.mass=MASS;body.translation.x=body.translation.y=body.translation.z=0
    body.rotation.x=body.rotation.y=body.rotation.z=0;body.rotation.w=1
    centroid=(verts.min(axis=0)+verts.max(axis=0))*.5
    body.center.x,body.center.y,body.center.z=map(float,centroid)
    x,y,z=map(float,verts.max(axis=0)-verts.min(axis=0))
    for row in range(3):
        for col in range(4):setattr(body.inertia,f'm_{row+1}{col+1}',0.)
    body.inertia.m_11=MASS*(y*y+z*z)/12;body.inertia.m_22=MASS*(x*x+z*z)/12;body.inertia.m_33=MASS*(x*x+y*y)/12
    body.motion_system=3;body.quality_type=5;body.deactivator_type=2;body.solver_deactivation=2
    body.linear_damping=.04 if wreck else 0;body.angular_damping=.10 if wreck else .05
    body.friction=.8;body.restitution=.04
    for filt in (body.havok_col_filter,body.havok_col_filter_copy):
        filt.layer=4 if wreck else 35;filt.flags_and_part_number=0;filt.group=0
    flags=N.BSXFlags();flags.name=b'BSX';flags.integer_data=322 if wreck else 146;root.add_extra_data(flags)


def build(wreck=False):
    sources=json.loads((SOURCE/'geometry.json').read_text());source=sources[0]
    ramp_spec=None if wreck else ramp.measure(sources)
    points=np.array(source['vertices']);triangles=np.array(source['triangles'])
    groups=components(points,triangles)
    wheels={'L':[],'R':[]};belts=[];exclude=set()
    for group in groups:
        p=points[group];low=p.min(axis=0);high=p.max(axis=0);span=high-low;center=(low+high)/2
        if high[2]<90 and span[0]>30 and abs(center[0])>100:
            if span[1]>400:belts.append(group);exclude.update(group)
            elif span[1]>40:
                wheels['L' if center[0]<0 else 'R'].append((group,center));exclude.update(group)
    assert all(len(v)==7 for v in wheels.values()),{side:len(v) for side,v in wheels.items()}
    assert len(belts)==2
    data=load(ROOT/'mod/meshes/drivables/pershing/pershing_onebody.nif')
    donor=data.roots[0];donor_body=donor.collision_object.body
    donor_shape=next(x for x in donor.tree() if isinstance(x,N.NiTriShape))
    properties=materials(donor_shape,wreck)
    root=N.BSFadeNode();root.name=b'DrivablesDynamicWreck' if wreck else b'MarineAPC';root.flags=14;root.scale=1;root.rotation.set_identity();data.roots=[root]
    parent=root
    if not wreck:
        for name in ('Bip01','Base','RotControl'):
            node=make_node(name,(0,0,0));parent.add_child(node);parent=node
    body=make_node('Body',(0,0,0));parent.add_child(body)
    if ramp_spec:exclude.update(ramp_spec['indices'])
    keep=[i for i in range(len(points)) if i not in exclude]
    append_mesh(body,'MarineAPCHull',subset(source,keep,properties))
    if ramp_spec:
        root.add_child(make_node('MarineAPCRampRigv1',(0,0,0)))
        pivot=np.array(ramp_spec['pivot']);ramp_node=make_node('RearRamp',pivot);body.add_child(ramp_node)
        append_mesh(ramp_node,'MarineAPCRearRamp',subset(source,ramp_spec['indices'],properties),pivot)
    wheel_info={};contacts={}
    for side in ('L','R'):
        ordered=sorted(wheels[side],key=lambda p:-p[1][1])
        for index,(group,center) in enumerate(ordered,1):
            name=f'TrkWhl{side}{index:02d}';pivot=transformed([center])[0]
            node=make_node(name,pivot);parent.add_child(node)
            mesh=subset(source,group,properties);append_mesh(node,name+'Shape',mesh,pivot)
            radius=float(np.ptp(mesh.positions[:,2])/2)
            wheel_info[name]=dict(centre=pivot.tolist(),radius=radius)
        road=ordered[1:-1]
        for end,(group,center) in zip(('F','R'),(road[0],road[-1])):
            name=f'Wheel{end}{side}';pivot=transformed([center])[0];contacts[name]=pivot.tolist()
            if not wreck:
                holder=parent
                if end=='F':holder=make_node('SteerF'+side,pivot);parent.add_child(holder)
                node=make_node(name,(0,0,0) if end=='F' else pivot);holder.add_child(node)
    frames,pitch=route()
    for side in ('L','R'):
        y=(125.15625*SCALE)*(1 if side=='L' else -1)
        positions=[];normals=[];uvs=[];triangles=[];bones=[]
        for index,(center,rot) in enumerate(frames):
            center=center.copy();center[1]=y
            if not wreck:
                node=make_node(f'Trk{side}{index:02d}',center);set_rows(node,rot.T);parent.add_child(node);bones.append(node)
            mesh=link_mesh(pitch*1.015,37.6875*SCALE,ramp.BELT_THICKNESS,properties)
            first=len(positions)
            positions.extend(mesh.positions@rot.T+center)
            normals.extend(mesh.normals@rot.T);uvs.extend(mesh.uvs)
            triangles.extend(mesh.tris+first)
        mesh=Mesh('',np.array(positions),np.array(normals),None,np.array(uvs),np.array(triangles),properties)
        shape=append_mesh(root,'Track'+side,mesh)
        if not wreck:
            skin=N.NiSkinInstance();skin.data=N.NiSkinData();skin.skeleton_root=root;shape.skin_instance=skin
            for index,bone in enumerate(bones):
                shape.add_bone(bone,{v:1. for v in range(index*24,(index+1)*24)})
            shape.update_bind_position();shape.update_skin_center_radius()
            lost=shape.update_skin_partition(maxbonesperpartition=18,maxbonespervertex=4,stripify=False)
            assert lost==0
            for prop in shape.get_properties():
                if isinstance(prop,N.BSShaderPPLightingProperty):prop.shader_flags.sf_skinned=1
    if not wreck:
        nodes,parents=index_scene(data)
        for side in ('FL','FR','RL','RR'):
            ensure_emitter('marine-apc',nodes,parents,side,'TireSmoke',24,False)
            ensure_emitter('marine-apc',nodes,parents,side,'TireDust',4,False)
        ensure_engine_smoke(nodes,parents,-180,False)
    #the gun and hatch knobs do not enlarge the drive hull; retain the sloped nose.
    hull=[]
    for y in (-130.,130.):
        hull.extend([(x,y,z) for x,z in ((-248,28),(-248,180),(170,203),(232,155),(215,55),(105,12),(-170,12))])
    collision(root,donor_body,hull,wreck)
    if not wreck:root.collision_object.body.shape=ramp.compound([*ramp.hollow_parts(),('rear_ramp',ramp.lift(ramp_spec['closed_points']))])
    metrics=scene_metrics(root);low=np.array(metrics[2]);high=np.array(metrics[3])
    bound_low=low.copy();bound_high=high.copy()
    if ramp_spec:
        pivot=np.array(ramp_spec['pivot']);opened=(np.array(ramp_spec['closed_points'])-pivot)@ramp.OPEN_ROTATION.T+pivot
        bound_low=np.minimum(bound_low,opened.min(axis=0));bound_high=np.maximum(bound_high,opened.max(axis=0))
    bound=N.BSBound();bound.name=b'BBX';bound.center.x,bound.center.y,bound.center.z=(bound_low+bound_high)/2;bound.dimensions.x,bound.dimensions.y,bound.dimensions.z=(bound_high-bound_low)/2;root.add_extra_data(bound)
    path=OUT/('marine_apc_hulk.nif' if wreck else 'marine_apc_onebody.nif')
    with path.open('wb') as stream:data.write(stream)
    checked=load(path);blocks=list(checked.get_global_iterator());r=checked.roots[0]
    assert len([b for b in blocks if isinstance(b,N.bhkRigidBody)])==1
    assert len([b for b in blocks if isinstance(b,N.NiTriShape)])==(17 if wreck else 18)
    assert sum(bool(getattr(b,'skin_instance',None)) for b in blocks)==(0 if wreck else 2)
    assert r.collision_object.body.mass==MASS
    assert r.collision_object.body.havok_col_filter.layer==(4 if wreck else 35)
    for side in ('L','R'):
        assert len([b for b in blocks if isinstance(b,N.NiNode) and b.name.startswith(('Trk'+side).encode())])==(0 if wreck else 64)
        assert len([b for b in blocks if isinstance(b,N.NiNode) and b.name.startswith(('TrkWhl'+side).encode())])==7
    for b in blocks:
        if isinstance(b,N.BSShaderTextureSet):
            for texture in b.textures:
                if texture:assert (ROOT/'mod'/texture.decode().replace('\\','/')).is_file(),texture
    assert abs(scene_metrics(r)[0]-metrics[0])==0
    if not wreck:
        preview=shape_geometry(r)
        (WORK/'preview_geometry.json').write_text(json.dumps(preview,separators=(',',':')))
        variants=ramp.write_hull_variants(OUT,ramp_spec)
        (WORK/'ramp_report.json').write_text(json.dumps(ramp.report(ramp_spec,variants),indent=2)+'\n')
    report=dict(source_triangles=len(source['triangles']),render_triangles=metrics[0],render_shapes=17 if wreck else 18,source_scale=SCALE,mass=MASS,
        game_bounds=dict(minimum=low.tolist(),maximum=high.tolist()),render_bound=dict(minimum=bound_low.tolist(),maximum=bound_high.tolist()),dimensions=(high-low).tolist(),support_hull=hull,
        wheels=wheel_info,contacts=contacts,links_per_side=64,link_pitch=pitch,
        first_person_view=[155,55,245],driver_seat=[140,55,90],exit=[20,180,0],
        model=str(path.relative_to(ROOT/'mod')),sha256=hashlib.sha256(path.read_bytes()).hexdigest(),static_validation='passed')
    (WORK/('hulk_report.json' if wreck else 'build_report.json')).write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps({k:v for k,v in report.items() if k not in ('support_hull','wheels')},indent=2))


if __name__=='__main__':
    OUT.mkdir(parents=True,exist_ok=True);WORK.mkdir(parents=True,exist_ok=True)
    build();build(True)
