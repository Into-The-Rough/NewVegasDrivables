#!/usr/bin/env python3
"""Rig the vanilla quarry shovel and tracked base into one repairable machine."""
import copy
import hashlib
import json
import math
import os
import sys
from pathlib import Path

if os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

import numpy as np
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import connected_components
from pyffi.formats.nif import NifFormat as N
from build_vehicle_onebody import load, copy_vertex_data, set_bound, world_map, transform_point
from build_phys_proxy import convex_shape
from build_alien_craft import own_property

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'assets/work/bucket_loader'
OUT = ROOT / 'mod/meshes/drivables/bucket_loader'
GROUND = 69.77627563
MASS = 26000.0
PIVOTS = {'Body': np.zeros(3), 'LoaderCabinYaw': np.array([0., 0., 104.07627563]),
          'LoaderBoomPitch': np.array([187.2, 0., 141.17627563]),
          'LoaderBucketCurl': np.array([780.5, 0., 188.92627563])}
SHAPES = {}
NODES = {}
COLLISION = {}


def game(points):
    return np.asarray(points) * [-1., -1., 1.] + [0., 0., GROUND]


def node(name, parent=None, position=(0, 0, 0), rigid=False):
    obj = N.NiNode()
    obj.name = name.encode()
    obj.flags = 0xE | (0x10 if rigid else 0)
    obj.translation.x, obj.translation.y, obj.translation.z = map(float, position)
    if parent is not None:
        parent.add_child(obj)
    NODES[name] = obj
    return obj


def parts(shape):
    vertices = np.array([v.as_list() for v in shape.data.vertices])
    triangles = np.asarray(shape.data.get_triangles())
    _, welded = np.unique(vertices.round(2), axis=0, return_inverse=True)
    edges = welded[triangles[:, [0, 1, 1, 2, 2, 0]]].reshape(-1, 2)
    _, labels = connected_components(coo_matrix((np.ones(len(edges)), (edges[:, 0], edges[:, 1])),
                                    shape=(welded.max()+1,)*2), directed=False)
    return vertices, triangles, labels[welded][triangles[:, 0]]


def clone(prop):
    return own_property(prop)

def properties(source):
    return [clone(p) for p in source.properties]


def add_shape(name, parent, data, props):
    shape = N.NiTriShape()
    shape.name = name.encode()
    shape.flags = 0xE
    shape.data = data
    for prop in props:
        if isinstance(prop,N.BSShaderPPLightingProperty) and data.has_vertex_colors:
            prop.shader_flags_2.sf_2_vertex_colors=1
        shape.add_property(prop)
    parent.add_child(shape)
    SHAPES[name] = shape
    return shape


def source_piece(source, tris, name, parent, pivot):
    if len(tris) == 0:
        return
    indices = sorted(set(int(i) for tri in tris for i in tri))
    mapping = {old: new for new, old in enumerate(indices)}
    data = copy_vertex_data(source.data, indices, [tuple(mapping[int(i)] for i in tri) for tri in tris])
    for v in data.vertices:
        v.x, v.y, v.z = map(float, game(v.as_list()) - pivot)
    for array in (data.normals, data.tangents, data.bitangents):
        for v in array:
            v.x, v.y = -v.x, -v.y
    set_bound(data)
    return add_shape(name, parent, data, properties(source))


