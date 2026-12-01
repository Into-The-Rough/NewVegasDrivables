"""Convert the development FO4 tank with the established Pershing rig/export path."""
import json
import math
import shutil
import sys
from pathlib import Path
import bpy
from mathutils import Matrix, Vector
sys.path.insert(0,str(Path(__file__).parent))
import build_pershing as rig
from build_old_rusty_car import (configure_material, configure_preview, world_bounds,
    add_hulk_collision, export_nif, add_bound, align_actor_skeleton, flatten_body_nif, select_only)

ROOT=Path(__file__).resolve().parents[1]
SOURCE=ROOT/'assets/source/fo4-tank'
WORK=ROOT/'assets/work/fo4-tank'
MESH=ROOT/'mod/meshes/drivables/fo4-tank'
SCALE=0.8
XSHIFT=30.8125
GROUND=0.92724609375
LINK_COUNT=56

def point(v):
    return Vector(((v[0]+XSHIFT)*SCALE,v[1]*SCALE,(v[2]-GROUND)*SCALE))

def make_shape(name,verts,faces,uvs,material):
    mesh=bpy.data.meshes.new(name+'Mesh');mesh.from_pydata(verts,[],faces);mesh.update()
    obj=bpy.data.objects.new(name,mesh);bpy.context.scene.collection.objects.link(obj)
    uv=mesh.uv_layers.new(name='UVMap')
    for loop in mesh.loops:
        u,v=uvs[loop.vertex_index];uv.data[loop.index].uv=(u,1-v)
    for face in mesh.polygons:face.use_smooth=True
    rig.finish_shape(obj,name,material)
    return obj

def subset(block,indices,name,material):
    indices=set(indices)
    faces=[tri for tri in block['triangles'] if all(i in indices for i in tri)]
    used=sorted({i for f in faces for i in f});lookup={v:i for i,v in enumerate(used)}
    return make_shape(name,[point(block['world_vertices'][i]) for i in used],
        [[lookup[i] for i in f] for f in faces],[block['uvs'][i] for i in used],material)

def contour(vertices):
    #the convex outer edge is sufficient for this donor's straight top and bottom runs
    values=sorted(set((round(v[0],5),round(v[2],5)) for v in vertices))
    def cross(o,a,b):return (a[0]-o[0])*(b[1]-o[1])-(a[1]-o[1])*(b[0]-o[0])
    low=[];high=[]
    for v in values:
        while len(low)>1 and cross(low[-2],low[-1],v)<=0:low.pop()
        low.append(v)
    for v in reversed(values):
        while len(high)>1 and cross(high[-2],high[-1],v)<=0:high.pop()
        high.append(v)
    pts=low[:-1]+high[:-1]
    #clockwise order makes the lower run travel rearward at positive speed
    pts=list(reversed(pts));cx=sum(p[0] for p in pts)/len(pts);cz=35*SCALE
    return [Vector((cx+(x-cx)*.993,0,cz+(z-cz)*.94)) for x,z in pts]

