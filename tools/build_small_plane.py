"""Convert the vanilla small plane with Vertibird propellers and an articulated rig."""
import io
import json
import math
import time
from pathlib import Path

if not hasattr(time, 'clock'):
    time.clock = time.perf_counter
from pyffi.formats.nif import NifFormat as N
import numpy as np
from scipy.spatial import ConvexHull
from bsa_archive import BSAReader
from build_vertibird_onebody import load, find, make_node
from build_boat02 import private_shader, box
from build_phys_proxy import convex_shape
from add_vehicle_headlamp_lenses import build_disc, build_glow_disc

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'mod/meshes/drivables/smallplane'
BSA = Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Meshes.bsa')
LIFT = 22.0
MASS = 1800.0
GEAR = [(244, -2, 116), (25, 151.8, 92), (25, -150.4, 92)]
WHEELS = [(264.36, -1.79, 22.23), (29.36, 152.19, 21.86), (29.36, -150.35, 21.86)]


def donor(archive, path):
    data = N.Data()
    data.read(io.BytesIO(archive.extract(path)))
    return data


def subset(source, triangles, name, transform=None, offset=(0, 0, 0), basis=None):
    ids = sorted({i for tri in triangles for i in tri})
    index = {v: i for i, v in enumerate(ids)}
    shape = N.NiTriShape()
    shape.name = name.encode()
    shape.flags = 14
    shape.scale = 1
    shape.rotation.set_identity()
    data = shape.data = N.NiTriShapeData()
    data.num_vertices = len(ids)
    data.has_vertices = True
    data.vertices.update_size()
    for v, i in zip(data.vertices, ids):
        p = source.data.vertices[i]
        if transform is not None:
            p = p * transform
        point = np.array([-p.y, p.x, p.z+LIFT])-offset
        if basis is not None: point = point @ basis.T
        v.x, v.y, v.z = map(float, point)
    data.set_triangles([tuple(index[i] for i in tri) for tri in triangles])
    data.has_normals = bool(source.data.has_normals)
    data.normals.update_size()
    for n, i in zip(data.normals, ids):
        normal = source.data.normals[i]
        if transform is not None:
            normal = normal * transform.get_matrix_33()
            normal.normalize()
        value = np.array([-normal.y, normal.x, normal.z])
        if basis is not None: value = value @ basis.T
        value /= max(np.linalg.norm(value), 1e-9)
        n.x, n.y, n.z = map(float, value)
    data.num_uv_sets = source.data.num_uv_sets
    data.uv_sets.update_size()
    for src, dst in zip(source.data.uv_sets, data.uv_sets):
        for uv, i in zip(dst, ids):
            uv.u, uv.v = src[i].u, src[i].v
    data.has_vertex_colors = source.data.has_vertex_colors
    data.vertex_colors.update_size()
    for col, i in zip(data.vertex_colors, ids):
        col.deepcopy(source.data.vertex_colors[i])
    shape.num_properties = source.num_properties
    shape.properties.update_size()
    for i, prop in enumerate(source.properties):
        shape.properties[i] = private_shader(prop) if isinstance(prop, N.BSShaderPPLightingProperty) else prop
    data.update_center_radius()
    shape.update_tangent_space()
    return shape


def components(source):
    verts = list(source.data.vertices)
    parent = list(range(len(verts)))
    def root(i):
        while parent[i] != i:
            parent[i] = parent[parent[i]]
            i = parent[i]
        return i
    def join(a, b):
        parent[root(a)] = root(b)
    welded = {}
    for i, v in enumerate(verts):
        key = tuple(round(n, 3) for n in v.as_list())
        if key in welded:
            join(i, welded[key])
        else:
            welded[key] = i
    for a, b, c in source.data.get_triangles():
        join(a, b)
        join(a, c)
    groups = {}
    for i in range(len(verts)):
        groups.setdefault(root(i), []).append(i)
    ordered = sorted(groups.values(), key=len, reverse=True)
    return {v: n for n, ids in enumerate(ordered) for v in ids}


def split_polygon(poly, plane):
    inside, outside = [], []
    for a, b in zip(poly, poly[1:]+poly[:1]):
        da = np.dot(a[:3], plane[:3])+plane[3]
        db = np.dot(b[:3], plane[:3])+plane[3]
        (inside if da >= 0 else outside).append(a)
        if (da > 0 and db < 0) or (da < 0 and db > 0):
            point = a+(b-a)*(da/(da-db))
            inside.append(point)
            outside.append(point)
    return inside, outside