def mesh(name, parent, verts, faces, props, colour=(1., 1., 1., 1.), uvrect=(0.02, 0.02, 0.08, 0.08)):
    data = N.NiTriShapeData()
    #flat faces keep the authored plates and track grousers visibly square
    triangles = []
    vs, ns, uvs = [], [], []
    for face in faces:
        points = np.asarray([verts[i] for i in face])
        normal = np.cross(points[1]-points[0], points[2]-points[0])
        length = np.linalg.norm(normal)
        if length < 1e-7:
            continue
        normal /= length
        start = len(vs)
        vs.extend(points)
        ns.extend([normal]*len(face))
        x0, y0, x1, y1 = uvrect
        uvs.extend([(x0,y0),(x1,y0),(x1,y1),(x0,y1)][:len(face)])
        triangles.extend([(start, start+i, start+i+1) for i in range(1,len(face)-1)])
    data.num_vertices = len(vs)
    data.has_vertices = data.has_normals = data.has_vertex_colors = True
    data.vertices.update_size(); data.normals.update_size(); data.vertex_colors.update_size()
    data.num_uv_sets = 1; data.has_uv = True; data.uv_sets.update_size()
    for i, (v, n, uv) in enumerate(zip(vs, ns, uvs)):
        data.vertices[i].x,data.vertices[i].y,data.vertices[i].z = map(float,v)
        data.normals[i].x,data.normals[i].y,data.normals[i].z = map(float,n)
        data.uv_sets[0][i].u,data.uv_sets[0][i].v = uv
        c=data.vertex_colors[i]; c.r,c.g,c.b,c.a=colour
    data.num_triangles=len(triangles); data.num_triangle_points=3*len(triangles)
    data.has_triangles=True; data.triangles.update_size()
    for t, values in zip(data.triangles, triangles): t.v_1,t.v_2,t.v_3=values
    set_bound(data)
    return add_shape(name,parent,data,[clone(p) for p in props])


def boxpoints(lo, hi):
    return np.array([[x,y,z] for x in [lo[0],hi[0]] for y in [lo[1],hi[1]] for z in [lo[2],hi[2]]],dtype=float)


BOX_FACES = [(0,1,3,2),(4,6,7,5),(0,4,5,1),(2,3,7,6),(0,2,6,4),(1,5,7,3)]


def box(name,parent,lo,hi,props,colour=(1.,1.,1.,1.),pivot=None):
    verts=boxpoints(lo,hi)
    if pivot is not None: verts-=pivot
    return mesh(name,parent,verts,BOX_FACES,props,colour)


def collider(target, pieces, pivot, mass, keyframed=False):
    shape=N.bhkListShape(); shape.material.material=5
    local=[]
    for name,points in pieces:
        points=np.asarray(points)-pivot
        child,_,_=convex_shape(points,5)
        shape.add_shape(child)
        local.append({'part':name,'vertices':points.tolist()})
    body=N.bhkRigidBody()
    body.shape=shape
    body.havok_col_filter.layer=35
    body.havok_col_filter_copy.layer=35
    if keyframed:
        body.havok_col_filter.flags_and_part_number=0x40
        body.havok_col_filter_copy.flags_and_part_number=0x40
    body.motion_system=4 if keyframed else 3
    body.quality_type=6 if keyframed else 5
    body.mass=mass
    body.friction=0.85
    body.restitution=0.02
    body.linear_damping=0
    body.angular_damping=.05
    body.max_linear_velocity=200
    body.max_angular_velocity=6
    body.penetration_depth=.05
    body.deactivator_type=0
    body.solver_deactivation=0
    points=np.concatenate([np.asarray(p['vertices']) for p in local])/7
    extent=points.max(0)-points.min(0)
    center=(points.max(0)+points.min(0))/2
    body.center.x,body.center.y,body.center.z=map(float,center)
    body.inertia.m_11=float(mass*(extent[1]**2+extent[2]**2)/12)
    body.inertia.m_22=float(mass*(extent[0]**2+extent[2]**2)/12)
    body.inertia.m_33=float(mass*(extent[0]**2+extent[1]**2)/12)
    collision=N.bhkCollisionObject()
    collision.flags=0x21 if keyframed else 1
    collision.target=target
    collision.body=body
    target.collision_object=collision
    COLLISION[target.name.decode()]={'motion':int(body.motion_system),'flags':int(collision.flags),'pieces':local}


def source_shapes(path):
    return [b for b in load(path).roots[0].tree() if isinstance(b,(N.NiTriShape,N.NiTriStrips))]


