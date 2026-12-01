"""Author the salvage race kit in Blender and export evaluated triangle geometry."""
import json
import math
from pathlib import Path

import bpy
from mathutils import Vector


ROOT = Path('D:/plugins/DrivablesNVSE')
OUT = ROOT / 'assets/work/race-salvage'
SOURCE = ROOT / 'assets/source/race-salvage'
objects = []


def part(obj, name, tile, bevel=0):
    obj.name = name
    obj['tile'] = tile
    if bevel:
        mod = obj.modifiers.new('rolled edges', 'BEVEL')
        mod.width, mod.segments = bevel, 1
    objects.append(obj)
    return obj


def box(name, centre, size, tile=1, bevel=.8):
    bpy.ops.mesh.primitive_cube_add(size=1, location=centre)
    obj = bpy.context.object
    obj.scale = size
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    return part(obj, name, tile, bevel)


def cylinder(name, centre, radius, length, tile=3, axis=(0,0,1), sides=8):
    bpy.ops.mesh.primitive_cylinder_add(vertices=sides, radius=radius, depth=length, location=centre)
    obj = bpy.context.object
    obj.rotation_euler = Vector(axis).to_track_quat('Z', 'Y').to_euler()
    return part(obj, name, tile)


def bar(name, start, end, width, tile=1):
    a, b = Vector(start), Vector(end)
    obj = box(name, (a+b)/2, (width, width, (b-a).length), tile, .5)
    obj.rotation_euler = (b-a).to_track_quat('Z','Y').to_euler()
    return obj


def plate(name, outline, y, thickness, tile):
    count = len(outline)
    verts = [(x,y-thickness/2,z) for x,z in outline] + [(x,y+thickness/2,z) for x,z in outline]
    faces = [tuple(range(count-1,-1,-1)), tuple(range(count,count*2))]
    faces += [(i,(i+1)%count,(i+1)%count+count,i+count) for i in range(count)]
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(verts, [], faces)
    mesh.update()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    #authoring outlines may be clockwise; recalculate a closed solid before exporting.
    import bmesh
    bm = bmesh.new(); bm.from_mesh(mesh)
    bmesh.ops.recalc_face_normals(bm, faces=list(bm.faces))
    bm.to_mesh(mesh); bm.free()
    return part(obj,name,tile)


def bolt(x,y,z,radius=2.6):
    cylinder('hex bolt', (x,y,z), radius, 2, 3, (0,1,0), 6)


def lamp(x,y,z,scale=1):
    cylinder('lamp base', (x,y,z-22*scale), 14*scale, 5*scale, 1)
    cylinder('lamp crown', (x,y,z+22*scale), 12*scale, 5*scale, 1)
    bpy.ops.mesh.primitive_uv_sphere_add(segments=12, ring_count=8, radius=1, location=(x,y,z))
    obj = bpy.context.object
    obj.scale = (9.5*scale,9.5*scale,20*scale)
    part(obj,'glass lamp',4)
    for angle in range(0,360,90):
        a = math.radians(angle)
        cylinder('lamp guard', (x+11*math.cos(a)*scale,y+11*math.sin(a)*scale,z), 1.2*scale, 40*scale,1,sides=6)
    for dz in (-12,12):
        bpy.ops.mesh.primitive_torus_add(major_segments=12,minor_segments=4,major_radius=12*scale,
            minor_radius=1.2*scale,location=(x,y,z+dz*scale))
        part(bpy.context.object,'lamp cage ring',1)


def pylon(x,side,height=500,compact=False):
    width = 34 if compact else 76
    depth = 24 if compact else 34
    foot = 48 if compact else 108
    box('steel foundation', (x,0,8), (foot,76,16),1,2)
    box('bolted shoe', (x,0,23), (foot-10,62,14),3,2)
    plate('ochre fascia', [(x-width/2,30),(x+width/2,30),(x+width/2,height-24),(x+width/2-17,height),(x-width/2,height)],0,depth,0)
    for dx in (-width/2,width/2):
        box('steel edge channel', (x+dx,0,(height+30)/2), (5,depth+6,height-30),1,.7)
    for z in (54,height*.43,height-.065*height):
        box('bolted strap',(x,0,z),(width+12,depth+10,13),1,.8)
        for dx in (-width*.36,width*.36):
            for front in (-1,1):bolt(x+dx,front*(depth/2+6),z,1.8 if compact else 2.6)
    for dx in (-foot*.34,foot*.34):
        for y in (-25,25):
            cylinder('anchor bolt',(x+dx,y,32),2.5,5,3,sides=6)
    bar('rear brace',(x,26,32),(x,depth/2+5,height*.43),7 if compact else 10)
    if not compact:
        for front in (-1,1):
            for row,z in enumerate((height*.76,height*.60,height*.44)):
                half=width*.38
                outline=[(x-half,z+12),(x,z-15),(x+half,z+12),(x+half,z-5),(x,z-32),(x-half,z-5)]
                plate('painted chevron',outline,front*(depth/2+.65),.55,2 if row==1 else 1)
        for z in (height*.80,height*.32):
            for front in (-1,1):
                lamp(x+side*(width/2+14),front*20,z,.85)


