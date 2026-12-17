"""Author DeSoto doors, detachable panels and tyre damage assets."""
import json
import os
from pathlib import Path
import sys
if os.environ.get('PYTHONHASHSEED')!='0':
    os.execve(sys.executable,[sys.executable]+sys.argv,dict(os.environ,PYTHONHASHSEED='0'))
from build_vehicle_onebody import load,new_shape,set_bound,NifFormat as N
from build_old_rusty_bonnet import components,cut_data,save
from build_highwayman_bonnet import copy_properties
from repair_car_doors import carve,same_surface
from split_truck_doors import area_moments
from split_highwayman_door import make_node
import build_vehicle_door_props as doors
import build_fleet_punctures as tyres
import add_vehicle_headlamp_lenses as lenses
ROOT=Path(__file__).resolve().parents[1]
WORK=ROOT/'assets/work/desoto'
MESH=ROOT/'mod/meshes/drivables/desoto'
PIVOTS={'DoorFL':(77,76,60),'DoorFR':(77,-76,60),'Hood':(85,0,80),
        'BumperFront':(198,0,32),'BumperRear':(-247,0,30),'SteeringWheel':(35,33,76),
        'DoorRL':(-42.5,76,60),'DoorRR':(-42.5,-76,60),'DeSotoBoot':(-155,0,76)}
PARTS={'Hood':('desoto_bonnet.nif',0xC95,40),'BumperFront':('desoto_bumper_front.nif',0xC96,30),
       'BumperRear':('desoto_bumper_rear.nif',0xC97,25),
       'DoorRL':('desoto_door_rear_left.nif',0xC98,40),
       'DoorRR':('desoto_door_rear_right.nif',0xC99,40),
       'DeSotoBoot':('desoto_boot.nif',0xC9A,30)}

def split_glass(model,shape,nodes):
    groups={name:[] for name in ('Front','Rear','DoorFL','DoorFR','RearLeft','RearRight')}
    for triangles in components(shape.data):
        vertices=[shape.data.vertices[i] for i in {i for t in triangles for i in t}]
        low=[min(getattr(v,a) for v in vertices) for a in 'xyz']
        high=[max(getattr(v,a) for v in vertices) for a in 'xyz']
        if low[1]<0<high[1]:name='Front' if low[0]>0 else 'Rear'
        elif high[0]>0:name='DoorFL' if low[1]>0 else 'DoorFR'
        else:name='RearLeft' if low[1]>0 else 'RearRight'
        groups[name].extend(triangles)
    assert all(groups.values())
    for name,triangles in groups.items():
        data=cut_data(shape.data,triangles)
        owner={'RearLeft':'DoorRL','RearRight':'DoorRR'}.get(name,name if name.startswith('Door') else 'Body')
        parent=nodes[owner]
        if owner!='Body':
            for v in data.vertices:
                for a,offset in zip('xyz',PIVOTS[owner]):setattr(v,a,getattr(v,a)-offset)
        set_bound(data);part=new_shape(shape,'DeSotoGlass_'+name,data)
        copy_properties(part,shape,model);parent.add_child(part)
    nodes['Body'].remove_child(shape)
    return {name:len(triangles) for name,triangles in groups.items()}

def split_shape(model,shape,nodes,cutters,fixed=None):
    before=area_moments(shape.data)
    owned=carve(shape,cutters,fixed=fixed)
    total=[t for ts in owned.values() for t in ts]
    same_surface(before,area_moments(cut_data(shape.data,total)))
    report={}
    for key,triangles in owned.items():
        if key=='Body' or not triangles:continue
        data=cut_data(shape.data,triangles)
        for v in data.vertices:
            for i,a in enumerate('xyz'):setattr(v,a,getattr(v,a)-PIVOTS[key][i])
        set_bound(data)
        part=new_shape(shape,shape.name.decode()+'_'+key,data)
        copy_properties(part,shape,model);nodes[key].add_child(part)
        #thin painted source panels need an inward-facing skin when opened
        if shape.name==b'DeSotoBody':
            inner=cut_data(shape.data,[(a,c,b) for a,b,c in triangles])
            for v,n in zip(inner.vertices,inner.normals):
                for i,a in enumerate('xyz'):
                    setattr(v,a,getattr(v,a)-PIVOTS[key][i]-.35*getattr(n,a))
                    setattr(n,a,-getattr(n,a))
            set_bound(inner);lining=new_shape(shape,part.name.decode()+'_Inner',inner)
            copy_properties(lining,shape,model);nodes[key].add_child(lining)
        report[key]=len(triangles)
    shape.data=cut_data(shape.data,owned['Body'])
    return report