def articulate(source, comps, gear_parts, wheels):
    groups = {}
    area_before = area_after = 0
    for tri in source.data.get_triangles():
        comp = comps[tri[0]]
        polygon = []
        for i in tri:
            polygon.append(np.array(source.data.vertices[i].as_list()+source.data.normals[i].as_list()
                +[source.data.uv_sets[0][i].u,source.data.uv_sets[0][i].v]
                +[getattr(source.data.vertex_colors[i],ch) for ch in "rgba"]))
        area_before += np.linalg.norm(np.cross(polygon[1][:3]-polygon[0][:3],polygon[2][:3]-polygon[0][:3]))*.5
        if comp in wheels or comp in gear_parts:
            key = f'wheel{wheels[comp]}' if comp in wheels else f'gear{gear_parts[comp]}'
            groups.setdefault(key, []).append(polygon)
            continue
        regions = []
        if comp == 0:
            for side, sign in [('L',1),('R',-1)]:
                for part, low, high in [('Aileron',280,500),('Flap',170,270)]:
                    regions.append(('Plane'+part+side,[(sign,0,0,-low),(-sign,0,0,high),(.35*sign,1,0,-95)]))
        for side, sign in [('L',1),('R',-1)]:
            regions.append(('wing'+side,[(sign,0,0,-165)]))
        if comp in (21,22): regions.append(('PlaneElevator',[(0,1,0,-322)]))
        if comp == 1: regions.append(('PlaneRudder',[(0,1,0,-334),(0,0,1,-162)]))
        remaining = [polygon]
        for name, planes in regions:
            leftover = []
            for poly in remaining:
                for plane in planes:
                    poly, outside = split_polygon(poly,plane)
                    if len(outside)>=3: leftover.append(outside)
                    if len(poly)<3: break
                if len(poly)>=3: groups.setdefault(name,[]).append(poly)
            remaining = leftover
        groups.setdefault('body',[]).extend(remaining)
    vertices, triangles = [], {}
    for name, polys in groups.items():
        for poly in polys:
            for i in range(1,len(poly)-1):
                triangle=[poly[0],poly[i],poly[i+1]]
                area=np.linalg.norm(np.cross(triangle[1][:3]-triangle[0][:3],triangle[2][:3]-triangle[0][:3]))*.5
                if area < 1e-6: continue
                start=len(vertices);vertices.extend(triangle)
                triangles.setdefault(name,[]).append((start,start+1,start+2));area_after+=area
    assert abs(area_after-area_before)/area_before<1e-6
    result=N.NiTriShape();result.data=N.NiTriShapeData();data=result.data
    data.num_vertices=len(vertices);data.has_vertices=True;data.vertices.update_size()
    data.has_normals=True;data.normals.update_size();data.has_vertex_colors=True;data.vertex_colors.update_size()
    data.num_uv_sets=1;data.uv_sets.update_size()
    for i,v in enumerate(vertices):
        data.vertices[i].x,data.vertices[i].y,data.vertices[i].z=map(float,v[:3])
        data.normals[i].x,data.normals[i].y,data.normals[i].z=map(float,v[3:6])
        data.uv_sets[0][i].u,data.uv_sets[0][i].v=map(float,v[6:8])
        data.vertex_colors[i].r,data.vertex_colors[i].g,data.vertex_colors[i].b,data.vertex_colors[i].a=map(float,v[8:])
    result.num_properties=source.num_properties;result.properties.update_size()
    for i,prop in enumerate(source.properties):result.properties[i]=prop
    return result,triangles


def hinge(body, name, pivot, axis):
    y=np.array(axis,dtype=float);y/=np.linalg.norm(y)
    x=np.cross(y,[0,0,1]);x/=np.linalg.norm(x);z=np.cross(x,y)
    basis=np.array([x,y,z])
    mount=make_node(name+'Mount',pivot)
    for i in range(3):
        for j in range(3):setattr(mount.rotation,f'm_{i+1}{j+1}',float(basis[i,j]))
    joint=make_node(name,(0,0,0));mount.add_child(joint);body.add_child(mount)
    return joint,pivot,basis


