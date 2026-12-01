"""Check detached geometry against stock artwork and native convex-body requirements."""
import argparse
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from build_roadside_burst import BSA, BSAReader, N, read
from build_vehicle_onebody import set_bound
import numpy as np

def triangles(nif):
    root = nif.roots[0]
    out = set()
    for geom in nif.get_global_iterator():
        if isinstance(geom, N.NiGeometry):
            ps = [(v * geom.get_transform(root)).as_tuple() for v in geom.data.vertices]
            for t in geom.data.get_triangles():
                corners = [tuple(round(c, 2) for c in ps[v]) for v in t]
                first = corners.index(min(corners))
                out.add(tuple(corners[first:] + corners[:first]))
    return out

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--preview', type=Path)
args = parser.parse_args()
archive = BSAReader(str(BSA))
reports = json.loads((ROOT/'docs/ROADSIDE_SIGN_ASSETS.json').read_text())
panels = []
for report in reports:
    if not report['placed_only']:
        continue
    stock = read(archive.extract('meshes/' + report['source'].replace('\\', '/')))
    fallen = read((ROOT/'mod/meshes/drivables/roadside'/f'{report["name"]}.nif').read_bytes())
    sr, fr = stock.roots[0], fallen.roots[0]
    assert fr.collision_object and fr.collision_object.target is fr
    if report['frozen_wires']:
        owners = [o for o in stock.get_global_iterator()
            if isinstance(o, N.NiAVObject) and o.collision_object]
        assert not sr.collision_object and len(owners) == 1
        assert owners[0].name.decode() == report['source_collision_node'] == sr.name.decode() + ' NonAccum'
        #independently reconstruct the frozen visible tree, without calling the asset builder.
        for node in list(sr.tree()):
            if isinstance(node, N.NiAVObject):
                node.controller = None
                for child in list(getattr(node, 'children', [])):
                    if child and child.flags & 1:
                        node.remove_child(child)
    for obj in stock.get_global_iterator():
        if isinstance(obj, N.NiAVObject) and obj is not sr:
            obj.collision_object = None
    if report['wood'] and not report['small_barrier']:
        for geom in stock.get_global_iterator():
            if isinstance(geom, N.NiGeometry):
                for v in geom.data.vertices:
                    v.z = max(v.z, .5)
                set_bound(geom.data)
    for child in sr.children:
        #scaled variants carry the placement scale on the render children, the root stays unit
        child.scale *= report['scale']
        for axis in 'xyz':
            setattr(child.translation, axis, getattr(child.translation, axis) * report['scale'])
    assert fr.scale == 1
    crossing = report['name'].startswith('RRSign')
    if crossing:
        #the arm and the kept signal partition the stock triangles, the arm hangs past x 40
        kept = read((ROOT/'mod/meshes/drivables/roadside'/f'{report["kept"]["name"]}.nif').read_bytes())
        whole, arm, rest = triangles(stock), triangles(fallen), triangles(kept)
        assert len(arm) == 10 and not arm & rest and arm | rest == whole
        assert all(c[0] > 40 * report['scale'] for t in arm for c in t)
        kb = kept.roots[0].collision_object.body
        assert kb.mass == 0 and kb.motion_system == sr.collision_object.body.motion_system == 7
        assert kb.havok_col_filter.layer == sr.collision_object.body.havok_col_filter.layer
        assert kb.shape.num_sub_shapes == 5 and kept.roots[0].name.decode() == report['kept']['marker']
        assert max(v.x for shape in kb.shape.sub_shapes for v in shape.vertices) * 7 < 43 * report['scale']
        assert [p.get_hash() for g in kept.get_global_iterator() if isinstance(g, N.NiGeometry) for p in g.properties] == \
            [p.get_hash() for g in stock.get_global_iterator() if isinstance(g, N.NiGeometry) for p in g.properties]
    else:
        assert [c.get_hash() for c in sr.children] == [c.get_hash() for c in fr.children]
    bodies = [o for o in fallen.get_global_iterator() if isinstance(o, N.bhkRigidBody)]
    assert len(bodies) == 1
    assert not any(isinstance(o, N.NiTimeController) for o in fallen.get_global_iterator())
    if report['frozen_wires']:
        visible = [o for o in fallen.get_global_iterator() if isinstance(o, N.NiGeometry)]
        assert len(visible)==2 and all(not o.flags & 1 for o in visible)
        assert report['mass']==(260 if 'Single02' in report['name'] else 180)
    body = bodies[0]
    if report['small_barrier']:
        expected = {'RoadBlock01': (20,5), 'dlc04boardwalkbarricade01': (12,10),
            'dlc04boardwalkbarricade02': (12,10), 'dlc04boardwalkbarricade03': (12,9)}
        assert (body.mass, body.shape.num_sub_shapes) == expected[report['name']]
        assert report['trimmed_buried_vertices'] == 0 and not report['source_collision_node']
        assert sr.collision_object and sr.collision_object.body.mass == 0
        wood = report['name'] == 'RoadBlock01'
        assert report['wood'] == wood
        material = N.Fallout3HavokMaterial.MATWOOD if wood else N.Fallout3HavokMaterial.MATSHEETMETAL
        assert all(shape.material.material==material for shape in body.shape.sub_shapes)
        gap = np.array([0,0,20/7] if wood else [10/7,0,10/7])
        assert not any(all(n.x*gap[0]+n.y*gap[1]+n.z*gap[2]+n.w <= .001
            for n in shape.normals) for shape in body.shape.sub_shapes)
    assert body.mass == report['mass'] and body.motion_system == 4 and body.quality_type == 3
    assert body.num_constraints == 0
    if crossing:
        assert body.shape.num_sub_shapes == 1 and report['mass'] == round(15 * report['scale'] ** 3)
        assert report['source'] == 'Clutter\\NV_RRSign\\RRSign.NIF' and not report['wood']
        box = report['strike_box']
        assert box[0] < 42 < 233 < box[3] and box[2] < 48 < 57 < box[5]
    assert body.shape.num_sub_shapes == (len(report['hull_vertices']) if report['small_barrier'] or crossing else 4)
    assert body.havok_col_filter.layer == 10 and body.havok_col_filter.flags_and_part_number == 0x40
    inertia = np.array([[getattr(body.inertia, f'm_{r+1}{c+1}') for c in range(3)] for r in range(3)])
    assert np.linalg.eigvalsh(inertia).min() > 0 and np.isfinite(inertia).all()
    for shape in body.shape.sub_shapes:
        assert 4 <= shape.num_vertices <= 64
        points = np.array([[v.x, v.y, v.z] for v in shape.vertices])
        assert np.isfinite(points).all()
        if not report['small_barrier']:
            assert points[:, 2].min() > -.2
        else:
            assert points[:, 2].min() >= (report['bounds'][2]-.25)/7-.001
    mesh = []
    for geom in fallen.get_global_iterator():
        if isinstance(geom, N.NiGeometry):
            ps = np.array([(v * geom.get_transform(fr)).as_tuple() for v in geom.data.vertices])
            mesh.extend(ps[np.array(list(geom.data.get_triangles()))])
    panels.append((report, np.array(mesh)))

