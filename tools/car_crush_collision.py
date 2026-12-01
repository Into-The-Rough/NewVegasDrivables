"""Bake rigid collision surfaces in each body's authored shape space."""
import struct
import numpy as np
from scipy.spatial import ConvexHull
from pyffi.formats.nif import NifFormat as N


def convex(points):
    points = np.asarray(points, dtype=np.float64)[:, :3]
    hull = ConvexHull(points)
    triangles = hull.simplices.copy()
    for index, triangle in enumerate(triangles):
        a, b, c = points[triangle]
        if np.dot(np.cross(b-a, c-a), hull.equations[index, :3]) < 0:
            triangles[index, 1], triangles[index, 2] = triangles[index, 2], triangles[index, 1]
    return points, triangles


def sphere_points(radius, centre=(0, 0, 0)):
    points = [(0, 0, radius), (0, 0, -radius)]
    for latitude in range(1, 8):
        phi = np.pi*latitude/8
        for longitude in range(16):
            angle = 2*np.pi*longitude/16
            points.append((radius*np.sin(phi)*np.cos(angle), radius*np.sin(phi)*np.sin(angle), radius*np.cos(phi)))
    return np.asarray(points) + centre


def surfaces(shape):
    if isinstance(shape, N.bhkMoppBvTreeShape):
        yield from surfaces(shape.shape)
    elif isinstance(shape, N.bhkListShape):
        for child in shape.sub_shapes:
            yield from surfaces(child)
    elif isinstance(shape, N.bhkTransformShape):
        matrix = np.asarray(shape.transform.get_matrix_33().as_tuple())
        translation = np.array([shape.transform.m_14, shape.transform.m_24, shape.transform.m_34])
        for points, triangles, material, radius in surfaces(shape.shape):
            yield points @ matrix.T + translation, triangles, material, radius
    elif isinstance(shape, N.bhkPackedNiTriStripsShape):
        data = shape.data
        points = np.asarray([p.as_list() for p in data.vertices]) * np.asarray(shape.scale.as_list())[:3]
        triangles = np.asarray([(t.triangle.v_1, t.triangle.v_2, t.triangle.v_3) for t in data.triangles])
        subshapes = data.sub_shapes if data.num_sub_shapes else shape.sub_shapes
        offset = 0
        for sub in subshapes:
            end = offset + sub.num_vertices
            selected = triangles[np.all((triangles >= offset) & (triangles < end), axis=1)] - offset
            yield points[offset:end], selected, int(sub.material.material), .1
            offset = end
        if offset != len(points):
            raise ValueError("packed collision subshape counts differ")
    else:
        if isinstance(shape, N.bhkConvexVerticesShape):
            points = [p.as_list()[:3] for p in shape.vertices]
            radius = shape.radius
        elif isinstance(shape, N.bhkBoxShape):
            d = np.asarray(shape.dimensions.as_list())
            points = [d*np.array([x, y, z]) for x in (-1, 1) for y in (-1, 1) for z in (-1, 1)]
            radius = shape.radius
        elif isinstance(shape, N.bhkSphereShape):
            points = sphere_points(shape.radius)
            radius = 0
        elif isinstance(shape, N.bhkCapsuleShape):
            points = np.concatenate((sphere_points(shape.radius_1, shape.first_point.as_list()),
                                     sphere_points(shape.radius_2, shape.second_point.as_list())))
            radius = 0
        else:
            raise ValueError(f"unsupported collision {type(shape).__name__}")
        vertices, triangles = convex(points)
        yield vertices, triangles, int(shape.material.material), radius


def bake(nif, model, digest):
    bodies = []
    def visit(node, path=()):
        collision = getattr(node, "collision_object", None)
        if collision:
            body = collision.body
            if not isinstance(body, N.bhkRigidBody):
                raise ValueError(f"unsupported body {type(body).__name__}")
            parts = list(surfaces(body.shape))
            count = sum(len(p) for p, _, _, _ in parts)
            triangles = sum(len(t) for _, t, _, _ in parts)
            if not parts or len(parts) > 128 or count > 8192 or triangles > 16384 or len(path) > 16:
                raise ValueError("collision capacity exceeded")
            header = struct.pack("<I16HIII", len(path), *(path+(0,)*(16-len(path))), count, triangles, len(parts))
            points, indices, subshapes = [], [], []
            offset = 0
            for p, t, material, radius in parts:
                if not np.all(np.isfinite(p)) or np.any(t < 0) or np.any(t >= len(p)):
                    raise ValueError("invalid collision geometry")
                points.append(p)
                indices.append(np.column_stack((t+offset, np.zeros(len(t), dtype=int))))
                subshapes.append((int(body.havok_col_filter.layer), len(p), material))
                offset += len(p)
            body_blob = np.concatenate(points).astype('<f4').tobytes() + np.concatenate(indices).astype('<u2').tobytes()
            body_blob += np.asarray(subshapes, dtype='<u4').tobytes()
            bodies.append(header + body_blob)
        if isinstance(node, N.NiNode):
            for index, child in enumerate(node.children):
                if child is not None:
                    visit(child, path+(index,))
    visit(nif.roots[0])
    if not bodies or len(bodies) > 64:
        raise ValueError("unsupported collision body count")
    return struct.pack("<4sII128s32s", b"CCOL", 1, len(bodies), model.lower().encode(), digest) + b"".join(bodies)
