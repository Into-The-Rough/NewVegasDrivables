"""Rig the vanilla McCarran fighter using the shared fixed-wing aircraft contract."""
import hashlib
import json
from pathlib import Path
import numpy as np
from build_vertibird_onebody import load, find, make_node
from build_small_plane import components, fitted_collision
from build_stunt_biplane import Part, cut
from build_boat02 import geometry
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT/'assets/work/fighter_jet/source/dlc04fighterjet.nif'
OUT = ROOT/'mod/meshes/drivables/fighter_jet'
LIFT = 128.71153259
MASS = 5200
PIVOTS = [(220.8, 0, 105), (-31.7, 108.6, 100), (-31.7, -108.6, 100)]
WHEELS = [(220.8, 0, 22.4), (-31.7, 108.6, 24), (-31.7, -108.6, 24)]
GEAR_PARTS = {2:0,6:0,21:0,31:0,34:0,35:0,36:0,
              1:1,4:1,14:1,37:1,38:1,3:2,5:2,15:2,39:2,40:2}
COCKPIT = [(1,0,0,0),(-1,0,0,220),(0,1,0,45),(0,-1,0,45),(0,0,1,-60)]
INNER_SKIN = .5


def shape(part, name, props, pivot=(0,0,0), basis=None):
    rows=part.rows.copy();rows[:,:3]-=pivot
    if basis is not None:
        rows[:,:3]=rows[:,:3]@basis.T;rows[:,3:6]=rows[:,3:6]@basis.T
    result=geometry(name, rows[:,:3], part.tris, props)
    for dst, src in zip(result.data.normals,rows[:,3:6]):dst.x,dst.y,dst.z=map(float,src)
    for dst, src in zip(result.data.uv_sets[0],rows[:,6:8]):dst.u,dst.v=map(float,src)
    result.update_tangent_space()
    return result


def faces(part):
    p=part.pos[part.tris];n=np.cross(p[:,1]-p[:,0],p[:,2]-p[:,0])
    return p.mean(1),n/np.maximum(np.linalg.norm(n,axis=1,keepdims=True),1e-12),p


def backed(centre, normal, tris, reach=.75):
    e1=tris[:,1]-tris[:,0];e2=tris[:,2]-tris[:,0]
    facing=np.cross(e1,e2);facing/=np.maximum(np.linalg.norm(facing,axis=1,keepdims=True),1e-12)
    h=np.cross(normal[:,None],e2[None]);det=(e1[None]*h).sum(2);valid=abs(det)>1e-9
    inv=np.divide(1,det,out=np.zeros_like(det),where=valid)
    s=centre[:,None]-tris[None,:,0];u=inv*(s*h).sum(2)
    q=np.cross(s,e1[None]);v=inv*(q*normal[:,None]).sum(2);t=inv*(q*e2[None]).sum(2)
    hit=valid&(u>=0)&(v>=0)&(u+v<=1)&(abs(t)<reach)&(normal@facing.T<-.9)
    return hit.any(1)


def inner_skin(shell, authored, planes, offset):
    centre,normal,_=faces(shell)
    inside=np.all([centre@np.array(p[:3])+p[3]>=0 for p in planes],axis=0)
    #faces the vanilla mesh already pairs with a reversed copy, as on the canopy
    skin=shell.subset(inside&~backed(centre,normal,faces(authored)[2]))
    rows=skin.rows.copy()
    keys,where=np.unique(np.round(rows[:,:3],4),axis=0,return_inverse=True);where=where.reshape(-1)
    push=np.zeros((len(keys),3));np.add.at(push,where,rows[:,3:6]);push=push[where]
    length=np.linalg.norm(push,axis=1,keepdims=True)
    push=np.where(length>1e-3,push/np.maximum(length,1e-3),rows[:,3:6])
    rows[:,:3]-=push*offset;rows[:,3:6]*=-1
    return Part(rows,skin.tris[:,::-1].copy())