def build_cabin(source):
    for index,shape in enumerate(source):
        vertices, triangles, ids=parts(shape)
        groups={name:[] for name in PIVOTS if name!='Body'}
        for part in sorted(set(ids)):
            selected=triangles[ids==part]
            if index==0:
                if part in (2,3,4,11,12,87,92):
                    continue
                name='LoaderBucketCurl' if part in (0,8,9,10,13,14) else \
                     'LoaderBoomPitch' if part<=72 and part not in (69,70) else 'LoaderCabinYaw'
            else:
                name='LoaderBoomPitch' if part<=36 else 'LoaderCabinYaw'
            groups[name].extend(selected)
        for name,tris in groups.items():
            source_piece(shape,tris,f'{name}Native{index}',NODES[name],PIVOTS[name])
    #the front door retains its lower steel panel; the original full-height opaque
    #quad and baked side-window island are replaced with separate glass geometry
    frame=properties(source[0])
    cp=PIVOTS['LoaderCabinYaw']; cabin=NODES['LoaderCabinYaw']
    box('CabinFrontLower',cabin,(142.8,-132.9,139),(144.5,-35.2,215),frame,pivot=cp)
    #a small enclosed operator station sits alongside the central winch machinery
    for name,lo,hi,col in [
        ('CabinFloor',(8,-140,130),(140,-30,135),(.48,.48,.46,1)),
        ('CabinInnerBulkhead',(4,-140,135),(9,-30,310),(.55,.53,.46,1)),
        ('CabinInnerCeiling',(8,-140,309),(140,-30,313),(.43,.42,.37,1)),
        ('CabinWinchPartition',(8,-32,135),(140,-28,310),(.46,.45,.38,1)),
        ('CabinInnerSideLower',(9,-139,135),(140,-136,253),(.48,.47,.40,1)),
        ('CabinInnerSideUpper',(9,-139,298),(140,-136,309),(.48,.47,.40,1)),
        ('CabinInnerSideRear',(9,-139,253),(40,-136,298),(.48,.47,.40,1)),
        ('CabinInnerSideFront',(114,-139,253),(140,-136,298),(.48,.47,.40,1)),
        ('SeatPedestal',(67,-104,135),(95,-73,169),(.25,.25,.24,1)),
        ('SeatCushion',(65,-111,169),(107,-65,178),(.18,.20,.17,1)),
        ('SeatBack',(61,-112,175),(69,-64,230),(.18,.20,.17,1)),
        ('SeatArmL',(69,-119,190),(108,-113,197),(.22,.22,.20,1)),
        ('SeatArmR',(69,-63,190),(108,-57,197),(.22,.22,.20,1)),
        ('ControlPedestal',(118,-127,135),(139,-45,198),(.30,.32,.29,1)),
        ('ControlPanel',(112,-127,198),(139,-45,204),(.12,.15,.13,1)),
        ('LeftLever',(119,-119,204),(122,-116,226),(.2,.2,.18,1)),
        ('RightLever',(119,-57,204),(122,-54,226),(.2,.2,.18,1)),
        ('LeftLeverGrip',(117,-121,225),(124,-114,232),(.10,.11,.09,1)),
        ('RightLeverGrip',(117,-59,225),(124,-52,232),(.10,.11,.09,1)),
        ('LeftPedal',(106,-112,142),(116,-96,147),(.25,.25,.24,1)),
        ('RightPedal',(106,-81,142),(116,-65,147),(.25,.25,.24,1)),
    ]:box(name,cabin,lo,hi,frame,col,cp)
    for i in range(3):
        box(f'ReactorGauge{i}',cabin,(130,-105+i*17,204.1),(137,-94+i*17,204.8),frame,(.15,.65,.30,1),cp)
    glass_source=source_shapes(ROOT/'mod/meshes/drivables/corvega/corvega_onebody.nif')
    glass=next(s for s in glass_source if b'Glass' in s.name)
    gp=properties(glass)
    for prop in gp:
        if isinstance(prop,N.NiMaterialProperty):prop.alpha=.38
        if isinstance(prop,N.NiAlphaProperty):prop.flags=4333;prop.threshold=0
        if isinstance(prop,N.BSShaderPPLightingProperty):
            prop.shader_flags.sf_alpha_texture=1
            prop.shader_flags_2.sf_2_z_buffer_write=0
            prop.texture_set.textures[0]=b'textures\\drivables\\highwayman_glass_clean_d.dds'
            prop.texture_set.textures[1]=b'textures\\drivables\\highwayman_glass_clean_n.dds'
            prop.texture_set.textures[5]=b'textures\\drivables\\highwayman_glass_clean_m.dds'
    front=[(144.4,-132.9,217),(144.4,-35.2,217),(144.4,-35.2,306.3),(144.4,-132.9,306.3)]
    side=[(43.5,-145.7,254.4),(111,-145.7,254.4),(111,-145.7,296),(43.5,-145.7,296)]
    mesh('BucketLoaderGlassFront',cabin,np.array(front)-cp,[(0,1,2,3)],gp,uvrect=(.1,.1,.9,.9))
    mesh('BucketLoaderGlassSide',cabin,np.array(side)-cp,[(3,2,1,0)],gp,uvrect=(.1,.1,.9,.9))
    lower=[(142.8,-132.9,139),(142.8,-35.2,139),(142.8,-35.2,215),(142.8,-132.9,215)]
    verts,faces=[],[]
    for opening,edge in [
        ([(140,-136,135),(140,-32,135),(140,-32,215),(140,-136,215)],lower),
        ([(140,-136,215),(140,-32,215),(140,-32,309),(140,-136,309)],front),
        ([(40,-136,253),(114,-136,253),(114,-136,298),(40,-136,298)],side),
    ]:
        start=len(verts)
        verts.extend(opening+edge)
        for i in range(4):
            j=(i+1)%4
            faces.append((start+i,start+4+i,start+4+j,start+j))
    mesh('CabinWindowReveals',cabin,np.array(verts)-cp,faces,frame,(.48,.47,.40,1))
    node('DriverSeat',cabin,np.array((86,-88,128))-cp)
    node('DriverPelvis',cabin,np.array((86,-88,184))-cp)
    node('DriverView',cabin,np.array((108,-88,263))-cp)