def belt(block,groups,material,side):
    base=groups[0]['indices']
    vertices=[point(v) for v in block['world_vertices']]
    path=contour([vertices[i] for i in base]);sizes=[(path[(i+1)%len(path)]-p).length for i,p in enumerate(path)]
    cumulative=[0]
    for length in sizes:cumulative.append(cumulative[-1]+length)
    total=cumulative[-1];pitch=total/LINK_COUNT
    lateral=sum(vertices[i].y for i in base)/len(base)
    def location(s):
        s%=total
        i=next(i for i in range(len(sizes)) if s<=cumulative[i+1])
        p=path[i].lerp(path[(i+1)%len(path)],(s-cumulative[i])/sizes[i]);p.y=lateral;return p
    frames=[]
    for i in range(LINK_COUNT):
        centre=location((i+.5)*pitch)
        tangent=(location((i+.55)*pitch)-location((i+.45)*pitch)).normalized()
        axle=Vector((0,1,0));normal=tangent.cross(axle).normalized()
        mat=Matrix((tangent,axle,normal)).transposed().to_4x4();mat.translation=centre;frames.append(mat)
    def project(v):
        v=Vector((v.x,0,v.z));best=(1e30,0)
        for i,p in enumerate(path):
            edge=path[(i+1)%len(path)]-p;t=max(0,min(1,(v-p).dot(edge)/edge.length_squared))
            distance=(v-p-edge*t).length_squared
            if distance<best[0]:best=(distance,cumulative[i]+t*sizes[i])
        return best[1]
    wheel_indices={i for g in groups if g['vertices']==86 for i in g['indices']}
    #the inner suspension block and broad inner guards are fixed hull geometry
    fixed_indices={i for g in groups if g['vertices'] in (100,21,19,17) for i in g['indices']}
    excluded=wheel_indices|fixed_indices
    coordinates=[project(v) for v in vertices]
    parts=[[] for _ in range(LINK_COUNT)]
    def cut(poly,bound,above):
        result=[]
        for a,b in zip(poly,poly[1:]+poly[:1]):
            ia=a[0]>=bound if above else a[0]<=bound
            ib=b[0]>=bound if above else b[0]<=bound
            if ia:result.append(a)
            if ia!=ib:
                t=(bound-a[0])/(b[0]-a[0]);result.append((bound,a[1].lerp(b[1],t),a[2].lerp(b[2],t)))
        return result
    for tri in block['triangles']:
        if any(i in excluded for i in tri):continue
        ss=[coordinates[i] for i in tri]
        if max(ss)-min(ss)>total/2:ss=[s+total if s<total/2 else s for s in ss]
        poly=[(s,vertices[i],Vector(block['uvs'][i])) for s,i in zip(ss,tri)]
        for slot in range(math.floor(min(ss)/pitch),math.floor(max(ss)/pitch)+1):
            clipped=cut(cut(poly,slot*pitch,True),(slot+1)*pitch,False)
            for j in range(1,len(clipped)-1):parts[slot%LINK_COUNT].append([clipped[0],clipped[j],clipped[j+1]])
    #phase wraps every pitch, so every bone must carry the same local link geometry
    lowest=min(frame.translation.z for frame in frames)
    canonical=min((i for i,frame in enumerate(frames) if frame.translation.z<lowest+.1),key=lambda i:abs(frames[i].translation.x))
    inverse=frames[canonical].inverted()
    template=[[(inverse@v,uv) for _,v,uv in tri] for tri in parts[canonical]]
    template_vertices=[];template_uvs=[];template_faces=[];lookup={}
    for tri in template:
        face=[]
        for v,uv in tri:
            key=tuple(round(n,6) for n in (*v,*uv))
            if key not in lookup:
                lookup[key]=len(template_vertices);template_vertices.append(v);template_uvs.append(uv)
            face.append(lookup[key])
        if len(set(face))==3:template_faces.append(face)
    verts=[];uvs=[];faces=[];weights={}
    for i,frame in enumerate(frames):
        begin=len(verts)
        verts.extend(frame@v for v in template_vertices);uvs.extend(template_uvs)
        faces.extend([[begin+index for index in face] for face in template_faces])
        weights[f'Trk{side}{i:02d}']=list(range(begin,len(verts)))
    obj=make_shape('Track'+side,verts,faces,uvs,material)
    return obj,weights,frames,pitch,fixed_indices

