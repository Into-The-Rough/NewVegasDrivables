"""Build editable, textured engine-bay geometry for the Highwayman bonnet pilot."""

import json
import math
import sys
from collections import defaultdict
from pathlib import Path

import bpy
from mathutils import Vector

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'assets/work/highwayman-bonnet'
COLORS = {'bay': (.22,.25,.24), 'block': (.53,.29,.17), 'alloy': (.8,.83,.8),
          'rubber': (.075,.08,.072), 'brass': (.72,.49,.23), 'red': (.55,.12,.07)}
source = json.loads((WORK/'preview_geometry.json').read_text())
bpy.ops.wm.read_factory_settings(use_empty=True)
materials = {}
for key, color in COLORS.items():
    material = bpy.data.materials.new(key)
    material.diffuse_color = (*color,1)
    materials[key] = material
parts = []


def finish(obj, name, material, moving=False):
    obj.name = name
    obj.data.materials.append(materials[material])
    obj['moving'] = moving
    parts.append(obj)
    return obj


def box(name, center, size, material='bay', bevel=.5, rotation=(0,0,0), moving=False):
    bpy.ops.mesh.primitive_cube_add(size=1, location=center)
    obj = bpy.context.object
    obj.dimensions = size
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    obj.rotation_euler = rotation
    if bevel:
        mod = obj.modifiers.new('pressed edge', 'BEVEL')
        mod.width, mod.segments = bevel, 2
    return finish(obj,name,material,moving)


def cylinder(name, a, b, radius, material='alloy', sides=12, moving=False):
    a,b = Vector(a),Vector(b)
    bpy.ops.mesh.primitive_cylinder_add(vertices=sides, radius=radius, depth=(b-a).length,
                                      location=(a+b)*.5)
    obj = bpy.context.object
    obj.rotation_euler = (b-a).to_track_quat('Z','Y').to_euler()
    for p in obj.data.polygons:
        p.use_smooth = len(p.vertices) == 4
    return finish(obj,name,material,moving)


def tube(name, points, radius, material='rubber', moving=False, smooth=True):
    curve = bpy.data.curves.new(name,'CURVE')
    curve.dimensions = '3D'
    curve.resolution_u = 5
    curve.bevel_depth = radius
    curve.bevel_resolution = 1
    curve.use_fill_caps = True
    spline = curve.splines.new('BEZIER' if smooth else 'POLY')
    if smooth:
        spline.bezier_points.add(len(points)-1)
        for p,co in zip(spline.bezier_points,points):
            p.co = co
            p.handle_left_type = p.handle_right_type = 'AUTO'
    else:
        spline.points.add(len(points)-1)
        for p,co in zip(spline.points,points):
            p.co = (*co,1)
    obj = bpy.data.objects.new(name,curve)
    bpy.context.collection.objects.link(obj)
    return finish(obj,name,material,moving)


def mesh_part(name, vertices, faces, material='bay', moving=False):
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(vertices,[],faces)
    mesh.update()
    obj = bpy.data.objects.new(name,mesh)
    bpy.context.collection.objects.link(obj)
    return finish(obj,name,material,moving)


def lid_height(x,y):
    hits = []
    for panel in source['meshes']:
        if panel['name'] not in ('HighwaymanBonnetOuter','HighwaymanBody0'):
            continue
        for tri in panel['triangles']:
            a,b,c = [panel['vertices'][i] for i in tri]
            if x<min(a[0],b[0],c[0])-.001 or x>max(a[0],b[0],c[0])+.001:
                continue
            det = (b[1]-c[1])*(a[0]-c[0])+(c[0]-b[0])*(a[1]-c[1])
            if abs(det)<1e-8:
                continue
            u = ((b[1]-c[1])*(x-c[0])+(c[0]-b[0])*(y-c[1]))/det
            v = ((c[1]-a[1])*(x-c[0])+(a[0]-c[0])*(y-c[1]))/det
            if min(u,v,1-u-v)>=-.001:
                hits.append(u*a[2]+v*b[2]+(1-u-v)*c[2])
    return max(hits) if hits else 85-(x-78)*.115-abs(y)*.06