def lettering(text,y,z,max_width,height,back=False):
    curve = bpy.data.curves.new('finish lettering','FONT')
    curve.body,curve.align_x,curve.align_y = text,'CENTER','CENTER'
    font = Path('C:/Windows/Fonts/arialbd.ttf')
    if font.exists():curve.font=bpy.data.fonts.load(str(font))
    curve.size,curve.extrude,curve.resolution_u = height,.15,2
    curve.space_character = 1.25
    obj=bpy.data.objects.new('finish lettering',curve)
    bpy.context.collection.objects.link(obj)
    obj.location=(0,y,z)
    obj.rotation_euler=(math.pi/2,0,math.pi if back else 0)
    bpy.context.view_layer.update()
    ratio=min(max_width/obj.dimensions.x,height/obj.dimensions.y)
    obj.scale=(ratio,ratio,ratio)
    bpy.context.view_layer.objects.active=obj
    bpy.ops.object.select_all(action='DESELECT')
    obj.select_set(True)
    bpy.ops.object.convert(target='MESH')
    part(bpy.context.object,'stencilled finish',1)


def gate(half,finish=False,compact=False):
    height=364 if compact else 500
    offset=28 if compact else 66
    for side in (-1,1):pylon(side*(half+offset),side,height,compact)
    if not finish:return
    bottom=275 if compact else 400
    centre=(bottom+height)/2
    depth=24 if compact else 36
    span=2*(half+offset)+ (34 if compact else 76)
    box('finish beam',(0,0,centre),(span,depth,height-bottom),0,2)
    box('top flange',(0,0,height),(span+6,depth+12,6),1,1)
    box('bottom flange',(0,0,bottom),(span+6,depth+12,6),1,1)
    for side in (-1,1):
        if not compact:
            plate('outer gusset',[(side*(half+offset),bottom),(side*(half+offset),bottom-40),
                (side*(half+offset+60),bottom)],0,8,1)
        lamp(side*(half+offset),0,height+29,.8)
    for front in (-1,1):
        y=front*(depth/2+1)
        box('ivory finish sign',(0,y,centre),(span-50,1,height-bottom-14),2,.3)
        square=(height-bottom-18)/3
        for side in (-1,1):
            for col in range(4):
                for row in range(3):
                    if (row+col)%2:
                        x=side*((span-65)/2-(col+.5)*square)
                        box('checker enamel',(x,y+front*.7,bottom+9+(row+.5)*square),(square,.5,square),1,0)
        lettering('FINISH',y+front*1.2,centre,span*.46,(height-bottom)*.68,front==1)
        for x in (-span/2+9,-span*.26,span*.26,span/2-9):
            box('beam splice',(x,y+front*1.7,centre),(7,3,height-bottom+5),1,.4)
            for z in (bottom+12,height-12):bolt(x,y+front*4,z,2)


def export_meshes(native=False):
    depsgraph=bpy.context.evaluated_depsgraph_get()
    groups={False:dict(vertices=[],normals=[],uv=[],faces=[]),True:dict(vertices=[],normals=[],uv=[],faces=[])}
    for index,obj in enumerate(objects):
        evaluated=obj.evaluated_get(depsgraph)
        mesh=evaluated.to_mesh()
        mesh.calc_loop_triangles()
        transform=obj.matrix_world
        normal_matrix=transform.to_3x3().inverted().transposed()
        tile=obj['tile']; group=groups[tile==4]
        for triangle in mesh.loop_triangles:
            vs=[transform @ mesh.vertices[i].co for i in triangle.vertices]
            n=(vs[1]-vs[0]).cross(vs[2]-vs[0]).normalized()
            localnormal=triangle.normal
            axes=[a for a in range(3) if a!=max(range(3),key=lambda a:abs(localnormal[a]))]
            if obj.type=='MESH':
                localcoords=[v.co for v in mesh.vertices]
                mins=[min(v[a] for v in localcoords) for a in axes]
                extent=max(max(v[a] for v in localcoords)-mins[i] for i,a in enumerate(axes))
            extent=max(extent,1)
            start=len(group['vertices'])
            for vertex,world in zip(triangle.vertices,vs):
                local=mesh.vertices[vertex].co
                norm=normal_matrix @ mesh.vertices[vertex].normal if tile==4 else n.copy()
                norm.normalize()
                if native:
                    world=Vector((-world.y,world.x+.497757,-7.423004+world.z))
                    norm=Vector((-norm.y,norm.x,norm.z))
                group['vertices'].append(list(world))
                group['normals'].append(list(norm))
                if tile==4:uv=[.5,.5]
                else:
                    #each face samples one atlas quadrant with an inset to isolate its mip border.
                    coords=[(local[a]-mins[i])/extent for i,a in enumerate(axes)]
                    column=tile%2;row=tile//2
                    uv=[column*.5+.018+coords[0]*.464,row*.5+.018+coords[1]*.464]
                group['uv'].append(uv)
            group['faces'].append([start,start+1,start+2])
        evaluated.to_mesh_clear()
    return [dict(glow=glow,**data) for glow,data in groups.items() if data['vertices']]


def main():
    OUT.mkdir(parents=True,exist_ok=True)
    variants=[('gate_900',900,False,False),('gate_400',400,False,False),('gate_440',440,False,False),
        ('finish_900',900,True,False),('finish_440',440,True,False),('finish_copy',300/1.1,True,True)]
    output=[]
    for name,half,finish,compact in variants:
        bpy.ops.wm.read_factory_settings(use_empty=True)
        objects.clear()
        gate(half,finish,compact)
        bpy.context.view_layer.update()
        data=export_meshes(compact)
        output.append(dict(name=name,half_width=half,finish=finish,native=compact,meshes=data))
        #keep an editable scene for each fitted assembly, including its construction parts.
        bpy.ops.wm.save_as_mainfile(filepath=str(OUT/(name+'.blend')))
        print(name,sum(len(m['faces']) for m in data),'triangles',flush=True)
    (OUT/'geometry.json').write_text(json.dumps(output,separators=(',',':')))


if __name__=='__main__':main()
