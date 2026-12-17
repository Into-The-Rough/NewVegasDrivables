"""Fit the inner windscreen header and line the side returns of the toe board."""
import argparse
from pathlib import Path

import numpy as np

from author_vehicle_doors import append_vertices
from build_boat02 import geometry
from build_vehicle_onebody import load

MODEL = Path(__file__).resolve().parents[1] / "mod/meshes/drivables/highwayman/highwayman_onebody.nif"


def header(glass, shell):
    roof = np.array([
        (35.470, -55.771, 111.835), (40.567, -43.404, 116.685),
        (42.402, -22.876, 118.409), (42.637, 1.50, 118.409),
        (42.402, 25.875, 118.409), (40.567, 46.403, 116.685), (35.470, 58.770, 111.835),
    ])
    roof[:, 0] -= .045
    roof[:, 2] += .025
    vertices = np.array([v.as_list() for v in glass.data.vertices])
    triangles = vertices[np.array(glass.data.get_triangles())]
    edges = np.concatenate([triangles[:, [0, 1]], triangles[:, [1, 2]], triangles[:, [2, 0]]])
    #follow the top edge of the pane up to its rounded corners
    top = vertices[(vertices[:, 2] > 110) & (vertices[:, 0] < 46)]
    stations = np.unique(np.round(np.r_[top[:, 1], roof[1:-1, 1], -51., 52.36], 2))
    points = []
    for y in stations[(stations >= -51.) & (stations <= 52.36)]:
        crossing = edges[(edges[:, 0, 1] < y) != (edges[:, 1, 1] < y)]
        a, delta = crossing[:, 0], crossing[:, 1] - crossing[:, 0]
        section = a + delta * ((y - a[:, 1]) / delta[:, 1])[:, None]
        sill = section[np.argmax(section[:, 2])]
        ridge = (np.interp(y, roof[:, 1], roof[:, 0]), y, np.interp(y, roof[:, 1], roof[:, 2]))
        points.extend((ridge, sill))
    #the return lands on the steel pillar beyond each upper glass corner
    points = [roof[0], (35.50, -55.77, 110.25), *points, roof[-1], (35.50, 58.77, 110.25)]
    faces = []
    for i in range(0, len(points) - 2, 2):
        faces.extend(((i, i+2, i+1), (i+1, i+2, i+3)))
    uv = [(0.441 + (42.637-x)*.00172 + (i % 2)*.003, .998 - abs(y-1.5)*.00172)
          for i, (x, y, z) in enumerate(points)]
    #both front pillars end in a flat outward-facing cap on the original body
    body = np.array([v.as_list() for v in shell.data.vertices])
    tris = np.array(shell.data.get_triangles())
    caps = body[tris]
    y = caps[:, :, 1]
    select = (np.ptp(y, axis=1) < .001) & (np.isclose(y[:, 0], -57.916, atol=.001) |
                                             np.isclose(y[:, 0], 58.525, atol=.001))
    select &= (caps[:, :, 0].min(1) > 34) & (caps[:, :, 0].max(1) < 39)
    select &= (caps[:, :, 2].min(1) > 107) & (caps[:, :, 2].max(1) < 113)
    for triangle in caps[select]:
        ids = len(points)
        for x, y, z in triangle[::-1]:
            points.append((x, y - np.sign(y)*.025, z))
            uv.append((.45 + (x-35)*.00172, .90 + (z-110)*.00172))
        faces.append((ids, ids+1, ids+2))
    return np.array(points), faces, uv


def footwell(shape):
    data = shape.data
    v = np.array([p.as_list() for p in data.vertices])
    faces = np.array(data.get_triangles())
    tri = v[faces]
    centres = tri.mean(axis=1)
    normals = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
    x, y, z = centres.T
    skin = (x > 55) & (x < 85) & (abs(y) > 36) & (z > 24) & (z < 73.08)
    skin &= normals[:, 0] > .5 * np.linalg.norm(normals, axis=1)
    atlas = np.array([uv.as_list() for uv in data.uv_sets[0]])
    skin &= atlas[faces, 1].mean(1) > .70
    if not skin.any():
        raise ValueError("Highwayman toe-board side returns are missing")
    source, indices = np.unique(faces[skin, ::-1], return_inverse=True)
    points = v[source].copy()
    points[:, 0] -= .08
    #continue the weathered lining on the inner faces of the wheel wells
    uv = [(.423 + (abs(y)-60)*.00055, .525 + (73-z)*.00073) for x, y, z in points]
    return points, indices.reshape(-1, 3).tolist(), uv


def append_lining(shape, points, faces, uvs):
    data = shape.data
    count = len(points)
    last = np.array([v.as_list() for v in list(data.vertices)[-count:]])
    if last.shape == points.shape and np.allclose(last, points, atol=1e-5, rtol=0):
        return False
    geometry_node = geometry("Lining", points, faces, [])
    patch = geometry_node.data
    for uv, (u, v) in zip(patch.uv_sets[0], uvs):
        uv.u, uv.v = u, v
    geometry_node.update_tangent_space()

    start = data.num_vertices
    original = list(data.get_triangles())
    #the clean livery addresses existing shapes by traversal index
    append_vertices(data, [0] * count)
    for field in ("vertices", "normals", "tangents", "bitangents"):
        dest = getattr(data, field)
        for i, value in enumerate(getattr(patch, field)):
            dest[start+i].x, dest[start+i].y, dest[start+i].z = value.as_list()
    for i, (u, v) in enumerate(uvs):
        data.uv_sets[0][start+i].u, data.uv_sets[0][start+i].v = u, v
    data.set_triangles(original + [tuple(start + k for k in face) for face in faces])
    data.update_center_radius()
    return True


def build(source, output):
    data = load(source)
    root = data.roots[0]
    shell = root.find(block_name=b"HighwaymanBody0_Body") or root.find(block_name=b"HighwaymanBody0")
    wells = root.find(block_name=b"HighwaymanBody1_Body") or root.find(block_name=b"HighwaymanBody1")
    glass = root.find(block_name=b"HighwaymanGlassFront")
    if not all((shell, wells, glass)) or shell.skin_instance or wells.skin_instance:
        raise ValueError("expected rigid Highwayman shell and intact windscreen")
    brow = append_lining(shell, *header(glass, shell))
    toes = append_lining(wells, *footwell(wells))
    if brow or toes or source != output:
        with output.open("wb") as stream:
            data.write(stream)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=MODEL)
    parser.add_argument("--output", type=Path, default=MODEL)
    args = parser.parse_args()
    build(args.source, args.output)