def main():
    src=load(SOURCE).roots[0].children[0]
    labels=components(src)
    rows=np.array([v.as_list()+n.as_list()+[uv.u,uv.v]
        for v,n,uv in zip(src.data.vertices,src.data.normals,src.data.uv_sets[0])])
    turn=np.array([[0,1,0],[-1,0,0],[0,0,1]])
    raw=Part(rows,np.array(list(src.data.get_triangles())))
    part=raw.transformed(turn,(0,0,LIFT))
    tri_labels=np.array([labels[t[0]] for t in raw.tris])
    parts={label:part.subset(tri_labels==label) for label in set(labels.values())}
    shell=parts[0]
    from build_stunt_biplane import merge
    cockpit=inner_skin(shell,merge([p for label,p in parts.items() if label]),COCKPIT,INNER_SKIN)
    rig=load(ROOT/'mod/meshes/drivables/smallplane/smallplane_onebody.nif')
    root=rig.roots[0];root.name=b'fighter_jet'
    rot=find(root,'RotControl')
    for child in list(rot.children):rot.remove_child(child)
    body=make_node('Body',(0,0,0));rot.add_child(body)
    for node in root.tree():
        if isinstance(node,N.NiAVObject):node.controller=None
    props=list(src.properties)
    joints={}
    for i,pivot in enumerate(PIVOTS):
        gear=make_node(f'PlaneGear{i}',pivot);body.add_child(gear)
        steer=make_node(f'PlaneSteer{i}',np.array(WHEELS[i])-pivot);gear.add_child(steer)
        wheel=make_node(f'PlaneWheel{i}',(0,0,0));steer.add_child(wheel)
        joints[f'gear{i}']=(gear,pivot);joints[f'wheel{i}']=(wheel,WHEELS[i])
    groups={}
    for label,p in parts.items():
        #the scenery panel, sight and seat are replaced by the pilot station
        if label in (11,18,22):continue
        if label in GEAR_PARTS:
            i=GEAR_PARTS[label]
            if i:p=p.transformed(np.eye(3),(0,0,-15.4))
            key=f'wheel{i}' if label in (1,2,3) else f'gear{i}'
        elif label in (8,9):
            key='PlaneAileron'+('L' if label==9 else 'R')
        elif label in (25,26):
            key='PlaneElevator'
        else:
            key='glass' if label==7 else 'body'
        groups.setdefault(key,[]).append(p)
    groups={k:merge(v) for k,v in groups.items()};groups['cockpit']=cockpit
    #the visible trailing surfaces are already separate islands in the vanilla shape
    for key,pivot in [('PlaneAileronL',(-65,240,101)),('PlaneAileronR',(-65,-240,101)),
                      ('PlaneElevator',(-383,0,149))]:
        joint=make_node(key,pivot);body.add_child(joint);joints[key]=(joint,pivot)
    #cut the fin at its trailing hinge, preserving its normals and UVs
    cut_groups=cut(groups['body'],[('PlaneRudder',[(0,0,1,-180),(-1,0,0,-408)])])
    groups['body']=cut_groups['rest']
    if 'PlaneRudder' in cut_groups:
        groups['PlaneRudder']=cut_groups['PlaneRudder'];pivot=(-408,0,200)
        joint=make_node('PlaneRudder',pivot);body.add_child(joint);joints['PlaneRudder']=(joint,pivot)
    for side,sign in [('L',1),('R',-1)]:
        key='PlaneAileron'+side
        divided=cut(groups[key],[('flap',[(0,-sign,0,210)])])
        groups[key]=divided['rest'];groups['PlaneFlap'+side]=divided['flap']
        pivot=(-65,sign*140,101);joint=make_node('PlaneFlap'+side,pivot)
        body.add_child(joint);joints['PlaneFlap'+side]=(joint,pivot)
    for name,p in groups.items():
        joint,pivot=joints.get(name,(body,(0,0,0)))
        mesh=shape(p,'PlaneMesh_'+name,props,pivot)
        if name=='glass':
            from build_interceptor_glass import set_glass_material
            set_glass_material(mesh,rig)
        joint.add_child(mesh)
    #no rotating propeller artwork; this socket is the single engine's presentation anchor
    body.add_child(make_node('PlaneProp0',(-350,0,130)))
    for name,position in [('PlaneSeat',(50,0,66)),('PlaneCamera',(88,0,184.2)),
                          ('PlaneExit',(50,510,0)),('ProjectileNode',(365,0,104))]:
        body.add_child(make_node(name,position))
    heavy=load(ROOT/'mod/meshes/drivables/b29/b29_onebody.nif')
    from build_fighter_cockpit import install as install_cockpit
    cockpit_report=install_cockpit(body,props,heavy.roots[0])
    #convex pieces follow fuselage, each wing, tip tank and fin without filling the wing gaps
    collision=N.bhkListShape();collision.material.material=5;fit=[]
    regions=[('fin',[(0,0,1,-190)]),('wingL',[(0,1,0,-65)]),('wingR',[(0,-1,0,-65)])]
    chunks=cut(shell,regions)
    for label,p in list(chunks.items())+[(str(i),parts[i]) for i in (12,13)]:
        child,report=fitted_collision(p.used());collision.add_shape(child);fit.append(dict(part=label,**report))
    rigid=root.collision_object.body;rigid.shape=collision;rigid.mass=MASS
    rigid.center.x,rigid.center.y,rigid.center.z,rigid.center.w=5/7,0,120/7,0
    rigid.motion_system=3;rigid.quality_type=5;rigid.max_linear_velocity=1800
    rigid.max_angular_velocity=5;rigid.linear_damping=0;rigid.angular_damping=.03
    rigid.havok_col_filter.layer=rigid.havok_col_filter_copy.layer=35
    for row in range(1,4):
        for col in range(1,5):setattr(rigid.inertia,f'm_{row}{col}',0)
    for i,value in enumerate((18000,35000,45000),1):setattr(rigid.inertia,f'm_{i}{i}',value*100)
    from build_small_plane_effects import install,remove
    install(rig)
    for node in list(root.tree()):
        name=getattr(node,'name',b'')
        if name==b'PlaneSmokeL':node.name=b'PlaneSmoke0'
    smoke=find(root,'PlaneSmokeSourceL')
    smoke.translation.x,smoke.translation.y,smoke.translation.z=-355,0,125
    for side,sign in [('L',1),('R',-1)]:
        trail=find(root,'PlaneTrail'+side)
        trail.translation.x,trail.translation.y,trail.translation.z=-90,sign*445,110
        wash=find(root,'PlaneWashSource'+side)
        wash.translation.x,wash.translation.y,wash.translation.z=-330,sign*40,110
    OUT.mkdir(parents=True,exist_ok=True)
    with (OUT/'fighter_jet_onebody.nif').open('wb') as f:rig.write(f)
    remove(root);root.name=b'fighter_jet_wreck'
    for node in root.tree():
        if isinstance(node,N.NiTriBasedGeom):
            node.data.has_vertex_colors=True;node.data.vertex_colors.update_size()
            for col in node.data.vertex_colors:col.r=col.g=col.b=.3;col.a=1
    with (OUT/'fighter_jet_wreck.nif').open('wb') as f:rig.write(f)
    report={'source':str(SOURCE.relative_to(ROOT)),'source_sha256':hashlib.sha256(SOURCE.read_bytes()).hexdigest(),
        'source_triangles':len(raw.tris),'bounds':[-446,-459,0,366,460,301], 'mass':MASS,
        'wheel_centres':WHEELS,'gear_pivots':PIVOTS,'centre_of_mass':[5,0,120],
        'pilot':[50,0,66],'camera':[88,0,184.2],'muzzle':[365,0,104],
        'collision':fit,'parts':{k:len(v.tris) for k,v in groups.items()},'cockpit':cockpit_report,
        'replaced_interior_triangles':{str(k):len(parts[k].tris) for k in (11,18,22)}}
    (OUT/'build_report.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report))

if __name__=='__main__':main()
