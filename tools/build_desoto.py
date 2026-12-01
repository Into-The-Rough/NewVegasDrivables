"""Convert Renafox's DeSoto and fit an original, occupied cabin."""
import json
import math
import os
from pathlib import Path
import sys
import bpy
import bmesh
from mathutils import Matrix, Vector
from mathutils.geometry import tessellate_polygon, intersect_point_tri_2d
sys.path.insert(0,os.path.dirname(__file__))
import build_old_rusty_car as car
import desoto_engine_bay
from build_buggy_replacement import configure_materials, patch_texture_paths
ROOT=Path(__file__).resolve().parents[1]
WORK=ROOT/'assets/work/desoto'
MESH=ROOT/'mod/meshes/drivables/desoto'
SCALE=65.0
RADIUS=.42005515*SCALE

def finish(obj, material, name):
    obj.name=name
    car.select_only([obj])
    bpy.ops.object.transform_apply(location=True,rotation=True,scale=True)
    obj.data.materials.clear(); obj.data.materials.append(material)
    obj.nif_object.flags=0x8000E
    return obj

def box(name, center, size, material, bevel=1):
    bpy.ops.mesh.primitive_cube_add(size=1,location=center)
    obj=bpy.context.object; obj.scale=size
    car.select_only([obj]); bpy.ops.object.transform_apply(location=False,rotation=False,scale=True)
    if bevel:
        mod=obj.modifiers.new('edge wear','BEVEL');mod.width=min(bevel,min(size)*.4);mod.segments=2
        bpy.ops.object.modifier_apply(modifier=mod.name)
    return finish(obj,material,name)

def cabin(materials):
    material=materials['metal']
    objects=[]
    def add(name,center,size,bevel=1):
        mat=materials['interior'] if 'Seat' in name and 'Leg' not in name else materials['trim']
        obj=box(name,center,size,mat,bevel);objects.append(obj);return obj
    add('DeSotoFloor',(-15,0,21),(193,140,3))
    add('DeSotoTransmissionTunnel',(4,0,27),(155,15,11),4)
    for label,x,width in (('Front',0,116),('Rear',-68,110)):
        add('DeSotoSeat'+label,(x,0,38),(48,width,12),5)
        for side in (-1,1):
            add(f'DeSotoSeat{label}Insert{side}',(x+1,side*28,42.6),(39,48,2.8),1)
        back=add('DeSotoSeatBack'+label,(x-24,0,63),(10,width,42),4)
        pivot=Vector((x-21,0,44))
        back.data.transform(Matrix.Translation(pivot)@Matrix.Rotation(math.radians(-10),4,'Y')@Matrix.Translation(-pivot))
        for side in (-1,1):
            add(f'DeSotoSeat{label}Leg{side}',(x,side*43,28),(30,4,10),1)
    add('DeSotoDashboard',(58,0,76),(22,127,13),3)
    add('DeSotoFirewall',(77,0,48),(3,135,52),1)
    add('DeSotoEngineBlock',(138,0,43),(63,48,35),3)
    for side in (-1,1):add(f'DeSotoValveCover{side}',(140,side*23,61),(64,14,11),3)
    add('DeSotoRadiator',(185,0,44),(6,109,40),2)
    add('DeSotoInstrumentCluster',(45,33,79),(5,39,13),2)
    add('DeSotoGlovebox',(45,-29,75),(2,47,12),.5)
    for y in (20,33,46):
        mesh=bpy.data.meshes.new('dial');mesh.from_pydata([(42.3,y-4,75),(42.3,y-4,83),(42.3,y+4,83),(42.3,y+4,75)],[],[(0,1,2,3)]);mesh.update()
        uv=mesh.uv_layers.new()
        for loop,co in zip(uv.data,((0,0),(0,1),(1,1),(1,0))):loop.uv=co
        obj=bpy.data.objects.new(f'DeSotoGauge{y}',mesh);bpy.context.scene.collection.objects.link(obj)
        objects.append(finish(obj,materials['instruments'],obj.name))
    for side in (-1,1):
        add(f'DeSotoDoorCard{side}',(15,side*69,50),(105,3,48),1)
        add(f'DeSotoRearDoorCard{side}',(-73,side*69,50),(65,3,48),1)
        add(f'DeSotoArmrest{side}',(-7,side*65,57),(29,7,5),2)
        add(f'DeSotoDoorHandle{side}',(30,side*66,66),(13,2,3),.6)
    centre=Vector((35,33,76));tilt=math.radians(105)
    bpy.ops.mesh.primitive_torus_add(major_radius=14,minor_radius=1.15,major_segments=32,minor_segments=8,location=centre,rotation=(0,tilt,0))
    objects.append(finish(bpy.context.object,material,'DeSotoSteeringWheel'))
    add('DeSotoSteeringHub',centre,(4,4,4),1.5)
    def rod(name,p,q,radius):
        bpy.ops.mesh.primitive_cylinder_add(vertices=12,radius=radius,depth=(q-p).length,location=(p+q)/2)
        obj=bpy.context.object;obj.rotation_euler=(q-p).to_track_quat('Z','Y').to_euler()
        objects.append(finish(obj,material,name))
    rod('DeSotoSteeringColumn',centre,Vector((58,33,69.8)),2.1)
    for angle in (0,120,240):
        a=math.radians(angle)
        q=centre+Matrix.Rotation(tilt,3,'Y')@Vector((12*math.cos(a),12*math.sin(a),0))
        rod(f'DeSotoSteeringSpoke{angle}',centre,q,.65)
    for side in (-1,1):
        add(f'DeSotoPedal{side}',(54,33+side*8,27),(10,7,2),.7)
    return objects

