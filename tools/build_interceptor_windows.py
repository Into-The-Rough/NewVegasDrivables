"""Fit the missing panes to the Interceptor's measured window trim."""
import json
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat as N
from build_vehicle_onebody import load, set_bound, new_shape
from build_highwayman_bonnet import detached_data, copy_properties
from build_interceptor_glass import MODEL, ROOT, set_glass_material

REPORT = ROOT / 'assets/work/interceptor/windows_report.json'
#midline of the original side-window trim, in Body coordinates
SIDE = [(-87.1,64.6,99.7),(-82.2,61.7,103),(-78.3,59.66,105.36),
        (-76.9,59.3,105.93),(-75.05,59.05,106.48),(-73.35,58.89,106.85),
        (-71.89,58.76,107.09),(-53.09,57.44,108.99),(-36.87,56.68,110.12),
        (-29.76,56.46,110.39),(-23.33,56.39,110.43),(7.48,56.31,110.33),
        (10.2,56.28,110.2),(11.31,56.38,110.03),(12.28,56.53,109.72),
        (13.53,56.78,109.08),(15.03,57.22,108.14),(17.72,58.11,106.39),
        (23.07,60.12,102.77),(40.64,66.83,91.06),(47.6,69.75,86.1),
        (33,69.8,85.9),(0,69.72,86.5),(-18.37,69.71,86.8),
        (-33.38,69.74,87.4),(-39.55,70.41,88.25),(-47,70.11,89.19),
        (-60.15,69.25,91.48),(-74.16,67.57,95.04),(-79.95,66.78,96.68),
        (-82.58,66.25,97.47),(-85.94,65.35,98.65)]


def clip_x(points, keep_front):
    output = []
    for a, b in zip(points, points[1:] + points[:1]):
        inside_a = (a[0] >= -48) == keep_front
        inside_b = (b[0] >= -48) == keep_front
        if inside_a:
            output.append(a)
        if inside_a != inside_b:
            t = (-48 - a[0]) / (b[0] - a[0])
            output.append(tuple(x + t * (y - x) for x, y in zip(a, b)))
    return output


def pane(model, parent, name, outline, outward, horizontal):
    points = np.array([np.mean(outline, axis=0), *outline])
    triangles = [(0, i + 1, (i + 1) % len(outline) + 1) for i in range(len(outline))]
    normals = np.zeros_like(points)
    for i, (a, b, c) in enumerate(triangles):
        normal = np.cross(points[b] - points[a], points[c] - points[a])
        if np.dot(normal, outward) < 0:
            triangles[i] = (a, c, b)
            normal *= -1
        for index in (a, b, c):
            normals[index] += normal
    normals /= np.linalg.norm(normals, axis=1)[:, None]
    data = N.NiTriShapeData()
    data.num_vertices = len(points); data.has_vertices = data.has_normals = True
    data.vertices.update_size(); data.normals.update_size()
    offset = np.array(parent.translation.as_tuple())
    for v, n, xyz, normal in zip(data.vertices, data.normals, points - offset, normals):
        v.x, v.y, v.z = xyz; n.x, n.y, n.z = normal
    data.num_uv_sets = 1; data.uv_sets.update_size()
    data.num_triangles = len(triangles); data.num_triangle_points = len(triangles) * 3
    data.has_triangles = True; data.triangles.update_size()
    for t, abc in zip(data.triangles, triangles):
        t.v_1, t.v_2, t.v_3 = abc
    data.consistency_flags = 16384; set_bound(data)
    shape = N.NiTriShape(); shape.name = name.encode(); shape.flags = 14
    shape.rotation.set_identity(); shape.scale = 1; shape.data = data
    set_glass_material(shape, model, horizontal)
    parent.add_child(shape)
    return dict(shape=name, parent=parent.name.decode(), triangles=len(triangles),
                minimum=points.min(axis=0).tolist(), maximum=points.max(axis=0).tolist())


def author(model):
    nodes = {n.name.decode(): n for n in model.roots[0].tree() if isinstance(n, N.NiNode)}
    assert not any(getattr(s, 'name', b'') == b'InterceptorGlassDoorFL' for s in model.roots[0].tree())
    rows = []
    for side, sign in (('FL', 1), ('FR', -1)):
        for front, name, owner in ((True, 'Door' + side, 'Door' + side),
                                    (False, 'Quarter' + side[-1], 'Body')):
            outline = [(x, y * sign, z) for x, y, z in clip_x(SIDE, front)]
            rows.append(pane(model, nodes[owner], 'InterceptorGlass' + name,
                             outline, (0, sign, .5), 0))
    return rows


def main():
    from build_interceptor_parts import save, WORK
    model = load(MODEL)
    rows = author(model)
    parts = json.loads((WORK / 'parts_report.json').read_text())
    for row in parts['parts']:
        if row['node'] not in ('DoorFL', 'DoorFR'):
            continue
        source = next(s for s in model.roots[0].tree() if getattr(s, 'name', b'') == ('InterceptorGlass' + row['node']).encode())
        prop_path = ROOT / 'mod/meshes' / row['path']
        prop = load(prop_path)
        assert not any(getattr(s, 'name', b'') == source.name for s in prop.roots[0].tree())
        data = detached_data(source.data, list(source.data.get_triangles()))
        for v in data.vertices:
            v.x -= row['center_offset'][0]; v.y -= row['center_offset'][1]; v.z -= row['center_offset'][2]
        set_bound(data)
        shape = new_shape(source, source.name.decode(), data)
        copy_properties(shape, source, model)
        prop.roots[0].add_child(shape)
        save(prop, prop_path)
        row['shapes'] += 1
    save(model, MODEL)
    (WORK / 'parts_report.json').write_text(json.dumps(parts, indent=2) + '\n')
    REPORT.write_text(json.dumps(rows, indent=2) + '\n')
    print(json.dumps(rows, indent=2))


if __name__ == '__main__':
    main()
