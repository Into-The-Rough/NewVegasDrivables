"""Author separate outer wings, fracture caps, debris and immutable collision variants."""
import io
import math
import numpy as np
from scipy.spatial import ConvexHull
from build_small_plane import N, ROOT, OUT, find, make_node, load
from build_boat02 import geometry
from build_phys_proxy import convex_shape
from build_vehicle_door_props import box_body

PARTS = ('body', 'wingL', 'wingR', 'PlaneAileronL', 'PlaneAileronR', 'PlaneFlapL', 'PlaneFlapR')
CUT = 165.0
CENTRES = ((80, 342, 122), (80, -342, 122))


def clone(data):
    stream = io.BytesIO()
    data.write(stream)
    result = N.Data()
    result.read(io.BytesIO(stream.getvalue()))
    return result


def clipped(points, sign, outer):
    distances = points[:, 1] * sign - CUT
    keep = distances >= -1e-6 if outer else distances <= 1e-6
    result = list(points[keep])
    for tri in ConvexHull(points).simplices:
        for a, b in zip(tri, np.roll(tri, 1)):
            if distances[a] * distances[b] < 0:
                t = distances[a] / (distances[a] - distances[b])
                result.append(points[a] + t * (points[b] - points[a]))
    result = np.unique(np.round(result, 6), axis=0)
    return result[ConvexHull(result).vertices]


def shape(points):
    result, _, _ = convex_shape(points, 5)
    result.radius = .035
    assert result.num_vertices <= 64
    return result


def collision(parts):
    result = N.bhkListShape()
    result.material.material = 5
    for part in parts: result.add_shape(part)
    for i in range(result.num_unknown_ints): result.unknown_ints[i] = 0
    return result


def fracture_cap(body, wing, sign, properties):
    data = find(wing, 'PlaneMesh_wing' + ('L' if sign > 0 else 'R')).data
    points = np.array([v.as_list() for v in data.vertices if abs(v.y - sign * CUT) < .001])
    assert len(points) >= 3
    hull = ConvexHull(points[:, [0, 2]])
    points = points[hull.vertices]
    center = points.mean(axis=0)
    vertices = [center.tolist()] + points.tolist()
    triangles = [(0, 1 + i, 1 + (i + 1) % len(points)) for i in range(len(points))]
    #x/z polygon winding points toward -y; the remaining stump faces the missing panel
    if sign > 0: triangles = [(a, c, b) for a, b, c in triangles]
    side = 'L' if sign > 0 else 'R'
    cap = geometry('PlaneFracture' + side, vertices, triangles, properties)
    cap.flags |= 1
    body.add_child(cap)
    cap = geometry('PlaneWingCap' + side, vertices, [(a, c, b) for a, b, c in triangles], properties)
    wing.add_child(cap)


def write_dent_profile(root):
    parts = []
    for name in PARTS:
        obj = find(root, 'PlaneMesh_' + name)
        assert len(obj.data.tangents) == obj.data.num_vertices
        parts.append((obj.name.decode(), obj.data.num_vertices, obj.data.num_triangles))
    header = '#pragma once\n\nnamespace BodyDent\n{\n\tinline constexpr Profile kPlaneProfile = '
    header += '{0x000C1B,"smallplane",{0,0,0},{1,1,1},{{362.67f,15,130},{362.67f,-15,130}},3,7,{'
    header += ','.join('{"%s",%d,%d}' % part for part in parts) + '}};\n}\n'
    (ROOT / 'dynamics/GeneratedPlaneDentProfile.h').write_text(header)
    return parts


def prepare(data):
    root = data.roots[0]
    body = find(root, 'Body')
    body.add_child(make_node('PlaneDamageRigv1', (0, 0, 0)))
    properties = list(find(root, 'PlanePilotSeat').properties)
    for side, sign in [('L', 1), ('R', -1)]:
        wing = make_node('PlaneWing' + side, (0, 0, 0))
        body.add_child(wing)
        for name in ('PlaneMesh_wing' + side, 'PlaneAileron' + side + 'Mount', 'PlaneFlap' + side + 'Mount'):
            obj = find(body, name)
            body.remove_child(obj)
            wing.add_child(obj)
        fracture_cap(body, wing, sign, properties)
    for name in PARTS:
        obj = find(root, 'PlaneMesh_' + name)
        obj.data.keep_flags |= 0x1F
        obj.data.radius += 24
    original = list(root.collision_object.body.shape.sub_shapes)
    assert len(original) == 7
    stubs, panels = {}, {}
    for side, sign, index in [('L', 1, 6), ('R', -1, 5)]:
        points = np.array([v.as_list()[:3] for v in original[index].vertices]) * 7
        stubs[side] = shape(clipped(points, sign, False))
        panels[side] = clipped(points, sign, True)
    intact = original[:5] + [stubs['L'], stubs['R'], shape(panels['L']), shape(panels['R'])]
    root.collision_object.body.shape = collision(intact)
    for mask in range(4):
        variant = clone(data)
        target = variant.roots[0]
        target.name = ('smallplane_collision_%d' % mask).encode()
        for child in list(target.children): target.remove_child(child)
        children = list(target.collision_object.body.shape.sub_shapes)
        target.collision_object.body.shape = collision(children[:7] + [children[7 + i] for i in range(2) if not mask & (1 << i)])
        with (OUT / ('smallplane_collision_%d.nif' % mask)).open('wb') as stream: variant.write(stream)
    props = []
    for i, (side, sign) in enumerate([('L', 1), ('R', -1)]):
        prop = clone(data)
        old_root = prop.roots[0]
        wing = find(old_root, 'PlaneWing' + side)
        center = np.array(CENTRES[i])
        target = N.BSFadeNode()
        target.name = ('smallplane_wing_' + side.lower()).encode()
        target.flags = 14
        target.rotation.set_identity()
        target.scale = 1
        points = []
        for obj in wing.tree():
            if not isinstance(obj, N.NiTriBasedGeom): continue
            transform = obj.get_transform(old_root)
            for v in obj.data.vertices:
                p = np.array((v * transform).as_list()) - center
                v.x, v.y, v.z = map(float, p)
                points.append(p)
            for array in (obj.data.normals, obj.data.tangents, obj.data.bitangents):
                for n in array:
                    n.x, n.y, n.z = (n * transform.get_matrix_33()).as_list()
            obj.translation.x = obj.translation.y = obj.translation.z = 0
            obj.rotation.set_identity()
            obj.scale = 1
            obj.data.update_center_radius()
            target.add_child(obj)
        points = np.array(points)
        col = N.bhkCollisionObject()
        col.target = target
        col.flags = 1
        col.body = box_body(old_root.collision_object.body, 95, points.max(0) - points.min(0))
        col.body.shape = shape(panels[side] - center)
        col.body.motion_system = 3
        col.body.quality_type = 5
        target.collision_object = col
        prop.roots = [target]
        filename = 'smallplane_wing_' + side.lower() + '.nif'
        with (OUT / filename).open('wb') as stream: prop.write(stream)
        props.append({'file': filename, 'marker': target.name.decode(), 'center': CENTRES[i],
                      'bounds': [math.floor(v) for v in points.min(0)] + [math.ceil(v) for v in points.max(0)]})
    return {'cut_span': CUT, 'props': props, 'collision_parts': [9, 8, 8, 7]}