def restore_wheel(obj,center):
    #recover circular tread rings; keep radial hub detail and original UVs
    for v in obj.data.vertices:
        dx=v.co.x-center.x; dz=v.co.z-center.z
        radius=math.hypot(dx,dz)
        if radius>RADIUS*.76:
            v.co.x=center.x+dx/radius*RADIUS
            v.co.z=center.z+dz/radius*RADIUS
    car.select_only([obj]);bpy.ops.object.mode_set(mode='EDIT');bpy.ops.mesh.select_all(action='SELECT');bpy.ops.mesh.normals_make_consistent(inside=False);bpy.ops.object.mode_set(mode='OBJECT')

def open_cabin(body,glass):
    #the glass sill follows the opening; a bounding box also removes exterior trim and cowl
    outline={tuple(v.co) for v in glass.data.vertices if v.co.z<85}
    middle=sum((Vector(v) for v in outline),Vector())/len(outline)
    outline=sorted(outline,key=lambda v:math.atan2(v[1]-middle.y,v[0]-middle.x))
    points=[Vector((v[0],v[1],0)) for v in outline]
    footprint=[[points[i].to_2d() for i in tri] for tri in tessellate_polygon([points])]
    mesh=bmesh.new();mesh.from_mesh(body.data);mesh.normal_update()
    filler=[]
    for face in mesh.faces:
        if face.normal.z<=0 or not all(-155<v.co.x<87 and 74<v.co.z<85 for v in face.verts):continue
        centre=face.calc_center_median().to_2d()
        if any(intersect_point_tri_2d(centre,*tri) for tri in footprint):filler.append(face)
    assert len(filler)==28,len(filler)
    #retain the window shelves, overlapping the dashboard and rear seat back
    mesh.faces.index_update();keep={f.index for f in filler}
    shelves=[]
    for name,x,direction in (('DeSotoCowlShelf',65,1),('DeSotoRearShelf',-96,-1)):
        shelf=mesh.copy()
        bmesh.ops.delete(shelf,geom=[f for f in shelf.faces if f.index not in keep],context='FACES')
        bmesh.ops.bisect_plane(shelf,geom=list(shelf.verts)+list(shelf.edges)+list(shelf.faces),
                               dist=.00001,plane_co=(x,0,0),plane_no=(direction,0,0),clear_inner=True)
        shelf.normal_update()
        data=bpy.data.meshes.new(name);shelf.to_mesh(data);shelf.free()
        obj=bpy.data.objects.new(name,data);bpy.context.scene.collection.objects.link(obj)
        car.select_only([obj]);mod=obj.modifiers.new('sheet thickness','SOLIDIFY');mod.thickness=.6;mod.offset=-1
        bpy.ops.object.modifier_apply(modifier=mod.name);shelves.append(obj)
    bmesh.ops.delete(mesh,geom=filler,context='FACES');mesh.to_mesh(body.data);mesh.free()
    return shelves

def thin_roof_liner(obj):
    #the source liner bridges the curved roof with deep flat triangles
    bm=bmesh.new();bm.from_mesh(obj.data);bm.normal_update()
    outer=[f for f in bm.faces if f.normal.z>.5 and all(v.co.z>100 for v in f.verts)]
    inner=[f for f in bm.faces if f.normal.z<-.7 and all(v.co.z>95 for v in f.verts)]
    assert len(outer)>10 and len(inner)>10,(len(outer),len(inner))
    uv=bm.loops.layers.uv.active;copies={}
    for f in outer:
        for v in f.verts:
            if v not in copies:copies[v]=bm.verts.new(v.co-Vector((0,0,1.2)))
        new=bm.faces.new([copies[v] for v in reversed(f.verts)])
        new.material_index=f.material_index
        for src,dst in zip(reversed(f.loops),new.loops):
            if uv:dst[uv].uv=src[uv].uv
    report=dict(removed_triangles=len(inner),replacement_triangles=len(outer),thickness=1.2)
    bmesh.ops.delete(bm,geom=inner,context='FACES_ONLY')
    bm.normal_update();bm.to_mesh(obj.data);bm.free();obj.data.update()
    return report