def main():
    bpy.ops.object.select_all(action='SELECT');bpy.ops.object.delete(use_global=False)
    scene=bpy.context.scene;scene.niftools_scene.game='FALLOUT_NV';scene.niftools_scene.scale_correction=1
    texture=WORK/'textures_png'
    live=configure_material('fo4_tank',str(texture/'fo4_tank_d.png'),str(texture/'fo4_tank_n.png'))
    hulk=configure_material('fo4_tank_hulk',str(texture/'fo4_tank_hulk_d.png'),str(texture/'fo4_tank_n.png'))
    blocks={b['name']:b for b in json.loads((SOURCE/'geometry.json').read_text())[0]['blocks'] if b['type']=='BSTriShape'}
    components={b['shape']:b['groups'] for b in json.loads((SOURCE/'components.json').read_text())}
    bones=[('Bip01',None,Matrix.Rotation(math.radians(-90),4,'Z')),('Base','Bip01',Matrix.Identity(4)),
        ('RotControl','Base',Matrix.Identity(4)),('Body','RotControl',Matrix.Identity(4))]
    shapes=[];weights={};wheels={};belts={};contacts={}
    def rigid(obj,bone):shapes.append(obj);weights[obj.name]={bone:list(range(len(obj.data.vertices)))}
    rigid(subset(blocks['TankMain:0'],range(int(blocks['TankMain:0']['num_vertices'])),'FO4TankHull',live),'Body')
    for name,side in [('TrackLeft01','L'),('TrackRight01','R')]:
        block=blocks[name];groups=components[name]
        track,skin,frames,pitch,fixed=belt(block,groups,live,side)
        shapes.append(track);weights[track.name]=skin
        for i,frame in enumerate(frames):bones.append((f'Trk{side}{i:02d}','RotControl',frame))
        belts['Track'+side]={'links':LINK_COUNT,'pitch':pitch,'frames':[[v for row in frame for v in row] for frame in frames]}
        wheel_parts=[]
        for g in groups:
            if g['vertices']!=86:continue
            vs=[point(block['world_vertices'][i]) for i in g['indices']]
            lo=Vector(tuple(min(v[a] for v in vs) for a in range(3)));hi=Vector(tuple(max(v[a] for v in vs) for a in range(3)))
            wheel_parts.append(((lo+hi)*.5,(hi.z-lo.z)*.5,g))
        road=[w for w in wheel_parts if w[1]>12]
        rollers=sorted([w for w in wheel_parts if w[1]<=12],key=lambda w:w[0].x)
        animated=road+[w for i,w in enumerate(rollers) if i not in (1,3,5)]
        assert len(animated)==16
        for i,(centre,radius,g) in enumerate(sorted(animated,key=lambda w:-w[0].x),1):
            bone=f'TrkWhl{side}{i:02d}';bones.append((bone,'RotControl',Matrix.Translation(centre)))
            rigid(subset(block,g['indices'],bone,live),bone)
            wheels[bone]={'centre':list(centre),'radius':radius,'half_width':5.2}
        fixed.update(i for _,_,g in wheel_parts if g not in [w[2] for w in animated] for i in g['indices'])
        rigid(subset(block,fixed,'Suspension'+side,live),'Body')
        road_low=sorted([w for w in road if w[0].z<25],key=lambda w:-w[0].x)
        front,rear=road_low[0][0],road_low[-1][0];contacts[side]={'front':list(front),'rear':list(rear)}
        bones.extend([(f'SteerF{side}','RotControl',Matrix.Translation(front)),(f'WheelF{side}',f'SteerF{side}',Matrix.Translation(front)),(f'WheelR{side}','RotControl',Matrix.Translation(rear))])
    turret_pivot=point((-51,0,108))
    bore_elevation=math.radians(4)
    bore_tip=Vector((368.4675598,-.195,159.375))
    pivot_source=Vector((54,bore_tip.y,bore_tip.z-(bore_tip.x-54)*math.tan(bore_elevation)))
    gun_pivot=point(pivot_source)
    gun_level=Matrix.Translation(gun_pivot) @ Matrix.Rotation(bore_elevation,4,'Y') @ Matrix.Translation(-gun_pivot)
    muzzle=gun_level @ point(bore_tip)
    muzzle.x+=1.5
    muzzle.y=gun_pivot.y;muzzle.z=gun_pivot.z
    bones.extend([('Turret','RotControl',Matrix.Translation(turret_pivot)),('Gun','Turret',Matrix.Translation(gun_pivot)),('ProjectileNode','Gun',Matrix.Translation(muzzle))])
    for name,bone in [('TurretHead','Turret'),('barrel','Gun')]:
        obj=subset(blocks[name],range(int(blocks[name]['num_vertices'])),bone,live)
        if bone=='Gun':obj.data.transform(gun_level)
        rigid(obj,bone)
    #rotated outer plates can extend slightly below the donor's original belt floor
    floor=world_bounds(shapes)[0].z
    lift=Vector((0,0,-floor))
    for shape in shapes:shape.data.transform(Matrix.Translation(lift))
    for name,parent,frame in bones:
        if name not in ('Bip01','Base','RotControl','Body'):frame.translation+=lift
    turret_pivot+=lift;gun_pivot+=lift;muzzle+=lift
    for info in wheels.values():info['centre'][2]+=lift.z
    for entries in contacts.values():
        for centre in entries.values():centre[2]+=lift.z
    for info in belts.values():
        for frame in info['frames']:frame[11]+=lift.z
    minimum,maximum=world_bounds(shapes)
    collision_shapes=[s for s in shapes if s.name!='Gun'];hull_min,hull_max=world_bounds(collision_shapes)
    support=[]
    for x in (hull_min.x,hull_max.x):
        for y in (hull_min.y,hull_max.y):
            for z in (8,130):support.append([x,y,z])
    for x in (-100,80):
        for y in (-80,80):support.append([x,y,178])
    ground=configure_preview(minimum,maximum,str(WORK/'preview.png'))
    scene.camera.data.ortho_scale=(maximum.x-minimum.x)*1.1
    scene.world.node_tree.nodes['Background'].inputs['Color'].default_value=(.3,.3,.3,1)
    scene.world.node_tree.nodes['Background'].inputs['Strength'].default_value=1.5
    for light in bpy.data.lights:light.energy*=12
    scene.view_settings.exposure=1
    scene.render.resolution_x=1400;scene.render.resolution_y=1000;scene.render.resolution_percentage=100
    scene.render.filepath=str(WORK/'preview.png');bpy.ops.render.render(write_still=True);ground.hide_render=True
    hulk_root=bpy.data.objects.new('FO4TankHulk',None);scene.collection.objects.link(hulk_root)
    hulk_root.nif_object.nodetype='BSFadeNode';hulk_root.nif_object.flags=0x8000E;hulk_root.nif_object.bsxflags=130
    for obj in shapes:obj.parent=hulk_root;obj.data.materials[0]=hulk
    collision=add_hulk_collision(hulk_root,hull_min,hull_max)
    export_nif(str(MESH/'fo4-tank_hulk.nif'),[hulk_root,*shapes,collision])
    rig.GLOSS_PREFIX='fo4_tank_';rig.patch_texture_paths(str(MESH/'fo4-tank_hulk.nif'))
    pristine=WORK/'build_meshes'/'fo4-tank_hulk_source.nif'
    pristine.parent.mkdir(parents=True,exist_ok=True)
    shutil.copyfile(MESH/'fo4-tank_hulk.nif',pristine)
    for obj in shapes:obj.parent=None;obj.data.materials[0]=live
    bpy.data.objects.remove(collision,do_unlink=True);bpy.data.objects.remove(hulk_root,do_unlink=True)
    armature=rig.create_rig(bones)
    for obj in shapes:rig.skin_groups(obj,armature,weights[obj.name])
    for name,angle,axis in [('Turret',30,'Z'),('Gun',-10,'Y')]:
        pose=armature.pose.bones[name];pose.rotation_mode='QUATERNION'
        pose.matrix=pose.matrix @ rig.CORRECTION_INV.inverted() @ Matrix.Rotation(math.radians(angle),4,axis) @ rig.CORRECTION_INV
    bpy.context.view_layer.update()
    for name,info in wheels.items():
        armature.pose.bones[name].matrix=Matrix.Translation(Vector(info['centre'])) @ Matrix.Rotation(math.radians(40),4,'Y') @ rig.CORRECTION_INV
    for side in ('L','R'):
        fs=belts['Track'+side]['frames'];frames=[Matrix([v[i:i+4] for i in range(0,16,4)]) for v in fs]
        for i in range(LINK_COUNT):armature.pose.bones[f'Trk{side}{i:02d}'].matrix=rig.interpolate(frames[i],frames[(i+1)%LINK_COUNT],.5)@rig.CORRECTION_INV
    bpy.context.view_layer.update();ground.hide_render=False;scene.render.filepath=str(WORK/'controls_preview.png');bpy.ops.render.render(write_still=True);ground.hide_render=True
    for bone in armature.pose.bones:bone.matrix_basis=Matrix.Identity(4)
    bpy.context.view_layer.update();bound=add_bound(armature,minimum,maximum)
    bpy.context.preferences.filepaths.save_version=0
    select_only([armature],armature);bpy.ops.wm.save_as_mainfile(filepath=str(WORK/'fo4_tank_rigged.blend'))
    export_nif(str(MESH/'skeleton.nif'),[armature,bound]);align_actor_skeleton(str(MESH/'skeleton.nif'))
    armature.name='fo4_tank';armature.nif_object.nodetype='NiNode';armature.nif_object.bsxflags=0
    for obj in shapes:obj.nif_object.skeleton_root=armature.name
    export_nif(str(MESH/'fo4-tank.nif'),[armature,*shapes]);flatten_body_nif(str(MESH/'fo4-tank.nif'));rig.patch_texture_paths(str(MESH/'fo4-tank.nif'))
    report={'scale':SCALE,'game_bounds':{'minimum':list(minimum),'maximum':list(maximum)},'hull_bounds':{'minimum':list(hull_min),'maximum':list(hull_max)},'turret_pivot':list(turret_pivot),'gun_pivot':list(gun_pivot),'muzzle':list(muzzle),'wheels':wheels,'belts':belts,'road_wheels':contacts,'support_hull':support,'render_triangles':sum(rig.count_triangles(s) for s in shapes),'geometry':{s.name:{'vertices':len(s.data.vertices),'triangles':rig.count_triangles(s)} for s in shapes}}
    (WORK/'build_report.json').write_text(json.dumps(report,indent=2)+'\n')
    print('FO4 tank complete',report['render_triangles'],report['game_bounds'])

if __name__=='__main__':main()