box('bay pan',(120,0,33),(94,106,2),bevel=.6)
box('firewall',(75,0,56),(2,107,46),bevel=.4)
box('front apron',(167,0,51),(2,106,35),bevel=.4)
for side in (-1,1):
    #the sloping inner wings stay inside the tyre's inner face
    stations = (73,83,100,120,140,159,169)
    for a,b in zip(stations,stations[1:]):
        za,zb = (lid_height(x,side*53)-1.8 for x in (a,b))
        vertices = [(a,side*53,33),(b,side*53,33),(b,side*53,zb),(a,side*53,za),
                    (a,side*51.8,33),(b,side*51.8,33),(b,side*51.8,zb),(a,side*51.8,za)]
        faces = [(0,3,2,1),(4,5,6,7),(0,1,5,4),(3,7,6,2),(0,4,7,3),(1,2,6,5)]
        if side<0:
            faces = [tuple(reversed(f)) for f in faces]
        mesh_part('inner wing',vertices,faces)
    tube('aperture gutter',[(x,side*y,lid_height(x,side*y)-1.4)
                           for x,y in [(78,42),(83,49),(159,49),(166,42)]],.8,'rubber',smooth=False)
    for x in (82,96,146,160):
        z = lid_height(x,side*49)-1.2
        cylinder('wing screw',(x,side*50,z-.4),(x,side*50,z+.3),.7,sides=6)
    for z in (42,49,56,63,70):
        box('firewall pressing',(76.3,side*33,z),(.8,22,.8),bevel=.2)
    box('engine bearer',(111,side*20,43),(57,4,5),bevel=.6)
    cylinder('engine mount',(113,side*22,44),(113,side*22,49),3.2,'rubber')

box('sump',(111,0,43),(39,24,10),'bay',1.5)
box('crankcase',(111,0,52),(45,29,15),'block',1.3)
for side in (-1,1):
    angle = side*math.radians(24)
    box('cylinder bank',(109,side*13,62),(43,15,17),'block',1.0,rotation=(angle,0,0))
    box('rocker gasket',(109,side*17,69),(46,12,1.2),'rubber',.3,rotation=(angle,0,0))
    box('rocker cover',(109,side*17,71),(44,11,4.5),'alloy',1.0,rotation=(angle,0,0))
    for y in (-3,-1.5,0,1.5,3):
        box('cover cooling rib',(109,side*17+y,73.2),(37,.45,.75),'alloy',.2,
            rotation=(angle,0,0))
    for x in (90,102,116,128):
        cylinder('cover bolt',(x,side*21.7,72),(x,side*21.7,73.3),.7,sides=6)
        cylinder('plug ceramic',(x,side*22,64),(x,side*25,65),.9,'alloy')
        tube('ignition lead',[(83,side*4,70),(87,side*18,75),(x,side*25,69),
                             (x,side*25,65)],.42,'rubber')
        tube('header primary',[(x,side*21,60),(x+1,side*28,57),(x-4,side*30,49),
                               (87,side*30,47)],1.4,'block')
    tube('collector',[(87,side*30,47),(80,side*30,43),(74,side*28,38)],2.2,'bay')
    for x in (94,107,120,129):
        box('block web',(x,side*15,53),(1.2,2,10),'block',.2)

box('intake manifold',(106,0,71),(40,17,8),'alloy',1.2)
box('blower adaptor',(106,0,75),(43,18,2),'bay',.4)
cylinder('distributor',(84,0,66),(84,0,71),3.3,'bay')
cylinder('oil filler',(97,-17,73),(97,-17,77),2,'bay')
cylinder('filler cap',(97,-17,77),(97,-17,78),2.8,'brass')

for y,z,r in [(0,50,6),(0,69,4.2),(-21,57,4.8),(0,85,4.4)]:
    cylinder('pulley',(133,y,z),(135,y,z),r,'bay',20)
    cylinder('pulley hub',(135,y,z),(135.7,y,z),r*.43,'alloy')
    cylinder('pulley bolt',(135.7,y,z),(136.4,y,z),.9,'brass',6)
