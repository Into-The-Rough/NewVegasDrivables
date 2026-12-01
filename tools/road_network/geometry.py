import io
import math
import time

import numpy as np
from numba import njit

if not hasattr(time, "clock"):
    time.clock = time.perf_counter
from pyffi.formats.nif import NifFormat as N


def rotation(angles):
    x, y, z = (-float(a) for a in angles)
    cx, sx, cy, sy, cz, sz = math.cos(x), math.sin(x), math.cos(y), math.sin(y), math.cos(z), math.sin(z)
    rx = np.array([[1, 0, 0], [0, cx, -sx], [0, sx, cx]])
    ry = np.array([[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]])
    rz = np.array([[cz, -sz, 0], [sz, cz, 0], [0, 0, 1]])
    return rx @ ry @ rz


def placed(triangles, pose, scale):
    #native column-vector Rx(-x) Ry(-y) Rz(-z); see ROAD_WORLD_PLACEMENTS.md.
    return triangles @ rotation(pose[3:]).T * scale + np.asarray(pose[:3])


NIF_COLLISION_SCALE = 7.0


def collision_triangles(blob):
    #havok vertices are stored at one seventh of the render scale in these NIFs
    nif = N.Data()
    nif.read(io.BytesIO(blob))
    scale = np.array([NIF_COLLISION_SCALE, NIF_COLLISION_SCALE, NIF_COLLISION_SCALE, 1.])
    out = []

    def walk(shape, matrix):
        if shape is None:
            return
        name = shape.__class__.__name__
        if name == "bhkMoppBvTreeShape":
            walk(shape.shape, matrix)
        elif name == "bhkListShape":
            for child in shape.sub_shapes:
                walk(child, matrix)
        elif name in ("bhkConvexTransformShape", "bhkTransformShape"):
            m = shape.transform
            local = np.array([[m.m_11, m.m_12, m.m_13, m.m_14*NIF_COLLISION_SCALE],
                              [m.m_21, m.m_22, m.m_23, m.m_24*NIF_COLLISION_SCALE],
                              [m.m_31, m.m_32, m.m_33, m.m_34*NIF_COLLISION_SCALE], [0, 0, 0, 1]])
            walk(shape.shape, matrix @ local)
        elif name == "bhkPackedNiTriStripsShape":
            verts = np.array([[v.x, v.y, v.z, 1] for v in shape.data.vertices]) * scale
            verts = (verts @ matrix.T)[:, :3]
            for tri in shape.data.triangles:
                t = tri.triangle
                out.append(verts[[t.v_1, t.v_2, t.v_3]])
        elif name == "bhkNiTriStripsShape":
            for strips in shape.strips_data:
                verts = np.array([[v.x, v.y, v.z, 1] for v in strips.vertices])
                verts = (verts @ matrix.T)[:, :3]
                for tri in strips.get_triangles():
                    out.append(verts[list(tri)])

    for root in nif.roots:
        for block in root.tree():
            if "CollisionObject" not in block.__class__.__name__ or not block.body:
                continue
            body = block.body
            matrix = np.eye(4)
            if body.__class__.__name__ == "bhkRigidBodyT":
                q, t = body.rotation, body.translation
                x, y, z, w = q.x, q.y, q.z, q.w
                matrix[:3, :3] = [[1-2*(y*y+z*z), 2*(x*y-z*w), 2*(x*z+y*w)],
                                  [2*(x*y+z*w), 1-2*(x*x+z*z), 2*(y*z-x*w)],
                                  [2*(x*z-y*w), 2*(y*z+x*w), 1-2*(x*x+y*y)]]
                matrix[:3, 3] = [t.x*NIF_COLLISION_SCALE, t.y*NIF_COLLISION_SCALE, t.z*NIF_COLLISION_SCALE]
            walk(body.shape, matrix)
    return np.asarray(out, dtype=float).reshape(-1, 3, 3)


def road_texture(texture, terms):
    path = texture.lower().replace("\\", "/")
    if any(word in path for word in ("sign", "streetlight", "streetlitter", "treetrunk", "/armor/", "/weapons/")):
        return False
    return any(term in path for term in terms)


def surface_triangles(blob, terms):
    nif = N.Data()
    nif.read(io.BytesIO(blob))
    pieces, textures = [], set()
    for root in nif.roots:
        for node in root.get_global_iterator():
            if not isinstance(node, N.NiTriBasedGeom) or not node.data:
                continue
            diffuse = []
            for prop in node.properties:
                texture_set = getattr(prop, "texture_set", None)
                if texture_set and texture_set.textures:
                    diffuse.append(bytes(texture_set.textures[0]).decode(errors="replace").lower())
            if not any(road_texture(texture, terms) for texture in diffuse):
                continue
            vertices = np.array([[v.x, v.y, v.z, 1] for v in node.data.vertices])
            if not len(vertices):
                continue
            matrix = np.array(root.get_transform().as_list())
            if node is not root:
                matrix = np.array(node.get_transform(root).as_list()) @ matrix
            vertices = (vertices @ matrix)[:, :3]
            tris = np.asarray(node.data.get_triangles(), dtype=np.int32)
            if len(tris):
                pieces.append(vertices[tris])
                textures.update(diffuse)
    return (np.concatenate(pieces) if pieces else np.empty((0, 3, 3))), sorted(textures)


@njit(cache=True)
def raster(triangles, spacing, minimum_up=.85):
    rows = []
    for t in triangles:
        a, b, c = t[0], t[1], t[2]
        normal = np.cross(b-a, c-a)
        length = np.sqrt(np.sum(normal*normal))
        if length < .001 or normal[2] / length < minimum_up:
            continue
        divisor = (b[1]-c[1])*(a[0]-c[0]) + (c[0]-b[0])*(a[1]-c[1])
        if abs(divisor) < .001:
            continue
        x0, x1 = int(np.ceil(np.min(t[:, 0])/spacing)), int(np.floor(np.max(t[:, 0])/spacing))
        y0, y1 = int(np.ceil(np.min(t[:, 1])/spacing)), int(np.floor(np.max(t[:, 1])/spacing))
        for ix in range(x0, x1+1):
            for iy in range(y0, y1+1):
                x, y = ix*spacing, iy*spacing
                u = ((b[1]-c[1])*(x-c[0]) + (c[0]-b[0])*(y-c[1]))/divisor
                v = ((c[1]-a[1])*(x-c[0]) + (a[0]-c[0])*(y-c[1]))/divisor
                w = 1-u-v
                if min(u, v, w) >= -.00001:
                    rows.append((float(ix), float(iy), u*a[2]+v*b[2]+w*c[2]))
    return rows


def deduplicate(samples, spacing):
    samples = np.asarray(samples)
    if not len(samples):
        return np.empty((0, 3))
    samples = samples[np.lexsort((samples[:, 2], samples[:, 1], samples[:, 0]))]
    #coincident triangle edges differ slightly; keep distinct bridge decks at the same XY.
    keep = np.ones(len(samples), dtype=bool)
    keep[1:] = np.any(samples[1:, :2] != samples[:-1, :2], axis=1) | (np.diff(samples[:, 2]) > 8)
    result = samples[keep].copy()
    result[:, :2] *= spacing
    return result