def build_tracks(source,root):
    frame=properties(source[0])
    wheel_centres=[(290.17,45.97),(222.1,16.42),(155.3,16.42),(85.85,16.42),
                   (16.4,16.42),(-50.4,16.42),(-118.47,45.97)]
    wheels={}
    for side,y in [('L',173.63),('R',-173.63)]:
        for i,(x,z) in enumerate(wheel_centres,1):
            wheels[(side,i)]=(node(f'TrkWhl{side}{i:02d}',root,(x,y,z)),np.array([x,y,z]))
    for index,shape in enumerate(source):
        vertices,triangles,ids=parts(shape)
        main=[];groups={key:[] for key in wheels}
        for part in sorted(set(ids)):
            ts=triangles[ids==part];points=game(vertices[np.unique(ts)])
            if index==0 and part in (0,1):continue
            if index==1 and part not in (22,23,58,59):
                center=points.mean(0);side='L' if center[1]>0 else 'R'
                i=min(range(1,8),key=lambda j:abs(center[0]-wheel_centres[j-1][0]))
                groups[(side,i)].extend(ts)
            else:main.extend(ts)
        source_piece(shape,main,f'TrackedChassisNative{index}',NODES['Body'],np.zeros(3))
        for key,tris in groups.items():
            if tris:source_piece(shape,tris,f'TrkWhl{key[0]}{key[1]:02d}',*wheels[key])
    #uniform links follow the native belt envelope; nodes match Tracks.cpp's loop
    #ordering (bottom moves aft), so differential steering animates each side
    rear,front,radius,zc=-118.47,290.17,41.47,45.97
    straight=front-rear; perimeter=2*straight+2*math.pi*radius; pitch=perimeter/56
    def path(s):
        if s<straight:return np.array([rear+s,0,zc+radius]),0.
        s-=straight
        if s<math.pi*radius:
            a=math.pi/2-s/radius
            return np.array([front+radius*math.cos(a),0,zc+radius*math.sin(a)]),a-math.pi/2
        s-=math.pi*radius
        if s<straight:return np.array([front-s,0,zc-radius]),-math.pi
        s-=straight;a=-math.pi/2-s/radius
        return np.array([rear+radius*math.cos(a),0,zc+radius*math.sin(a)]),a-math.pi/2
    for side,y in [('L',173.63),('R',-173.63)]:
        for i in range(56):
            pos,ang=path(i*pitch);pos[1]=y
            link=node(f'Trk{side}{i:02d}',root,pos)
            c,s=math.cos(ang),math.sin(ang)
            #nif stores row-vector matrices; local +x follows the belt tangent
            link.rotation.m_11=c;link.rotation.m_13=s
            link.rotation.m_31=-s;link.rotation.m_33=c
            box(f'Tread{side}{i:02d}',link,(-pitch*.485,-38.1,-2.5),(pitch*.485,38.1,2.5),frame,(.5,.48,.43,1))
            box(f'Grouser{side}{i:02d}',link,(-2.6,-38.1,2.5),(2.6,38.1,4.5),frame,(.55,.52,.46,1))
    return pitch