def fitted_collision(points):
    points = np.asarray(points, dtype=float)
    selected = sorted(set(points.argmin(axis=0)) | set(points.argmax(axis=0)))
    while True:
        hull = ConvexHull(points[selected])
        error = (points @ hull.equations[:, :3].T + hull.equations[:, 3]).max(axis=1)
        if error.max() <= 1.5 or len(selected) == 64:
            break
        selected.append(int(error.argmax()))
    assert error.max() < 3, 'collision simplification escaped the visible shell'
    shape, _, _ = convex_shape(points[selected], 5)
    shape.radius = .035
    return shape, {'vertices': shape.num_vertices, 'max_inset': float(error.max())}


def landing_lights(body, archive):
    anchors = []
    for side, y in [('L', 15), ('R', -15)]:
        source = donor(archive, r'meshes\clutter\spotlight\spotlightnv.nif')
        lamp = next(n for n in source.roots[0].tree() if isinstance(n, N.NiTriBasedGeom))
        lamp.name = ('PlaneLandingLamp' + side).encode()
        lamp.controller = None
        lamp.collision_object = None
        #the donor faces +y; rotate to +x and recess its rear casing into the nose
        for vertex in lamp.data.vertices:
            x, z = vertex.x, vertex.z
            vertex.x, vertex.y, vertex.z = 352 + vertex.y * .2, y - x * .2, 122.6 + z * .2
        for array in (lamp.data.normals, lamp.data.tangents, lamp.data.bitangents):
            for normal in array:
                normal.x, normal.y = normal.y, -normal.x
        lamp.data.update_center_radius()
        body.add_child(lamp)
        anchor = make_node('Headlight' + side, (362.67, y, 130))
        body.add_child(anchor)
        anchors.append([362.67, y, 130])
        for kind in ('HeadlightCone', 'HeadlampGlow', 'HeadlampDead'):
            #a fresh parse gives each geometry its own shader render-pass cache
            car = load(ROOT / 'mod/meshes/drivables/highwayman/highwayman_onebody.nif')
            effect = find(car.roots[0], kind + 'L')
            effect.name = (kind + side).encode()
            effect.flags = 15
            effect.controller = None
            if kind == 'HeadlightCone': effect.scale = .8
            if kind == 'HeadlampGlow': effect.data = build_glow_disc(10)
            if kind == 'HeadlampDead': effect.data = build_disc(8.3)
            anchor.add_child(effect)
    return anchors