tube('accessory belt',[(136,-25.8,57),(136,-4.2,72.8),(136,4.2,70),
                       (136,5.8,50),(136,-3,44.8),(136,-25.8,57)],.65,'rubber')
tube('blower belt',[(134,-4.4,85),(134,-6,50),(134,6,50),(134,4.4,85),
                    (134,-4.4,85)],.7,'rubber',smooth=False)
cylinder('alternator',(127,-21,57),(133,-21,57),5.3,'alloy',16)
for x in (128,129.5,131):
    cylinder('alternator fin',(x,-21,57),(x+.4,-21,57),5.65,'alloy',16)
box('belt bracket',(129,-14,56),(2,21,2.5),'bay',.3)

box('radiator core',(157,0,55),(3,65,28),'rubber',.3)
for y in range(-31,32,2):
    box('radiator fin',(155.2,y,55),(.8,.5,26),'alloy',0)
for z in range(43,68,4):
    box('radiator tube',(154.7,0,z),(.7,64,.5),'bay',0)
box('radiator upper tank',(157,0,69),(6,71,5),'bay',1)
box('radiator lower tank',(157,0,39),(6,69,4),'bay',.7)
cylinder('radiator cap',(157,22,71.5),(157,22,73),2.5,'brass')
for side in (-1,1):
    box('radiator bracket',(158,side*37,57),(7,4,25),'bay',.4)
    cylinder('radiator bolt',(158,side*37,69.5),(158,side*37,70.5),1,'alloy',6)
ring = [(151,16*math.cos(a),55+16*math.sin(a)) for a in [i*math.tau/32 for i in range(33)]]
tube('fan shroud',ring,1.2,'bay',smooth=False)
cylinder('fan hub',(147,0,55),(152,0,55),3.4,'alloy')
for i in range(6):
    a = i*math.tau/6
    points = [(149,3,-2),(150,14,-3),(152,15,2),(150,4,3)]
    mesh_part('fan blade',[(x,y*math.cos(a)-z*math.sin(a),55+y*math.sin(a)+z*math.cos(a))
                           for x,y,z in points],[(0,1,2,3),(3,2,1,0)],'bay')
tube('upper coolant hose',[(157,29,69),(148,30,69),(140,21,71),(124,13,71)],1.8)
tube('lower coolant hose',[(157,-29,42),(145,-30,40),(135,-18,44)],1.6)
for p in [(154,29,69),(126,14,71)]:
    cylinder('hose clamp',(p[0]-.6,p[1],p[2]),(p[0]+.6,p[1],p[2]),2.05)

box('battery tray',(87,37,51),(20,24,2),'bay',.4)
box('battery case',(87,37,58),(17,21,13),'rubber',.8)
box('battery lid',(87,37,65),(18,22,2),'bay',.4)
for y in (31,37,43):
    cylinder('cell cap',(85,y,66),(85,y,66.8),1.1,'brass',8)
for y,key in [(29,'red'),(45,'bay')]:
    cylinder('battery terminal',(92,y,66),(92,y,68),1.3,key)
box('battery strap',(87,37,66.3),(2,23,.8),'alloy',.2)
tube('positive cable',[(92,29,68),(96,28,67),(98,34,60),(103,29,48)],.7,'red')
tube('earth lead',[(92,45,68),(95,48,61),(89,51,56)],.65)
box('fuse box',(88,-40,64),(13,14,8),'bay',.8)
box('fuse lid',(88,-40,68.3),(14,15,1),'rubber',.3)
tube('loom',[(76,-22,72),(82,-34,71),(97,-39,68),(133,-42,64),(151,-36,65)],.8)
cylinder('reservoir',(143,39,56),(143,39,66),4.8,'alloy',16)
cylinder('reservoir cap',(143,39,66),(143,39,67),3.3,'bay')
tube('overflow hose',[(143,39,63),(147,36,69),(156,24,73)],.45)
for side in (-1,1):
    box('hinge foot',(77,side*36,79),(9,7,2),'bay',.4)
    cylinder('hinge pin',(78,side*36-3,84),(78,side*36+3,84),1.4,'alloy')