def main():
    bpy.ops.object.select_all(action='SELECT');bpy.ops.object.delete(use_global=False)
    bpy.context.scene.niftools_scene.game='FALLOUT_NV';bpy.context.scene.niftools_scene.scale_correction=1
    live,wreck=configure_materials(str(WORK/'textures_png'),'desoto',('body','glass','interior','trim','metal','instruments'))
    for mat in (live['glass'],wreck['glass']):
        mat.nif_alpha.use_alpha=True;mat.nif_alpha.enable_blending=True;mat.nif_alpha.enable_testing=False
        mat.use_backface_culling=False
        nodes=mat.node_tree.nodes;shader=next(n for n in nodes if n.type=='BSDF_PRINCIPLED');diff=nodes.get('Diffuse')
        mat.node_tree.links.new(diff.outputs['Alpha'],shader.inputs['Alpha'])
        mat.surface_render_method='DITHERED'
    bpy.ops.wm.fbx_import(filepath=str(WORK/'source/model/desoto.FBX'))
    imported=[o for o in bpy.context.scene.objects if o.type=='MESH']
    objects={o.name:o for o in imported}
    assert set(objects)=={'Object001','Object002','Plane001'},set(objects)
    bpy.data.objects.remove(objects['Plane001'],do_unlink=True)
    body=objects['Object001'];glass=objects['Object002']
    for obj in (body,glass):
        det=obj.matrix_world.determinant();obj.data.transform(obj.matrix_world);obj.matrix_world=Matrix.Identity(4)
        if det<0:
            car.select_only([obj]);bpy.ops.object.mode_set(mode='EDIT');bpy.ops.mesh.select_all(action='SELECT');bpy.ops.mesh.flip_normals();bpy.ops.object.mode_set(mode='OBJECT')
    wheels=[c for c in car.component_data(body) if len(c['vertices']) in (80,90)]
    assert len(wheels)==4
    midpoint=sum(c['centre'].y for c in wheels)/4
    height=RADIUS-sum(c['centre'].z for c in wheels)/4*SCALE
    matrix=Matrix.Translation((midpoint*SCALE,0,height))@Matrix.Rotation(math.pi/2,4,'Z')@Matrix.Scale(SCALE,4)
    shapes=[];bones={};centres={}
    for source in sorted(wheels,key=lambda c:(c['centre'].y,c['centre'].x)):
        #separation changes indices, find the current component at the source centre
        component=min(car.component_data(body),key=lambda c:(c['centre']-source['centre']).length)
        wheel=car.separate_selected(body,set(component['vertices']))
        wheel.data.transform(matrix)
        center=matrix@source['centre'];name='Wheel'+('F' if center.x>0 else 'R')+('L' if center.y>0 else 'R')
        restore_wheel(wheel,center);finish(wheel,live['body'],name+'_Geometry')
        shapes.append(wheel);bones[wheel.name]=name;centres[name]=center
    #the static source omits rear tyre sectors hidden by the arches; use complete same-side wheels
    for side in ('L','R'):
        front=next(o for o in shapes if bones[o.name]=='WheelF'+side)
        rear=next(o for o in shapes if bones[o.name]=='WheelR'+side)
        rear.data=front.data.copy()
        rear.data.transform(Matrix.Translation(centres['WheelR'+side]-centres['WheelF'+side]))
    body.data.transform(matrix);glass.data.transform(matrix)
    for obj,mat,name in ((body,live['body'],'DeSotoBody'),(glass,live['glass'],'DeSotoGlass')):
        if obj==body:
            roof_liner=thin_roof_liner(obj)
            for shelf in open_cabin(body,glass):
                finish(shelf,live['trim'],shelf.name);shapes.append(shelf);bones[shelf.name]='Body'
        finish(obj,mat,name);shapes.append(obj);bones[name]='Body'
    shell=[body,next(o for o in shapes if o.name=='DeSotoCowlShelf')]
    for obj in cabin(live)+desoto_engine_bay.build(live,box,finish,shell): shapes.append(obj);bones[obj.name]='Body'
    for obj in shapes:
        car.select_only([obj]);mod=obj.modifiers.new('triangles','TRIANGULATE');bpy.ops.object.modifier_apply(modifier=mod.name)
    minimum,maximum=car.world_bounds(shapes)
    ground=car.configure_preview(minimum,maximum,str(WORK/'preview.png'))
    scene=bpy.context.scene;scene.camera.data.ortho_scale=(maximum.x-minimum.x)*1.1
    bpy.ops.object.light_add(type='SUN',rotation=(.4,-.7,-.6));bpy.context.object.data.energy=2.5
    scene.world.node_tree.nodes['Background'].inputs['Strength'].default_value=.8
    scene.render.filepath=str(WORK/'preview.png');bpy.ops.render.render(write_still=True)
    ground.hide_render=True
    #save a roof cutaway proof of the authored cabin
    roof=body.copy();roof.data=body.data.copy();bpy.context.scene.collection.objects.link(roof)
    car.select_only([roof]);bpy.ops.object.mode_set(mode='EDIT');bpy.ops.mesh.select_all(action='DESELECT');bpy.ops.object.mode_set(mode='OBJECT')
    for v in roof.data.vertices:v.select=v.co.z>88 and -115<v.co.x<70
    bpy.ops.object.mode_set(mode='EDIT');bpy.ops.mesh.delete(type='VERT');bpy.ops.object.mode_set(mode='OBJECT')
    body.hide_render=True;glass.hide_render=True;bpy.context.scene.render.filepath=str(WORK/'interior.png');bpy.ops.render.render(write_still=True)
    body.hide_render=False;glass.hide_render=False;bpy.data.objects.remove(roof,do_unlink=True)
    hulk=bpy.data.objects.new('DeSotoHulk',None);bpy.context.scene.collection.objects.link(hulk)
    hulk.nif_object.nodetype='BSFadeNode';hulk.nif_object.flags=0x8000E;hulk.nif_object.bsxflags=130
    for obj in shapes:
        obj.parent=hulk;key=obj.data.materials[0].name.removeprefix('desoto_');obj.data.materials[0]=wreck[key]
    collision=car.add_hulk_collision(hulk,minimum,maximum)
    car.export_nif(str(MESH/'desoto_hulk.nif'),[hulk,*shapes,collision]);patch_texture_paths(str(MESH/'desoto_hulk.nif'),'desoto')
    for obj in shapes:
        obj.parent=None;key=obj.data.materials[0].name.removeprefix('desoto_').removesuffix('_hulk');obj.data.materials[0]=live[key]
    bpy.data.objects.remove(collision,do_unlink=True);bpy.data.objects.remove(hulk,do_unlink=True)
    arm=car.create_armature(centres)
    for obj in shapes:car.skin_mesh(obj,arm,bones[obj.name])
    bound=car.add_bound(arm,minimum,maximum)
    car.export_nif(str(MESH/'skeleton.nif'),[arm,bound]);car.align_actor_skeleton(str(MESH/'skeleton.nif'))
    arm.name='desoto';arm.nif_object.nodetype='NiNode';arm.nif_object.bsxflags=0
    for obj in shapes:obj.nif_object.skeleton_root=arm.name
    car.export_nif(str(MESH/'desoto.nif'),[arm,*shapes]);car.flatten_body_nif(str(MESH/'desoto.nif'));patch_texture_paths(str(MESH/'desoto.nif'),'desoto')
    bpy.ops.wm.save_as_mainfile(filepath=str(WORK/'desoto_rigged.blend'))
    report=dict(roof_liner=roof_liner,scale=SCALE,game_bounds=dict(minimum=list(minimum),maximum=list(maximum)),dimensions=list(maximum-minimum),wheel_centres={n:list(v) for n,v in centres.items()},wheel_radius=RADIUS,render_triangles=sum(car.count_triangles(o) for o in shapes),geometry_bones=bones,driver_cushion=[0,33,44],passenger_cushion=[0,-33,44],floor_z=22.5,roof_z=maximum.z,modifications=['removed sealed cabin filler while preserving cowl and sill trim','fitted opaque shelf from dashboard to windscreen','fitted rear parcel shelf from seat back to window', 'removed baked shadow','rounded tyres','completed rear wheels from same-side front geometry','separated rigged wheels','original cabin furniture','transparent dirty glass','enclosed engine bay with original fittings','FNV materials'])
    (WORK/'build_report.json').write_text(json.dumps(report,indent=2)+'\n',newline='\n')
    print(json.dumps(report,indent=2))
if __name__=='__main__':main()
