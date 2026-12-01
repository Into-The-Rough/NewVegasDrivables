#!/usr/bin/env python3
"""Check the fuel-cap target against the current serialized NIF and diffuse atlas."""

import argparse
import hashlib
import json
import re
from pathlib import Path

import numpy as np
from PIL import Image
from build_vehicle_onebody import load
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
MODEL = ROOT / 'mod/meshes/drivables/highwayman/highwayman_onebody.nif'
TEXTURE = ROOT / 'mod/textures/drivables/highwayman_body_d.dds'


def hits(meshes, origin, target, dirty):
    direction = target - origin
    direction /= np.linalg.norm(direction)
    result = []
    for mesh in meshes:
        coating = mesh['name'].startswith('DrvDirt')
        if mesh['culled'] and not (dirty and coating):
            continue
        vertices, triangles = mesh['vertices'], mesh['triangles']
        a = vertices[triangles[:, 0]]
        e1, e2 = vertices[triangles[:, 1]] - a, vertices[triangles[:, 2]] - a
        p = np.cross(np.broadcast_to(direction, e2.shape), e2)
        determinant = np.einsum('ij,ij->i', e1, p)
        valid = abs(determinant) > 1e-8
        inverse = np.divide(1, determinant, out=np.zeros_like(determinant), where=valid)
        offset = origin - a
        u = np.einsum('ij,ij->i', offset, p) * inverse
        q = np.cross(offset, e1)
        v = q @ direction * inverse
        distance = np.einsum('ij,ij->i', e2, q) * inverse
        selected = valid & (u >= 0) & (v >= 0) & (u + v <= 1) & (distance > 0)
        for index in np.flatnonzero(selected):
            weights = np.array([1-u[index]-v[index], u[index], v[index]])
            uv = weights @ mesh['uv'][triangles[index]]
            result.append(dict(shape=mesh['name'], distance=float(distance[index]),
                triangle=int(index), uv=uv.tolist()))
    return sorted(result, key=lambda item: item['distance'])


def touches(uv_triangles, center, radius):
    #triangles whose uv area reaches the cap circle
    a, b, c = uv_triangles[:, 0], uv_triangles[:, 1], uv_triangles[:, 2]
    cross = lambda p, q: p[:, 0]*q[:, 1] - p[:, 1]*q[:, 0]
    signs = np.stack([cross(q-p, center-p) for p, q in ((a, b), (b, c), (c, a))], 1)
    area = np.abs(cross(b-a, c-a))
    inside = (area > 1e-14) & (np.all(signs >= 0, axis=1) | np.all(signs <= 0, axis=1))
    nearest = np.full(len(a), np.inf)
    for p, q in ((a, b), (b, c), (c, a)):
        edge = q-p
        t = np.clip(np.einsum('ij,ij->i', center-p, edge) / np.maximum(np.einsum('ij,ij->i', edge, edge), 1e-20), 0, 1)
        nearest = np.minimum(nearest, np.linalg.norm(p + edge*t[:, None] - center, axis=1))
    return inside | (nearest <= radius)