def chassis_pieces(floor):
    return [('left track',boxpoints((-161,135,floor),(333,211,91))),
            ('right track',boxpoints((-161,-211,floor),(333,-135,91))),
            ('crossmember',boxpoints((-120,-135,42),(168,135,76)))]


def build_collision(root):
    #match the other tracked hulls: suspension carries the tracks, not a dragging floor
    collider(root,chassis_pieces(12),np.zeros(3),MASS)
    #the rotating operator compartment is hollow; no convex hull crosses its view
    cp=PIVOTS['LoaderCabinYaw']
    cabin=[('deck',boxpoints((-264,-197,115),(148,197,132))),
           ('reactor',boxpoints((-247,-138,132),(5,138,355))),
           ('roof',boxpoints((-130,-143,312),(141,143,385))),
           ('left side',boxpoints((5,137,132),(141,144,312))),
           ('operator lower side',boxpoints((5,-145,132),(141,-137,252))),
           ('operator upper side',boxpoints((5,-145,298),(141,-137,312))),
           ('operator rear pillar',boxpoints((5,-145,252),(40,-137,298))),
           ('operator front pillar',boxpoints((114,-145,252),(141,-137,298))),
           ('front lower',boxpoints((137,-137,132),(146,-32,214))),
           ('front upper',boxpoints((137,-137,308),(146,-32,320))),
           ('front pillar left',boxpoints((137,-35,214),(146,-28,308))),
           ('front pillar right',boxpoints((137,-143,214),(146,-133,308)))]
    collider(NODES['LoaderCabinYaw'],cabin,cp,12000,True)
    #two slim beams leave air around the cable shovel's long moving superstructure
    boom=[]
    for name,src0,src1,width in [('boom',(-186,0,70),(-858,0,542),36),
                               ('dipper',(-461,0,533),(-852,0,129),18)]:
        a,b=game(src0),game(src1);direction=(b-a)/np.linalg.norm(b-a)
        side=np.array([0,1,0]);normal=np.cross(direction,side)
        pts=np.array([p+sy*side*width+sn*normal*14 for p in [a,b] for sy in [-1,1] for sn in [-1,1]])
        boom.append((name,pts))
    collider(NODES['LoaderBoomPitch'],boom,PIVOTS['LoaderBoomPitch'],3500,True)
    #four thin convex panels retain the real cavity: no shape spans its opening
    floor=np.array([[x,y,z] for x,z in [(722,49),(957,12),(957,20),(722,57)] for y in [-61,61]])
    back=np.array([[x,y,z] for x,z in [(714,49),(729,49),(786,179),(774,181)] for y in [-61,61]])
    sides=[]
    for side in [-1,1]:
        sides.append((f'side {side}',np.array([[x,y,z] for x,z in [(725,53),(954,17),(868,116),(784,176)]
                          for y in sorted([side*58,side*65]) ])))
    collider(NODES['LoaderBucketCurl'],[('floor',floor),('back',back),*sides],PIVOTS['LoaderBucketCurl'],2200,True)