def make_debris(model,node,filename,form,mass):
    hinge,parts,points=doors.door_parts(model,node)
    low=[min(p[a] for p in points) for a in range(3)];high=[max(p[a] for p in points) for a in range(3)]
    center=[(a+b)*.5 for a,b in zip(low,high)]
    root=N.BSFadeNode();root.name=('DeSoto'+node+'Debris').encode();root.flags=14
    root.rotation.set_identity();root.scale=1
    flags=N.BSXFlags();flags.name=b'BSX';flags.integer_data=2|64|256;root.add_extra_data(flags)
    for part in parts:
        for v in part.data.vertices:
            for i,a in enumerate('xyz'):setattr(v,a,getattr(v,a)-center[i])
        set_bound(part.data);root.add_child(part)
    collision=N.bhkCollisionObject();collision.target=root;collision.flags=13
    donor=load(ROOT/'mod/meshes/drivables/clutter/jerry_can.nif').roots[0].collision_object.body
    collision.body=doors.box_body(donor,mass,[b-a for a,b in zip(low,high)])
    collision.body.havok_col_filter.flags_and_part_number=collision.body.havok_col_filter_copy.flags_and_part_number=0x40
    collision.body.restitution=.04;collision.body.angular_damping=.25;root.collision_object=collision
    output=load(MESH/'desoto_onebody.nif');output.roots=[root];save(output,MESH/filename)
    hitlow=[v-6 for v in low];hithigh=[v+6 for v in high]
    if node.startswith('DoorR'):
        low_y,high_y=doors.collision_lateral_bounds(model)
        if node=='DoorRL':hithigh[1]=max(hithigh[1],high_y+2)
        else:hitlow[1]=min(hitlow[1],low_y-2)
        hithigh[0]=-40
    if node=='Hood':hithigh[2]=max(hithigh[2],120)
    if node=='BumperFront':hithigh[0]=max(hithigh[0],214)
    if node=='BumperRear':hitlow[0]=min(hitlow[0],-258)
    return dict(node=node,path='drivables/desoto/'+filename,prop=form,mass=mass,pivot=list(hinge),
                minimum=low,maximum=high,hit_minimum=hitlow,hit_maximum=hithigh,center=center,
                center_offset=[center[i]-hinge[i] for i in range(3)],marker=root.name.decode(),shapes=len(parts))

def rear_damage(model,nodes):
    for side,label in ((1,0),(-1,1)):
        for kind in ('Brake','Reverse'):
            shape=next(b for b in model.roots[0].tree() if getattr(b,'name',None)==f'{kind}LightsGlow{side}'.encode())
            shape.name=f'RearLamp{kind}Glow'+('L' if side==1 else 'R')
            data=cut_data(shape.data,list(shape.data.get_triangles()))
            for v,n in zip(data.vertices,data.normals):
                v.x+=n.x*.15;v.y+=n.y*.15;v.z+=n.z*.15
            set_bound(data)
            dead=new_shape(shape,f'RearLampDead{label}{kind}',data);dead.flags|=1
            dead.set_transform(shape.get_transform(nodes['Body']))
            props=lenses.fresh_dead_props();dead.num_properties=len(props);dead.properties.update_size()
            for i,prop in enumerate(props):dead.properties[i]=prop
            nodes['Body'].add_child(dead)