panel = next(m for m in source['meshes'] if m['name']=='HighwaymanBonnetOuter')
points = [Vector(p) for p in panel['vertices']]
normals = [Vector(n) for n in panel['normals']]
underside = [p-n*.7 for p,n in zip(points,normals)]
mesh_part('bonnet inner skin',underside,[tuple(reversed(t)) for t in panel['triangles']],'bay',True)
edges = defaultdict(list)
for tri in panel['triangles']:
    for a,b in zip(tri,tri[1:]+tri[:1]):
        key = tuple(sorted((tuple(round(v,4) for v in points[a]),tuple(round(v,4) for v in points[b]))))
        edges[key].append((a,b))
for uses in edges.values():
    if len(uses)==1:
        a,b = uses[0]
        mesh_part('folded bonnet edge',[points[b],points[a],underside[a],underside[b]],[(0,1,2,3)],'bay',True)
for side in (-1,1):
    tube('bonnet stiffener',[(x,side*y,lid_height(x,side*y)-1.8)
                            for x,y in [(83,38),(103,32),(139,31),(161,37)]],1.0,'bay',True)
    box('hinge strap',(83,side*36,lid_height(83,side*36)-1.7),(10,4,1.2),'alloy',.3,
        rotation=(0,math.atan(.115),0),moving=True)
    for x in (83,93,145,161):
        y=side*39
        z=lid_height(x,y)-.8
        cylinder('bonnet inner rivet',(x,y,z),(x,y,z-.7),.8,'alloy',6,True)
tube('front bonnet brace',[(152,y,lid_height(152,y)-1.7) for y in (-42,0,42)],1,'bay',True)
cylinder('bonnet striker',(161,0,lid_height(161,0)-.7),
         (161,0,lid_height(161,0)-5),1.4,'alloy',12,True)
box('latch receiver',(166,0,68),(5,9,5),'bay',.8)

groups = {}
deps = bpy.context.evaluated_depsgraph_get()
for obj in parts:
    material = obj.data.materials[0].name
    moving = bool(obj['moving'])
    key = moving,material
    if key not in groups:
        groups[key] = dict(name=f'Highwayman{"BonnetInner" if moving else "Bay"}_{material}',
                          moving=moving, material=material, colour=COLORS[material],
                          vertices=[],normals=[],uv=[],triangles=[])
    record = groups[key]
    evaluated = obj.evaluated_get(deps)
    mesh = evaluated.to_mesh()
    mesh.calc_loop_triangles()
    rotation = obj.matrix_world.to_3x3().inverted().transposed()
    for triangle in mesh.loop_triangles:
        face = []
        for loop in triangle.loops:
            local = mesh.vertices[mesh.loops[loop].vertex_index].co
            point = obj.matrix_world @ local
            normal = (rotation @ mesh.corner_normals[loop].vector).normalized()
            #reuse a clean rust patch in the existing atlas; no new texture dependency
            axis = max(range(3),key=lambda a: abs(normal[a]))
            axes = [a for a in range(3) if a!=axis]
            u = .143 + (local[axes[0]]/70 % 1)*.015
            v = .375 + (local[axes[1]]/70 % 1)*.035
            face.append(len(record['vertices']))
            record['vertices'].append(list(point))
            record['normals'].append(list(normal))
            record['uv'].append((u,v))
        record['triangles'].append(face)
    evaluated.to_mesh_clear()
for record in groups.values():
    unique,remap = {},[]
    points,normals,uvs = [],[],[]
    for point,normal,uv in zip(record['vertices'],record['normals'],record['uv']):
        key=tuple(round(v,6) for v in (*point,*normal,*uv))
        if key not in unique:
            unique[key]=len(points)
            points.append(point)
            normals.append(normal)
            uvs.append(uv)
        remap.append(unique[key])
    record['vertices'],record['normals'],record['uv']=points,normals,uvs
    record['triangles']=[[remap[i] for i in t] for t in record['triangles']]
(WORK/'engine_geometry.json').write_text(json.dumps(list(groups.values())))
bpy.ops.wm.save_as_mainfile(filepath=str(WORK/'engine_bay.blend'))
print('ENGINE_GEOMETRY',sum(len(r['triangles']) for r in groups.values()),'triangles',len(groups),'materials')
