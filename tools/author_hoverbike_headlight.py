"""Mount the hoverbike headlight and its glow on the modelled front lens."""

import argparse
import io
import os
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat as N

from add_vehicle_headlights import face_x, place_under, tri_list
from author_motorcycle_mudguard import find, load, parent, points

ROOT = Path(__file__).resolve().parents[1]
TARGET = ROOT / "mod/meshes/drivables/hoverbike/hoverbike_onebody.nif"
DONOR = ROOT / "mod/meshes/drivables/highwayman/highwayman_onebody.nif"
LENS_Z = 59.195


def packed(data):
    stream = io.BytesIO()
    data.write(stream)
    return stream.getvalue()


def lens_faces(root):
    body = find(root, b"HoverBikeBody")
    vertices = points(body, root)
    triangles = np.array([(t.v_1, t.v_2, t.v_3) for t in body.data.triangles])
    faces = vertices[triangles]
    #the convex glass sits ahead of the bezel; exclude its surrounding chamfer
    inside = ((faces[:, :, 0] > 88.78) & (np.abs(faces[:, :, 1]) < 8.75)
              & (faces[:, :, 2] > 55.48) & (faces[:, :, 2] < 62.91))
    triangles = triangles[inside.all(axis=1)]
    assert 20 <= len(triangles) <= 40, "front lens geometry changed"
    indices, mapped = np.unique(triangles, return_inverse=True)
    return vertices[indices], mapped.reshape(-1, 3)


def glow_data(root, origin):
    vertices, triangles = lens_faces(root)
    data = N.NiTriShapeData()
    data.num_vertices = len(vertices)
    data.has_vertices = data.has_normals = data.has_vertex_colors = True
    data.num_uv_sets = 1
    data.vertices.update_size()
    data.normals.update_size()
    data.vertex_colors.update_size()
    data.uv_sets.update_size()
    normals = np.zeros_like(vertices)
    for a, b, c in triangles:
        normal = np.cross(vertices[b] - vertices[a], vertices[c] - vertices[a])
        assert normal[0] > 0, "lens winding must face forward"
        normals[[a, b, c]] += normal
    normals /= np.linalg.norm(normals, axis=1)[:, None]
    for i, (point, normal) in enumerate(zip(vertices, normals)):
        local = point - origin + (.12, 0, 0)
        data.vertices[i].x, data.vertices[i].y, data.vertices[i].z = local
        data.normals[i].x, data.normals[i].y, data.normals[i].z = normal
        color = data.vertex_colors[i]
        color.r = color.g = color.b = 1
        color.a = .8
        data.uv_sets[0][i].u = .5 + point[1] / 20
        data.uv_sets[0][i].v = .5 - (point[2] - LENS_Z) / 9
    data.num_triangles = len(triangles)
    data.num_triangle_points = len(triangles) * 3
    data.has_triangles = True
    data.triangles.update_size()
    for triangle, values in zip(data.triangles, triangles):
        triangle.v_1, triangle.v_2, triangle.v_3 = values
    data.consistency_flags = 16384
    data.update_center_radius()
    return data


def author(root):
    if any(getattr(n, "name", None) == b"HeadlightL" for n in root.tree()):
        validate(root)
        return
    body = find(root, b"Body")
    surface = face_x(tri_list(find(root, b"HoverBikeBody"), root), 0, LENS_Z)
    assert surface is not None
    origin = np.array((surface + .15, 0, LENS_Z))
    anchor = N.NiNode()
    anchor.name = b"HeadlightL"
    anchor.flags = 14
    place_under(anchor, body, root, *origin)
    cone = find(load(DONOR).roots[0], b"HeadlightConeL")
    cone.flags |= 1
    cone.rotation.set_identity()
    cone.translation.x = cone.translation.y = cone.translation.z = 0
    cone.scale = 1
    for vertex in cone.data.vertices:
        vertex.x = (vertex.x - 5) * .5
        vertex.y *= .5
        vertex.z *= .5
    cone.data.update_center_radius()
    anchor.add_child(cone)
    #fresh parses keep each shape's renderer properties private
    glow = find(load(DONOR).roots[0], b"HeadlampGlowL")
    glow.flags |= 1
    glow.rotation.set_identity()
    glow.translation.x = glow.translation.y = glow.translation.z = 0
    glow.scale = 1
    glow.data = glow_data(root, origin)
    anchor.add_child(glow)
    body.add_child(anchor)
    validate(root)


def validate(root):
    anchor = find(root, b"HeadlightL")
    assert parent(root, anchor) is find(root, b"Body")
    assert not any(getattr(n, "name", None) == b"HeadlightR" for n in root.tree())
    origin = np.array(anchor.get_transform(root).get_translation().as_list())
    surface = face_x(tri_list(find(root, b"HoverBikeBody"), root), 0, LENS_Z)
    assert np.allclose(origin, (surface + .15, 0, LENS_Z), atol=.001)
    assert np.allclose(anchor.get_transform(root).get_scale_rotation_translation()[1].as_list(), np.eye(3), atol=.00001)
    for name in (b"HeadlightConeL", b"HeadlampGlowL"):
        shape = find(root, name)
        assert parent(root, shape) is anchor and shape.flags & 1
        assert not shape.controller and not shape.skin_instance and not shape.collision_object
        assert all(not prop.controller for prop in shape.properties)
    cone = points(find(root, b"HeadlightConeL"), root)
    assert abs(cone[:, 0].min() - origin[0]) < .001
    assert 550 < cone[:, 0].max() - origin[0] < 560
    glass, _ = lens_faces(root)
    glow = points(find(root, b"HeadlampGlowL"), root)
    assert np.allclose(glow, glass + (.12, 0, 0), atol=.001)
    assert not anchor.controller and not anchor.collision_object


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    data = load(TARGET)
    if not args.check:
        original = packed(data)
        existed = any(getattr(n, "name", None) == b"HeadlightL" for n in data.roots[0].tree())
        author(data.roots[0])
        if not existed:
            anchor = find(data.roots[0], b"HeadlightL")
            owner = parent(data.roots[0], anchor)
            owner.remove_child(anchor)
            assert packed(data) == original, "existing mesh, collision and effects must remain unchanged"
            owner.add_child(anchor)
        temporary = TARGET.with_suffix(".nif.tmp")
        temporary.write_bytes(packed(data))
        temporary.replace(TARGET)
    check = load(TARGET)
    validate(check.roots[0])
    before = packed(check)
    author(check.roots[0])
    assert packed(check) == before, "idempotent authoring"
    print("hoverbike headlight: lens surface, forward beam, private shaders, hidden defaults and idempotence passed")


if __name__ == "__main__":
    os.chdir(ROOT)
    main()