def build_cables(source):
    cp=PIVOTS['LoaderCabinYaw'];bp=PIVOTS['LoaderBoomPitch'];kp=PIVOTS['LoaderBucketCurl']
    anchor_specs=[('LiftL',(176,-12,417),(889,-12,650),'LoaderBoomPitch'),
                  ('LiftR',(176,12,417),(889,12,650),'LoaderBoomPitch'),
                  ('HoistL',(906,-13,620),(898,-13,223),'LoaderBucketCurl'),
                  ('HoistR',(906,13,620),(898,13,223),'LoaderBucketCurl'),
                  ('Crowd',(61,0,303),(750,0,175),'LoaderBucketCurl')]
    result=[]
    for name,start,end,end_parent in anchor_specs:
        start_parent='LoaderBoomPitch' if name.startswith('Hoist') else 'LoaderCabinYaw'
        start_pivot=PIVOTS[start_parent];end_pivot=PIVOTS[end_parent]
        a=node(f'LoaderCable{name}Start',NODES[start_parent],np.array(start)-start_pivot)
        b=node(f'LoaderCable{name}End',NODES[end_parent],np.array(end)-end_pivot)
        cable=node(f'LoaderCable{name}',NODES['LoaderCabinYaw'],np.array(start)-cp)
        delta=np.array(end)-start;length=np.linalg.norm(delta);axis=delta/length
        up=np.array([0.,1.,0.]);side=np.cross(axis,up);side/=np.linalg.norm(side);up=np.cross(side,axis)
        #unit-length +x cable, width baked proportional to rest length; runtime
        #uniform scale reaches the end marker without changing the start point
        rotation=np.array([axis,up,side])
        for i in range(3):
            for j in range(3):setattr(cable.rotation,f'm_{i+1}{j+1}',float(rotation[i,j]))
        cable.scale=float(length)
        box(f'Cable{name}Steel',cable,(0,-1.6/length,-1.6/length),(1,1.6/length,1.6/length),properties(source[0]),(.12,.12,.11,1))
        result.append({'name':f'LoaderCable{name}','start':a.name.decode(),'end':b.name.decode(),'rest_length':float(length)})
    return result


def bound(root):
    w=world_map(root)
    points=np.concatenate([np.array([transform_point(w[id(s)],v) for v in s.data.vertices])
                           for s in root.tree() if isinstance(s,N.NiTriShape)])
    low,high=points.min(0),points.max(0)
    extra=N.BSBound();extra.name=b'BBX'
    center=(low+high)/2;half=(high-low)/2
    extra.center.x,extra.center.y,extra.center.z=float(-center[1]),float(center[0]),float(center[2])
    extra.dimensions.x,extra.dimensions.y,extra.dimensions.z=float(half[1]),float(half[0]),float(half[2])
    root.add_extra_data(extra)
    return low.tolist(),high.tolist()


def save(data,path):
    with path.open('wb') as stream:data.write(stream)


def travel_collision(data,root):
    body=root.collision_object.body
    template=N.BSFadeNode();template.name=b'bucket_loader_hull_work';template.flags=0xE
    flags=N.BSXFlags();flags.name=b'BSX';flags.integer_data=2;template.add_extra_data(flags)
    collider(template,chassis_pieces(12),np.zeros(3),MASS)
    data.roots=[template]
    save(data,OUT/'bucket_loader_hull_work.nif')
    pieces=chassis_pieces(12)
    for name in ('LoaderCabinYaw','LoaderBoomPitch','LoaderBucketCurl'):
        pieces.extend((p['part'],np.array(p['vertices'])+PIVOTS[name]) for p in COLLISION[name]['pieces'])
    template.name=b'bucket_loader_hull_travel'
    collider(template,pieces,np.zeros(3),MASS)
    #setshape preserves chassis mass properties at runtime; author the same centre and inertia here
    body.shape=template.collision_object.body.shape
    template.collision_object.body.center=body.center
    template.collision_object.body.inertia=body.inertia
    save(data,OUT/'bucket_loader_hull_travel.nif')
    data.roots=[root]
    COLLISION[root.name.decode()]['pieces']=copy.deepcopy(COLLISION['bucket_loader_hull_travel']['pieces'])


