"""Author fixed inner panels and engine furniture for the exposed DeSoto bay."""
import bpy
from mathutils import Vector
from mathutils.bvhtree import BVHTree


def build(materials,box,finish,shell):
    vertices=[];faces=[]
    for obj in shell:
        offset=len(vertices);vertices.extend(v.co.copy() for v in obj.data.vertices)
        faces.extend(tuple(i+offset for i in p.vertices) for p in obj.data.polygons)
    exterior=BVHTree.FromPolygons(vertices,faces)
    objects=[]
    def add(name,centre,size,key='trim',bevel=.5):
        obj=box('DeSotoBay'+name,centre,size,materials[key],bevel);objects.append(obj);return obj
    def cylinder(name,a,b,radius,key='metal'):
        a,b=Vector(a),Vector(b)
        bpy.ops.mesh.primitive_cylinder_add(vertices=16,radius=radius,depth=(b-a).length,location=(a+b)/2)
        obj=bpy.context.object;obj.rotation_euler=(b-a).to_track_quat('Z','Y').to_euler()
        objects.append(finish(obj,materials[key],'DeSotoBay'+name))
    def panel(name,outline):
        mesh=bpy.data.meshes.new(name)
        mesh.from_pydata(outline,[],[tuple(range(len(outline)))]);mesh.update()
        uv=mesh.uv_layers.new()
        for loop,v in zip(uv.data,outline):loop.uv=(v[0]/100,v[2]/100)
        obj=bpy.data.objects.new('DeSotoBay'+name,mesh);bpy.context.scene.collection.objects.link(obj)
        bpy.ops.object.select_all(action='DESELECT');obj.select_set(True);bpy.context.view_layer.objects.active=obj
        mod=obj.modifiers.new('pressed sheet','SOLIDIFY');mod.thickness=1;mod.offset=0
        bpy.ops.object.modifier_apply(modifier=mod.name)
        objects.append(finish(obj,materials['trim'],obj.name))
    add('Undertray',(138,0,22.5),(123,132,3),bevel=0)
    add('FrontApron',(197,0,43),(3,132,42),bevel=0)
    panel('UpperFirewall',[(76,-66,72),(76,66,72),(76,66,74),(76,0,78),(76,-66,74)])
    for side in (-1,1):
        y=side*55
        panel('InnerWing'+str(side),[(77,y,23),(198,y,23),(198,y,64),(185,y,67),(100,y,75),(77,y,75)])
        panel('WingLedge'+str(side),[(77,y,75),(100,y,75),(185,y,67),(198,y,64),
              (198,side*72,64),(185,side*72,67),(100,side*72,75),(77,side*72,75)])
        add('ChassisRail'+str(side),(138,side*43,27),(120,6,8),bevel=.7)
    add('Battery',(100,-40,43),(18,18,20),bevel=1)
    for side in (-1,1):add('BatteryTerminal'+str(side),(100,-40+side*5,54),(3,3,2),'metal',.2)
    cylinder('Carburettor',(137,0,58),(137,0,66),5)
    cylinder('AirCleaner',(137,0,66),(137,0,71),12)
    cylinder('Alternator',(164,-32,42),(174,-32,42),6)
    cylinder('FanHub',(169,0,44),(177,0,44),4)
    add('FanVertical',(176,0,44),(1.5,3,27),'metal',.4)
    add('FanHorizontal',(176,0,44),(1.5,27,3),'metal',.4)
    for name,points,radius in (
        ('UpperHose',[(184,15,58),(174,15,65),(157,8,64)],1.8),
        ('LowerHose',[(184,-25,32),(172,-25,29),(155,-20,31)],1.8),
        ('BatteryLead',[(101,-35,54),(105,-29,47),(120,-29,42)],.7)):
        for i,(a,b) in enumerate(zip(points,points[1:])):cylinder(name+str(i),a,b,radius,'trim')
    for i in range(7):add('RadiatorFin'+str(i),(181.5,-45+i*15,44),(1,1.2,33),'metal',0)
    #bury the pressed lips under the actual curved fenders and closed bonnet
    for obj in objects:
        for vertex in obj.data.vertices:
            hit=exterior.ray_cast(Vector((vertex.co.x,vertex.co.y,150)),Vector((0,0,-1)))[0]
            if hit is not None and hit.z>60:vertex.co.z=min(vertex.co.z,hit.z-.7)
        obj.data.update()
    merged=[]
    groups=[(name,[o for o in objects if o.data.materials[0]==materials[key]])
            for key,name in (('trim','DeSotoBayShell'),('metal','DeSotoBayMetal'))]
    for name,group in groups:
        bpy.ops.object.select_all(action='DESELECT')
        for obj in group:obj.select_set(True)
        bpy.context.view_layer.objects.active=group[0];bpy.ops.object.join()
        obj=bpy.context.object;obj.name=name;merged.append(obj)
    return merged