audit = json.loads((ROOT/'docs/ROADSIDE_POLE_AUDIT.json').read_text())
assert audit['approved_count'] == 243
assert audit['runtime_variants']==[
    dict(original='00022609',animated='0012761F'),dict(original='0002260A',animated='00127620')]
refs = {r['ref']: r for r in audit['placements']}
assert refs['0015F525']['reasons']
for fid in ('001711EA', '00105A5B', '00105A56', '00105A51', '00105A58', '001711FE', '00171203'):
    assert not refs[fid]['reasons']
for fid in ('0010631F', '00105A52', '00105A5A', '00171200'):
    assert fid not in refs
assert any('nearby-independent-light' in r['reasons'] for r in refs.values())
grounded = ('000BE80B','000F1D4B','000F1D4C','000F1D4D','000CCF68')
assert sum(not r['reasons'] for r in refs.values() if r['base'] not in grounded) == 163
for base, count in (('000BE80B',50),('000F1D4B',2),('000F1D4C',1),('000F1D4D',4),('000CCF68',23)):
    assert sum(not r['reasons'] for r in refs.values() if r['base']==base) == count
assert 'XESP' in refs['00142DC8']['reasons']
for fid in ('00157D47', '00157D45', '000E4222', '000E4220'):
    assert not refs[fid]['reasons']
assert 'outside-mojave' in refs['000FD0DC']['reasons']
assert not any('nearby-functional-reference' in r['reasons'] for r in refs.values())
print('roadside assets PASS: seven poles, four small barriers and three crossing gate arm scales with their kept signals; stock artwork, native dynamic bodies, bounded convex hulls and positive inertia')
print('roadside audit PASS: 163 pole placements unchanged, 57 small barriers, 23 crossing signals; grouped poles, gameplay links and supported neighbours excluded')

if args.preview:
    from PIL import Image, ImageDraw
    image = Image.new('RGB', (320*len(panels), 1400), '#e5e2dc')
    draw = ImageDraw.Draw(image)
    for col, (report, mesh) in enumerate(panels):
        for row, axis in enumerate((0, 1)):
            projected = mesh[:, :, [axis, 2]].copy()
            projected[:, :, 0] += col*320 + 80
            projected[:, :, 1] = row*700 + 660 - projected[:, :, 1]
            for triangle in projected:
                draw.polygon([tuple(v) for v in triangle], fill='#80684b' if report['wood'] else '#677579', outline='#514c44')
            draw.line((col*320, row*700+660, (col+1)*320, row*700+660), fill='green')
            draw.text((col*320+5,row*700+10), report['name'] + (' front' if axis == 0 else ' side'), fill='black')
    image.save(args.preview)