def wreck(data):
    wreck=load(OUT/'bucket_loader_onebody.nif');root=wreck.roots[0];root.name=b'bucket_loader_hulk'
    nodes={b.name.decode():b for b in root.tree() if isinstance(b,N.NiNode)}
    #the collapsed boom rests nose-first; shattered glass never survives the wreck
    angle=.14;c,s=math.cos(angle),math.sin(angle)
    arm=nodes['LoaderBoomPitch'];arm.rotation.m_11=c;arm.rotation.m_13=-s
    arm.rotation.m_31=s;arm.rotation.m_33=c
    for b in list(root.tree()):
        if isinstance(b,N.NiAVObject) and b is not root:b.collision_object=None
        if isinstance(b,N.NiTriShape):
            if b.name.startswith(b'BucketLoaderGlass'):b.flags|=1
            if not b.data.has_vertex_colors:
                b.data.has_vertex_colors=True;b.data.vertex_colors.update_size()
                for v in b.data.vertex_colors:v.r=v.g=v.b=v.a=1
            for v in b.data.vertex_colors:v.r*=.25;v.g*=.24;v.b*=.22
            for prop in b.properties:
                if isinstance(prop,N.BSShaderPPLightingProperty):prop.shader_flags_2.sf_2_vertex_colors=1
    #wreck collision includes the collapsed envelope, retaining the hollow bucket
    root.collision_object=None
    shape_points=[]
    w=world_map(root)
    for name in ('LoaderCabinYaw','LoaderBoomPitch','LoaderBucketCurl'):
        rot,trans,scale=w[id(nodes[name])]
        for p in COLLISION[name]['pieces']:
            shape_points.append((p['part'],np.array(p['vertices'])@np.array(rot).T*scale+trans))
    shape_points.extend(chassis_pieces(0))
    collider(root,shape_points,np.zeros(3),MASS)
    save(wreck,OUT/'bucket_loader_hulk.nif')


def main():
    OUT.mkdir(parents=True,exist_ok=True)
    upper=source_shapes(WORK/'source/bucketloadercabin01.nif')
    lower=source_shapes(WORK/'source/bucketloaderbase01.nif')
    data=load(WORK/'source/bucketloadercabin01.nif')
    root=N.BSFadeNode();root.name=b'bucket_loader';root.flags=0xE;data.roots=[root]
    flags=N.BSXFlags();flags.name=b'BSX';flags.integer_data=202;root.add_extra_data(flags)
    bip=node('Bip01',root);base=node('Base',bip);control=node('RotControl',base)
    node('Body',control)
    node('BucketLoaderRigv1',control)
    cabin=node('LoaderCabinYaw',control,PIVOTS['LoaderCabinYaw'],True)
    boom=node('LoaderBoomPitch',cabin,PIVOTS['LoaderBoomPitch']-PIVOTS['LoaderCabinYaw'],True)
    node('LoaderBucketCurl',boom,PIVOTS['LoaderBucketCurl']-PIVOTS['LoaderBoomPitch'],True)
    for side,y in [('L',173.63),('R',-173.63)]:
        steer=node(f'SteerF{side}',control,(222.1,y,16.42))
        node(f'WheelF{side}',steer)
        node(f'WheelR{side}',control,(-50.4,y,16.42))
        node(f'TireDustF{side}',control,(222.1,y,3))
        node(f'TireDustR{side}',control,(-50.4,y,3))
    node('EngineSmoke',cabin,np.array((-191,0,378))-PIVOTS['LoaderCabinYaw'])
    build_cabin(upper)
    pitch=build_tracks(lower,control)
    cables=build_cables(upper)
    build_collision(root)
    bounds=bound(root)
    travel_collision(data,root)
    save(data,OUT/'bucket_loader_onebody.nif')
    save(data,OUT/'bucket_loader.nif')
    skeleton=load(OUT/'bucket_loader_onebody.nif')
    for b in list(skeleton.roots[0].tree()):
        if isinstance(b,N.NiNode):
            for ch in list(b.children):
                if isinstance(ch,N.NiGeometry):b.remove_child(ch)
    save(skeleton,OUT/'skeleton.nif')
    report={'source_transform':{'rotation_degrees_z':180,'translation':[0,0,GROUND]},
            'source_sha256':{p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted((WORK/'source').glob('*.nif'))},
            'mass':MASS,'bounds':bounds,'pivots':{k:v.tolist() for k,v in PIVOTS.items()},
            'driver_seat':[86,-88,128],'driver_view':[108,-88,263],
            'track_links_per_side':56,'track_wheels_per_side':7,'track_pitch':pitch,
            'glass':['BucketLoaderGlassFront','BucketLoaderGlassSide'],'cables':cables,
            'render_triangles':sum(s.data.num_triangles for s in SHAPES.values()),'collision':copy.deepcopy(COLLISION)}
    wreck(data)
    (WORK/'build_report.json').write_text(json.dumps(report,indent=2)+'\n')
    print(f'bucket loader: {report["render_triangles"]} triangles, 112 moving links, 14 running wheels, 4 bodies')


if __name__=='__main__':main()
