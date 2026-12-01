"""Fit the accepted shared V8 machinery inside the DeSoto's original enclosure."""
import argparse
import base64
import gzip
import io
import json
from pathlib import Path

import numpy as np
from shared_engine_bays import ROOT, SOURCE, N, load, record, replace_data, serialise, fingerprint
from build_vehicle_onebody import new_shape
from build_old_rusty_bonnet import components, cut_data
from make_esp import write_atomic

MESH = ROOT / 'mod/meshes/drivables/desoto'
OLD = {b'DeSotoEngineBlock', b'DeSotoValveCover1', b'DeSotoValveCover-1',
       b'DeSotoRadiator', b'DeSotoBayMetal'}
PREFIX = b'DeSotoBayEngine_'


def subset(rec, triangles):
    used = sorted({v for t in triangles for v in t})
    remap = {old: new for new, old in enumerate(used)}
    return dict(name=rec['name'], triangles=[[remap[v] for v in t] for t in triangles],
                **{key: [rec[key][i] for i in used] for key in ('vertices', 'normals', 'uv', 'colour')})


def enclosure(shape):
    if shape.data.num_triangles == 352:
        return shape.data
    assert shape.data.num_triangles == 820, 'DeSoto enclosure changed; review the new source'
    triangles = []
    for group in components(shape.data):
        points = np.asarray([v.as_list() for v in shape.data.vertices])[list({v for t in group for v in t})]
        span = np.ptp(points, axis=0)
        if span[0] > 100 or span[1] > 100:
            triangles.extend(group)
    assert len(triangles) == 352
    return cut_data(shape.data, triangles)


def machinery(model, template, wreck):
    pack = json.loads(gzip.decompress((SOURCE / 'death_car.json.gz').read_bytes()))
    materials = N.Data()
    materials.read(io.BytesIO(base64.b64decode(pack['materials_nif'])))
    scale = np.array((110, 100, 48)) / np.array((121, 56, 57))
    output = []
    for item in pack['shapes']:
        rec = item['geometry']
        assert fingerprint(rec) == item['output_sha256']
        kind = rec['name'].rsplit('_', 1)[1]
        data = cut_data(template.data, list(template.data.get_triangles()))
        data.has_vertex_colors = True
        data.vertex_colors.update_size()
        shape = new_shape(template, 'DeSotoBayEngine_' + kind, data)
        replace_data(model, shape, rec)
        triangles = []
        for group in components(shape.data):
            points = np.asarray(rec['vertices'])[list({v for t in group for v in t})]
            low, high = points.min(axis=0), points.max(axis=0)
            #retain the fitted desoto enclosure instead of nesting the donor's tub inside it
            wall = kind == 'bay' and (high[2] < 58.1 or high[0] < 62.4 or low[0] > 174
                    or low[1] > 26.5 or high[1] < -26.5 or (high[0] < 69 and low[2] > 100))
            gutter = kind == 'rubber' and high[0] - low[0] > 100
            fastener = kind == 'alloy' and ((high[0] < 69 and low[2] > 100)
                        or ((low[1] > 25.5 or high[1] < -25.5) and low[2] > 100.5))
            if not wall and not gutter and not fastener:
                triangles.extend(group)
        rec = subset(rec, triangles)
        p = (np.asarray(rec['vertices']) - (57, -28, 56)) * scale + (82, -50, 24)
        n = np.asarray(rec['normals']) / scale
        n /= np.linalg.norm(n, axis=1)[:, None]
        rec['vertices'] = p.astype(np.float32).tolist()
        rec['normals'] = n.astype(np.float32).tolist()
        if wreck:
            rec['colour'] = [[r * .45, g * .45, b * .45, a] for r, g, b, a in rec['colour']]
        replace_data(model, shape, rec)
        holder = next(s for s in materials.roots[0].children if s.name.decode() == item['name'])
        shape.num_properties = holder.num_properties
        shape.properties.update_size()
        for i, prop in enumerate(holder.properties):
            shape.properties[i] = prop
        output.append(shape)
    return output


def apply(model, wreck=False):
    root = model.roots[0]
    parent = root if wreck else next(n for n in root.tree() if getattr(n, 'name', None) == b'Body')
    shell = next(n for n in parent.children if getattr(n, 'name', None) == b'DeSotoBayShell')
    assert not shell.skin_instance and shell.get_transform().is_identity()
    existing = [n for n in parent.children if getattr(n, 'name', b'').startswith(PREFIX)]
    original = [n for n in parent.children if getattr(n, 'name', None) in OLD]
    assert (len(existing), len(original)) in ((0, 5), (6, 0)), 'incomplete engine assembly'
    replacement = machinery(model, shell, wreck)
    if existing:
        assert shell.data.num_triangles == 352
        for current, expected in zip(existing, replacement):
            assert current.name == expected.name and fingerprint(record(current)) == fingerprint(record(expected)), 'engine changed since authoring'
        return False
    shell.data = enclosure(shell)
    for shape in original:
        parent.remove_child(shape)
    for shape in replacement:
        parent.add_child(shape)
    return True


def refresh_sidecars():
    from build_car_crush_assets import bake, OUT
    manifest = OUT / 'manifest.json'
    rows = json.loads(manifest.read_text())
    for variant in ('onebody', 'hulk'):
        path = f'meshes\\drivables\\desoto\\desoto_{variant}.nif'
        blob, entries, digest, collision = bake(None, path, [ROOT / 'mod'], rigid_only=True)
        target = OUT / f'drv_desoto_{variant}.ccrush'
        write_atomic(target, blob)
        write_atomic(target.with_suffix('.ccollision'), collision)
        matches = [i for i, row in enumerate(rows) if row['model'].lower().replace('/', '\\') == path.lower()]
        assert len(matches) == 1
        rows[matches[0]] = dict(model=path, source=str(MESH / f'desoto_{variant}.nif'), sha256=digest.hex(),
                               shapes=len(entries), vertices=sum(s[2] for s in entries), bytes=len(blob))
    write_atomic(manifest, (json.dumps(rows, indent=2) + '\n').encode())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, help='candidate directory; omit to update final assets and sidecars')
    args = parser.parse_args()
    output = args.output or MESH
    output.mkdir(parents=True, exist_ok=True)
    for variant in ('onebody', 'hulk'):
        model = load(MESH / f'desoto_{variant}.nif')
        apply(model, wreck=variant == 'hulk')
        write_atomic(output / f'desoto_{variant}.nif', serialise(model))
        shapes = [s for s in model.roots[0].tree() if isinstance(s, N.NiTriShape) and s.name.startswith(b'DeSotoBay')]
        print(variant, sum(s.data.num_triangles for s in shapes), 'bay triangles')
    if not args.output:
        refresh_sidecars()


if __name__ == '__main__':
    main()