def main():
    path=MESH/'desoto_onebody.nif';model=load(path);root=model.roots[0]
    nodes={n.name.decode():n for n in root.tree() if isinstance(n,N.NiNode)}
    assert not any(name in nodes for name in PIVOTS),'rebuild base onebody before authoring damage'
    for name,pivot in PIVOTS.items():
        nodes[name]=make_node(name,pivot);nodes['Body'].add_child(nodes[name])
    cutters={}
    for name,side in (('DoorFL',1),('DoorFR',-1)):
        #keep the central post fixed, slope the cut along the A-pillar
        cutters[name]=[[(1,0,0,37.5),(-1,0,0,77.5),(0,side,0,-61),(0,0,1,-26),(0,0,-1,78)],
                       [(1,0,0,37.5),(-1,0,-.75,125),(0,side,0,-61),(0,0,1,-78),(0,0,-1,109)]]
    for name,side in (('DoorRL',1),('DoorRR',-1)):
        cutters[name]=[[(1,0,.55,76),(-1,0,0,-42.5),(0,side,0,-61),(0,0,1,-26),(0,0,-1,78)],
                       [(1,0,-.85,185),(-1,0,0,-42.5),(0,side,0,-61),(0,0,1,-78),(0,0,-1,104)]]
    cutters['DeSotoBoot']=[[(1,0,0,234),(-1,0,0,-155),(0,1,0,58),(0,-1,0,58),(0,0,1,-58)]]
    cutters['Hood']=[[(1,0,0,-85),(-1,0,0,196),(0,1,0,65),(0,-1,0,65),(.12,0,1,-90)]]
    shapes={n.name.decode():n for n in root.tree() if isinstance(n,N.NiTriShape)}
    body=shapes['DeSotoBody'];fixed={}
    triangles=list(body.data.get_triangles());indices={t:i for i,t in enumerate(triangles)}
    for group in components(body.data):
        used={i for t in group for i in t};pts=[body.data.vertices[i] for i in used]
        if len(group)==240 and min(v.x for v in pts)>169 and max(v.z for v in pts)<46:owner='BumperFront'
        elif len(group)==84 and max(v.x for v in pts)<-238 and max(v.z for v in pts)<40:owner='BumperRear'
        else:continue
        fixed.update({indices[t]:owner for t in group})
    assert set(fixed.values())=={'BumperFront','BumperRear'}
    counts={'DeSotoBody':split_shape(model,body,nodes,cutters,fixed)}
    counts['DeSotoGlass']=split_glass(model,shapes['DeSotoGlass'],nodes)
    for side,suffix in ((1,'FL'),(-1,'FR')):
        node=nodes['Door'+suffix];pivot=PIVOTS['Door'+suffix]
        for prefix in ('DeSotoDoorCard','DeSotoArmrest','DeSotoDoorHandle'):
            shape=shapes[prefix+str(side)];nodes['Body'].remove_child(shape);node.add_child(shape)
            shape.translation.x-=pivot[0];shape.translation.y-=pivot[1];shape.translation.z-=pivot[2]
    for side,node in ((1,'DoorRL'),(-1,'DoorRR')):
        shape=shapes['DeSotoRearDoorCard'+str(side)]
        nodes['Body'].remove_child(shape);nodes[node].add_child(shape)
        for a,offset in zip('xyz',PIVOTS[node]):setattr(shape.translation,a,getattr(shape.translation,a)-offset)
    from desoto_boot_tub import build as build_boot_tub
    build_boot_tub(model,nodes,PIVOTS['DeSotoBoot'])
    for shape in shapes.values():
        if shape.name.decode() in ('DeSotoSteeringWheel','DeSotoSteeringHub') or shape.name.startswith(b'DeSotoSteeringSpoke'):
            nodes['Body'].remove_child(shape);nodes['SteeringWheel'].add_child(shape)
            for i,a in enumerate('xyz'):setattr(shape.translation,a,getattr(shape.translation,a)-PIVOTS['SteeringWheel'][i])
    rear_damage(model,nodes)
    from build_desoto_instruments import install, textures
    textures();install(root)
    from desoto_cabin_lining import install as install_lining
    install_lining(root)
    save(model,path)
    donor=load(ROOT/'mod/meshes/drivables/clutter/jerry_can.nif').roots[0].collision_object.body
    doors.SPECS['desoto']=dict(profile=0xC8C,props=(0xC93,0xC94),mass=45)
    door_report=[]
    for i in range(2):
        result=doors.make_prop('desoto',i,donor);doors.validate_prop(result)
        result['marker']=load(result['path']).roots[0].name.decode()
        result['path']=str(result['path'].relative_to(ROOT/'mod/meshes'));result['pivot']=list(PIVOTS[result['door']])
        result['node']=result.pop('door');result['hit_minimum']=list(result['hit_minimum']);result['hit_minimum'][0]=-40
        door_report.append(result)
    parts=[make_debris(model,node,*spec) for node,spec in PARTS.items()]
    tyres.SPECS['desoto']=('{wheel}_Geometry',.74)
    punctures=tyres.process('desoto')
    report=dict(profile=0xC8C,counts=counts,parts=door_report+parts,punctures=punctures,
        wheel=dict(node='SteeringWheel',centre=[35,33,76],radius=14,axis=[.965925826,0,-.258819045],top=[.258819045,0,.965925826],side=[0,1,0]),
        seat=[-10,33,14],pedals=[[54,41,27],[54,25,27]],
        bonnet_target=[142,0,48],bonnet_span=220,
        rear_lights=dict(parts=[dict(minimum=[-252,66,42],maximum=[-232,85,74]),dict(minimum=[-252,-85,42],maximum=[-232,-66,74])]))
    (WORK/'damage_profiles.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report,indent=2))
if __name__=='__main__':main()