def main():
    archive = BSAReader(BSA)
    plane = donor(archive, r'meshes\vehicles\nvsmallpropplane01.nif')
    source = plane.roots[0].children[0]
    rig = load(ROOT / 'mod/meshes/drivables/hoverbike/hoverbike_onebody.nif')
    root = rig.roots[0]
    root.name = b'smallplane'
    rot = find(root, 'RotControl')
    for ch in list(rot.children):
        rot.remove_child(ch)
    for node in root.tree():
        if isinstance(node, N.NiAVObject):
            node.controller = None
    body = make_node('Body', (0, 0, 0))
    rot.add_child(body)
    comps = components(source)
    gear_parts = {5:0, 9:0, 14:0, 15:0, 26:0, 28:0,
                  4:1, 7:1, 19:1, 25:1, 31:1,
                  6:2, 8:2, 20:2, 27:2, 30:2}
    wheels = {5:0, 4:1, 6:2}
    pivots = {}
    for i, pivot in enumerate(GEAR):
        gear = make_node(f'PlaneGear{i}', pivot)
        body.add_child(gear)
        steer = make_node(f'PlaneSteer{i}', tuple(WHEELS[i][a]-pivot[a] for a in range(3)))
        gear.add_child(steer)
        spin = make_node(f'PlaneWheel{i}', (0, 0, 0))
        steer.add_child(spin)
        pivots[f'gear{i}'] = (gear, pivot)
        pivots[f'wheel{i}'] = (spin, WHEELS[i])
    for side,sign in [('L',1),('R',-1)]:
        for part, span, height in [('Aileron',390,122),('Flap',220,116)]:
            name='Plane'+part+side
            pivots[name]=hinge(body,name,(span*.35-95,span*sign,height),(.35*sign,1,.035*sign))
    for name,pivot in [('PlaneElevator',(-322,0,211)),('PlaneRudder',(-334,0,171))]:
        node=make_node(name,pivot);body.add_child(node);pivots[name]=(node,pivot)
    clipped,grouped=articulate(source,comps,gear_parts,wheels)
    for key,triangles in grouped.items():
        joint=pivots.get(key,(body,(0,0,0)))
        joint[0].add_child(subset(clipped,triangles,'PlaneMesh_'+key,offset=joint[1],basis=joint[2] if len(joint)>2 else None))
    prop_counts = []
    for side, y in [('L', 110), ('R', -110)]:
        bird = donor(archive, r'meshes\vehicles\vertibirdencount01.nif')
        prop_source = find(bird.roots[0], 'LeftProp')
        mount = make_node('PlanePropMount'+side, (178, y, 127))
        #proper rotation maps the donor propeller z axis to the plane's forward x
        mount.rotation.m_11, mount.rotation.m_13 = 0, -1
        mount.rotation.m_31, mount.rotation.m_33 = 1, 0
        prop = make_node('PlaneProp'+side, (0, 0, 0))
        mount.add_child(prop)
        body.add_child(mount)
        count = 0
        for ch in prop_source.children:
            if not ch:
                continue
            matrix = ch.get_transform(prop_source)
            hub=ch.name.endswith(b':1')
            radial=.56 if hub else .20
            length=.30 if hub else .20
            for v in ch.data.vertices:
                p = v * matrix
                v.x, v.y, v.z = p.x*radial, p.y*radial, p.z*length
            for array in (ch.data.normals, ch.data.tangents, ch.data.bitangents):
                for n in array:
                    p = n * matrix.get_matrix_33()
                    p.x/=radial;p.y/=radial;p.z/=length
                    p.normalize()
                    n.x, n.y, n.z = p.x, p.y, p.z
            is_blur=ch.name.startswith(b'PropBlur')
            ch.name = (('PlaneBlur' if is_blur else 'PlaneBlade' if ch.name.endswith(b':0') else 'PlaneHub')+side).encode()
            ch.translation.x = ch.translation.y = ch.translation.z = 0
            ch.rotation.set_identity()
            ch.scale = 1
            ch.flags = 15 if is_blur else 14
            ch.controller = None
            for prop_data in ch.properties:
                if prop_data: prop_data.controller = None
            ch.collision_object = None
            ch.data.update_center_radius()
            ch.update_tangent_space()
            prop.add_child(ch)
            count += len(ch.data.get_triangles())
        prop_counts.append(count)
    material_source = load(ROOT / 'mod/meshes/drivables/boat02/boat02_onebody.nif')
    props = list(find(material_source.roots[0], 'BoatSeat').properties)
    for name, centre, half in [('PlaneFloor', (150,0,97), (64,43,2)),
        ('PlanePilotSeat', (150,23,121), (19,17,5)),
        ('PlanePilotBack', (132,23,145), (4,17,24)),
        ('PlanePassengerSeat', (150,-23,121), (19,17,5)),
        ('PlanePassengerBack', (132,-23,145), (4,17,24)),
        ('PlanePanel', (201,0,145), (6,30,10)),
        ('PlaneControlColumn', (189,23,134), (2,2,23)),
        ('PlaneYoke', (189,23,154), (2,11,2))]:
        body.add_child(box(name,centre,half,props))
    for side,y in [('L',110),('R',-110)]:
        body.add_child(box('PlanePropShaft'+side,(169,y,127),(6,4,4),props))
    for name, pos in [('PlaneSeat',(150,23,70)), ('PassengerSeat1',(150,-23,70)),
                      ('PlaneCamera',(174,23,174)), ('PlaneExit',(150,600,0))]:
        body.add_child(make_node(name,pos))
    lamps = landing_lights(body, archive)
    from build_small_plane_cockpit import install as cockpit
    instruments = cockpit(root)
    #the wheel suspension owns ground support; the moving hull ends at the belly
    bounds = [((-331,0,206),(55,132,14)), ((-310,0,210),(66,13,42))]
    shape = N.bhkListShape()
    shape.material.material = 5
    collision_fit = []
    vertices = np.array([[-v.y,v.x,v.z+LIFT] for v in source.data.vertices])
    for part in [1, 3, 2]:
        points = vertices[[comps[i] == part for i in range(len(vertices))]]
        if part == 1:
            points = points[(points[:, 0] > -250) | (points[:, 2] < 185)]
        child, fit = fitted_collision(points)
        shape.add_shape(child)
        collision_fit.append(dict(component=part, **fit))
    for centre, half in bounds:
        points = np.array([[centre[i]+half[i]*sign[i] for i in range(3)] for sign in
            [(-1,-1,-1),(-1,-1,1),(-1,1,-1),(-1,1,1),(1,-1,-1),(1,-1,1),(1,1,-1),(1,1,1)]])
        child, _, _ = convex_shape(points,5)
        child.radius = 0.035
        shape.add_shape(child)
    for sign in (-1,1):
        points=np.array([[-v.y,v.x,v.z+LIFT] for i,v in enumerate(source.data.vertices)
            if comps[i]==0 and v.x*sign>=65])
        #the inner wheel well must not lower the whole outer wing's collision
        wing, fit = fitted_collision(points)
        shape.add_shape(wing)
        collision_fit.append(dict(component=0, side=sign, **fit))
    for i in range(shape.num_unknown_ints):
        shape.unknown_ints[i] = 0
    rigid = root.collision_object.body
    rigid.shape = shape
    rigid.mass = MASS
    rigid.center.x, rigid.center.y, rigid.center.z, rigid.center.w = 80/7,0,105/7,0
    rigid.translation.x = rigid.translation.y = rigid.translation.z = rigid.translation.w = 0
    rigid.rotation.x = rigid.rotation.y = rigid.rotation.z = 0
    rigid.rotation.w = 1
    rigid.motion_system = 3
    rigid.quality_type = 5
    rigid.max_linear_velocity = 1100
    rigid.max_angular_velocity = 4
    rigid.linear_damping = 0
    rigid.angular_damping = 0.03
    rigid.friction = 0.55
    rigid.restitution = 0.05
    rigid.havok_col_filter.layer = rigid.havok_col_filter_copy.layer = 35
    for row in range(1,4):
        for col in range(1,5):
            setattr(rigid.inertia,f'm_{row}{col}',0)
    #authored inertia in havok lengths squared; runtime uses the body's own tensor
    for i,value in enumerate((36000,24000,57000),1):
        setattr(rigid.inertia,f'm_{i}{i}',value*100)
    OUT.mkdir(parents=True,exist_ok=True)
    from build_small_plane_damage import prepare, write_dent_profile
    damage = prepare(rig)
    from build_small_plane_effects import install, remove, describe
    install(rig)
    from fit_small_plane_cabin import install as pilot_cabin
    pilot_cabin(root)
    damage['deform_parts'] = write_dent_profile(root)
    with (OUT/'smallplane_onebody.nif').open('wb') as f:
        rig.write(f)
    remove(root)
    root.name = b'smallplane_wreck'
    for node in root.tree():
        if isinstance(node,N.NiTriBasedGeom):
            for color in node.data.vertex_colors:
                color.r*=.32;color.g*=.29;color.b*=.27
            if node.name.startswith(b'PlaneBlade'):
                for vertex in node.data.vertices:
                    vertex.z+=max(0,abs(vertex.x)-18)*.5
                node.data.update_center_radius()
        if isinstance(node,N.NiAVObject) and node.name.startswith(b'PlaneGear'):
            node.rotation.m_22=node.rotation.m_33=math.cos(.32)
            node.rotation.m_23=math.sin(.32);node.rotation.m_32=-math.sin(.32)
    with (OUT/'smallplane_wreck.nif').open('wb') as f:
        rig.write(f)
    report = {'source':r'vehicles\nvsmallpropplane01.nif','propeller_source':r'vehicles\vertibirdencount01.nif',
        'source_triangles':len(source.data.get_triangles()),'part_triangles':{k:len(v) for k,v in grouped.items()},
        'propeller_triangles':prop_counts,'gear_pivots':GEAR,'wheel_centres':WHEELS,'wheel_radius':21,
        'centre_of_mass':[80,0,105],'mass':MASS,'collision_parts':rig.roots[0].collision_object.body.shape.num_sub_shapes,
        'bounds':[-386,-520,0,380,520,255],'pilot_seat':[136,18,55.8],'passenger_seat':[150,-23,70],
        'effects':describe(), 'collision_fit':collision_fit, 'landing_lights':lamps, 'damage':damage,
        'cockpit':instruments}
    (OUT/'build_report.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report))


if __name__ == '__main__':
    main()