def validate():
    header = (ROOT / 'drivables/HighwaymanFuelCap.h').read_text()
    names = {key: re.search(key + r'\s*=\s*"([^"]+)"', header)[1] for key in ('kShape', 'kCoating')}
    caps = {}
    number = r'([\d.]+)f?\s*/\s*(\d+)'
    for match in re.finditer(r'\{(kShape|kCoating),\s*' + r',\s*'.join([number] * 3) + r'\s*\}', header):
        values = [float(match[i]) / float(match[i + 1]) for i in (2, 4, 6)]
        caps[names[match[1]]] = (np.array(values[:2]), values[2])
    name = names['kShape']
    assert set(caps) == set(names.values()), 'each cap shape needs its own uv'
    center, radius = caps[name]
    model = load(MODEL)
    root = model.roots[0]
    meshes = []
    for shape in root.tree():
        if not isinstance(shape, N.NiTriShape) or not shape.data or not shape.data.num_triangles:
            continue
        matrix = np.array(shape.get_transform(root).as_list())
        vertices = np.array([p.as_tuple() for p in shape.data.vertices])
        uv = np.array([(p.u, p.v) for p in shape.data.uv_sets[0]])
        meshes.append(dict(name=shape.name.decode(), culled=bool(shape.flags & 1),
            vertices=vertices @ matrix[:3, :3] + matrix[3, :3], uv=uv,
            triangles=np.array(shape.data.get_triangles())))
        if shape.name.decode() == name:
            assert not shape.skin_instance, 'body must retain rigid native-pick geometry'
            textures = [p.texture_set.textures[0].decode().replace('\\', '/')
                for p in shape.properties if isinstance(p, N.BSShaderPPLightingProperty)]
            assert TEXTURE.relative_to(ROOT / 'mod').as_posix() in textures
    body = next(mesh for mesh in meshes if mesh['name'] == name)
    coating = next(mesh for mesh in meshes if mesh['name'] == 'DrvDirtBody')
    overlaps = {}
    for mesh in (body, coating):
        own, reach = caps[mesh['name']]
        overlap = touches(mesh['uv'][mesh['triangles']], own, reach)
        selected = np.flatnonzero(overlap)
        assert len(selected) > 0, 'cap UV no longer covers body triangles'
        points = mesh['vertices'][mesh['triangles'][selected]]
        #the atlas island must not be reused on the opposite side or another panel
        assert np.all(points[:, :, 0] < -60) and np.all(points[:, :, 1] > 70)
        assert np.all((points[:, :, 2] > 40) & (points[:, :, 2] < 70))
        overlaps[mesh['name']] = selected.tolist()
    triangles = body['triangles']
    uv_triangles = body['uv'][triangles]

    atlas = np.array(Image.open(TEXTURE).convert('RGB'))
    height, width, _ = atlas.shape
    assert (width, height) == (4096, 4096)
    cx, cy = center * [width, height]
    half = int(radius*width*1.7)+1
    yy, xx = np.mgrid[int(cy)-half:int(cy)+half+1, int(cx)-half:int(cx)+half+1]
    distance = np.sqrt((xx+.5-cx)**2 + (yy+.5-cy)**2)
    patch = atlas[yy, xx].mean(axis=2)
    core = patch[distance < radius*width*.75]
    surround = patch[(distance > radius*width*1.3) & (distance < radius*width*1.6)]
    assert np.quantile(core, .95) < 85, 'target no longer maps the black cap'
    assert surround.mean() > core.mean()+50, 'target no longer isolates the cap from its paint'

    #recover a point from the current UV triangle; no fixed world-space target
    targets = []
    for index in overlaps[name]:
        uv = uv_triangles[index]
        matrix = np.column_stack((uv[1]-uv[0], uv[2]-uv[0]))
        if abs(np.linalg.det(matrix)) < 1e-12:
            continue
        u, v = np.linalg.solve(matrix, center-uv[0])
        if u >= 0 and v >= 0 and u+v <= 1:
            targets.append(np.array([1-u-v, u, v]) @ body['vertices'][triangles[index]])
    assert targets, 'UV center not on the current body'
    target = targets[0]
    rays = []
    for offset in ((0, 500, 0), (-200, 500, 50), (200, 500, 50)):
        origin = target + offset
        clean = hits(meshes, origin, target, False)
        dirty = hits(meshes, origin, target, True)
        physical = [hit for hit in dirty if not hit['shape'].startswith('DrvDirt')]
        assert clean[0]['shape'] == physical[0]['shape'] == name
        assert np.linalg.norm(np.array(physical[0]['uv'])-center) < radius
        assert dirty[0]['shape'] == 'DrvDirtBody', 'recheck coating treatment if asset changes'
        assert 0 < physical[0]['distance']-dirty[0]['distance'] < 1
        own, reach = caps[dirty[0]['shape']]
        assert np.linalg.norm(np.array(dirty[0]['uv'])-own) < reach
        rays.append(dict(offset=offset, clean=clean[0], dirty=dirty[0], physical=physical[0]))
    opposite = hits(meshes, target + (0, -500, 0), target, True)
    for hit in opposite:
        #only the near exterior is relevant; the ray eventually reaches the far cap
        if hit['distance'] >= 400:
            break
        if hit['shape'] in caps:
            own, reach = caps[hit['shape']]
            assert np.linalg.norm(np.array(hit['uv'])-own) > reach
    opposite = [hit for hit in opposite if not hit['shape'].startswith('DrvDirt')][0]
    assert np.linalg.norm(np.array(opposite['uv'])-center) > radius
    return dict(mesh_sha256=hashlib.sha256(MODEL.read_bytes()).hexdigest(),
        texture_sha256=hashlib.sha256(TEXTURE.read_bytes()).hexdigest(), shape=name,
        uv_center=center.tolist(), uv_radius=radius, model_center=target.tolist(),
        overlapping_triangles=overlaps, black_core_mean=float(core.mean()),
        paint_surround_mean=float(surround.mean()), rays=rays, opposite_first=opposite)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--report', type=Path)
    args = parser.parse_args()
    report = validate()
    if args.report:
        args.report.parent.mkdir(parents=True, exist_ok=True)
        args.report.write_text(json.dumps(report, indent=2) + '\n')
    print('Highwayman fuel cap PASS: current DDS black circle, left-only UV island, three clean/dirty rays, opposite-side rejection')
