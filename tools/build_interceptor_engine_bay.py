"""Enclose the Interceptor engine compartment without replacing its engine."""
import json
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat as N
from build_vehicle_onebody import load, new_shape, set_bound
from build_highwayman_bonnet import copy_properties
from validate_desoto import ray_hits

ROOT = Path(__file__).resolve().parents[1]
MODEL = ROOT / 'mod/meshes/drivables/interceptor/interceptor_onebody.nif'
REPORT = ROOT / 'assets/work/interceptor/engine_bay_report.json'
NAME = 'InterceptorBayShell'


def author(model):
    root = model.roots[0]
    assert not any(getattr(s, 'name', b'') == NAME.encode() for s in root.tree()), 'bay already authored'
    body = next(n for n in root.tree() if getattr(n, 'name', b'') == b'Body')
    source = next(s for s in body.children if getattr(s, 'name', b'') == b'InterceptorExterior')
    exterior = []
    for shape in root.tree():
        if getattr(shape, 'name', b'') not in (b'InterceptorExterior', b'InterceptorExterior_Hood'):
            continue
        v = np.array([(p * shape.get_transform(root)).as_tuple() for p in shape.data.vertices])
        exterior.extend(v[np.array(list(shape.data.get_triangles()))])
    exterior = np.array(exterior)

    def lid(x, y):
        heights = 150 - ray_hits(exterior, np.array((x, y, 150)), np.array((0, 0, -1)))
        heights = heights[(heights > 65) & (heights < 95)]
        assert len(heights), (x, y, 'missing bonnet/fender surface')
        return float(heights.max() - 1.2)

    vertices, normals, uvs, triangles, pieces = [], [], [], [], []

    def solid(label, outline, thickness):
        outline = np.array(outline, dtype=float)
        points = np.concatenate((outline, outline + thickness))
        center = points.mean(axis=0)
        count = len(outline)
        faces = [list(range(count)), list(range(count, count * 2))]
        faces += [[i, (i + 1) % count, (i + 1) % count + count, i + count] for i in range(count)]
        start = len(triangles)
        for face in faces:
            coords = points[face]
            midpoint = coords.mean(axis=0)
            axes = np.argsort(np.ptp(coords, axis=0))[-2:]
            low = coords[:, axes].min(axis=0); span = np.maximum(np.ptp(coords[:, axes], axis=0), .001)
            for a, b in zip(coords, np.roll(coords, -1, axis=0)):
                tri = np.array((midpoint, a, b))
                normal = np.cross(a - midpoint, b - midpoint)
                if np.linalg.norm(normal) < 1e-6:
                    continue
                if np.dot(normal, midpoint - center) < 0:
                    tri = tri[[0, 2, 1]]; normal *= -1
                normal /= np.linalg.norm(normal)
                index = len(vertices)
                vertices.extend(tri); normals.extend([normal] * 3)
                #reuse the unmarked weathered-metal patch of the source exterior atlas
                uvs.extend((.245 + .205 * uv[0], .505 + .18 * uv[1]) for uv in (tri[:, axes] - low) / span)
                triangles.append((index, index + 1, index + 2))
        pieces.append(dict(name=label, triangles=len(triangles) - start,
                           minimum=points.min(axis=0).tolist(), maximum=points.max(axis=0).tolist()))

    solid('undertray', [(87,-46,31),(160,-46,31),(160,46,31),(87,46,31)], (0,0,-1.2))
    solid('front undertray', [(160,-46,31),(192,-46,47),(192,46,47),(160,46,31)], (0,0,-1.2))
    ys = (-66,-46,-20,0,20,46,66)
    for a, b in zip(ys, ys[1:]):
        solid('firewall', [(88,a,30),(88,b,30),(68,b,lid(68,b)),(68,a,lid(68,a))], (.8,0,0))
        solid('front apron', [(190,a,45),(190,b,45),(190,b,lid(190,b)),(190,a,lid(190,a))], (.8,0,0))
    stations = (68,86,100,120,140,160,180,190)
    for side in (-1, 1):
        inner, outer = 45 * side, 66 * side
        top = [(x, inner, lid(x,inner)) for x in stations]
        solid('inner wing', [(88,inner,30),(160,inner,30),(190,inner,45),*reversed(top)], (0,.8*side,0))
        for a, b in zip(stations, stations[1:]):
            solid('fender ledge', [(a,inner,lid(a,inner)),(b,inner,lid(b,inner)),
                                  (b,outer,lid(b,outer)),(a,outer,lid(a,outer))], (0,0,-.8))
    data = N.NiTriShapeData()
    data.num_vertices = len(vertices); data.has_vertices = data.has_normals = True
    data.vertices.update_size(); data.normals.update_size()
    for v, n, xyz, normal in zip(data.vertices, data.normals, vertices, normals):
        v.x,v.y,v.z = xyz; n.x,n.y,n.z = normal
    data.num_uv_sets = 1; data.uv_sets.update_size()
    for uv, pair in zip(data.uv_sets[0], uvs):
        uv.u,uv.v = pair
    data.num_triangles = len(triangles); data.num_triangle_points = len(triangles) * 3
    data.has_triangles = True; data.triangles.update_size()
    for t, abc in zip(data.triangles, triangles):
        t.v_1,t.v_2,t.v_3 = abc
    data.consistency_flags = 16384; set_bound(data)
    shape = new_shape(source, NAME, data)
    copy_properties(shape, source, model)
    shape.update_tangent_space()
    body.add_child(shape)
    return dict(shape=NAME, parent='Body', triangles=len(triangles), pieces=pieces,
                material='source exterior weathered-metal patch',
                firewall_lower_x=88, firewall_upper_x=68, inner_wing_y=45,
                floor_z=31, original_engine_preserved=True)


def main():
    model = load(MODEL)
    report = author(model)
    with MODEL.open('wb') as stream:
        model.write(stream)
    REPORT.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
