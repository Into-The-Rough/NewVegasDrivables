"""Check original geometry, real scale pixels, native rotation and reproducible fleet NIFs."""
import argparse
import hashlib
import io
import json
import math
from pathlib import Path
import sys
import tempfile
from functools import lru_cache
import numpy as np
from PIL import Image
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
import build_fleet_instruments as builder
from build_fleet_instruments import N, load, find, world_points, components, subset, CARS, FORMULA_MARKS, BUGGY_MARKS


def check_original(before, root, car):
    pairs = {}
    def pair(a, b):
        pairs[id(a)] = b
        if isinstance(a, N.NiNode):
            for old, new in zip(a.children, b.children):
                if old:
                    assert new and old.name == new.name, (car, old.name)
                    pair(old, new)
    pair(before, root)
    shapes = 0
    for old in before.tree():
        if isinstance(old, N.NiNode):
            new = pairs[id(old)]
            assert old.get_transform().get_hash() == new.get_transform().get_hash()
            assert old.flags == new.flags
            if old.collision_object: assert old.collision_object.get_hash() == new.collision_object.get_hash()
        if not isinstance(old, N.NiTriBasedGeom): continue
        new = pairs[id(old)];shapes += 1
        if car == 'buggy' and old.name == b'BuggyBodyLights':
            groups = components(old.data)
            removed = set(groups[8]+groups[9])
            expected, _ = subset(old, [t for t in old.data.get_triangles() if t not in removed])
            assert np.array_equal([v.as_list() for v in expected.vertices], [v.as_list() for v in new.data.vertices])
            assert list(expected.get_triangles()) == list(new.data.get_triangles())
            for expected_set, actual_set in zip(expected.uv_sets, new.data.uv_sets):
                assert np.array_equal([v.as_list() for v in expected_set], [v.as_list() for v in actual_set])
            for name, c in [('Speed', 9), ('Rpm', 8)]:
                needle = find(root, 'Roadbuggy_'+name+'Needle')
                _, ids = subset(old, groups[c])
                mount = find(root, 'Roadbuggy_'+name+'Mount')
                centre = np.array(mount.get_transform(root).as_list())[3, :3]
                expected_points = centre+(world_points(old, before)[ids]-centre)*needle.scale
                assert .8 < needle.scale < 1
                assert np.allclose(world_points(needle, root), expected_points, atol=.00003, rtol=0)
                assert list(needle.data.get_triangles()) == list(subset(old, groups[c])[0].get_triangles())
        elif car == 'formula' and old.name == b'FormulaInterior':
            assert old.data.get_hash() == new.data.get_hash()
            assert old.get_transform().get_hash() == new.get_transform().get_hash()
            old_props = [p for p in old.properties if not isinstance(p, N.BSShaderPPLightingProperty)]
            new_props = [p for p in new.properties if not isinstance(p, N.BSShaderPPLightingProperty)]
            assert [p.get_hash() for p in old_props] == [p.get_hash() for p in new_props]
        else:
            assert old.get_hash() == new.get_hash(), (car, old.name)
            assert np.array_equal(world_points(old, before), world_points(new, root)), (car, old.name)
    return shapes


@lru_cache(maxsize=16)
def printed_plane(source, root, component):
    return builder.plane(source, root, component)


def check_printed_face(old, root, car, d, value, angle):
    if car not in ('buggy', 'formula'): return
    if car == 'buggy':
        source = find(old, 'BuggyBodyLights')
        component = 4 if d['reading'] == 'Speed' else 5
        index = int(round((value-10)/20)) if component == 4 else int(round(value/1000))
        if component == 4 and value in (0, 200): return
        mark = BUGGY_MARKS[d['reading']][index]
    else:
        source = find(old, 'FormulaInterior');component = d['component']
        if component == 60:
            if value not in (0, 1): return
            mark = None
        else:
            index = int(round(value/(1000 if d['reading'] == 'Rpm' else 20)))
            mark = FORMULA_MARKS[component][index]
    centre, basis, radius, ids, local = printed_plane(source, old, component)
    uv = np.array([source.data.uv_sets[0][i].as_list() for i in ids])
    fit = np.linalg.lstsq(np.c_[local[:,1:], np.ones(len(ids))], uv, rcond=None)[0]
    mark_uv = uv.min(0)+(uv.max(0)-uv.min(0))*mark if mark is not None else np.array(d['low_uv' if value == 0 else 'high_uv'])
    yz = (mark_uv-fit[2])@np.linalg.inv(fit[:2])
    mark_world = centre+yz@basis[1:]
    m = np.array(find(root, d['node']+'Mount').get_transform(root).as_list())
    offset = (mark_world-m[3,:3])@m[:3,:3].T
    assert abs(math.remainder(math.atan2(-offset[1],offset[2])-angle, math.tau)) < .00002, (car,d['node'],value,'printed mark alignment')
    shader = next(p for p in source.properties if isinstance(p,N.BSShaderPPLightingProperty))
    im = np.array(Image.open(ROOT/'mod'/shader.texture_set.textures[0].decode().replace('\\','/')).convert('RGB'))
    x,y = (mark_uv*[im.shape[1],im.shape[0]]).astype(int)
    patch = im[max(0,y-3):y+4,max(0,x-3):x+4].astype(float)
    assert patch.max()>130 and patch.min()<170, (car,d['node'],value,'printed tick pixels')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--before', type=Path, required=True)
    parser.add_argument('--samples', type=Path, required=True)
    parser.add_argument('--manifest', type=Path, required=True)
    parser.add_argument('--mod', type=Path, default=ROOT/'mod')
    parser.add_argument('--protected', type=Path)
    args = parser.parse_args()
    rigs = json.loads(args.manifest.read_text())
    samples = [line.split() for line in args.samples.read_text().splitlines()]
    if args.protected:
        for path, expected in json.loads(args.protected.read_text()).items():
            assert hashlib.sha256((ROOT/path).read_bytes()).hexdigest() == expected, path
    with tempfile.TemporaryDirectory() as tmp:
        builder.TEXTURES = Path(tmp)
        builder.textures()
        total = 0
        for car in CARS:
            old_model = load(args.before/f'{car}_onebody.nif')
            path = args.mod/f'meshes/drivables/{car}/{car}_onebody.nif'
            data = load(path);root = data.roots[0];old = old_model.roots[0]
            total += check_original(old, root, car)
            old_ids = {getattr(n, 'name', b'') for n in old.tree()}
            for n in root.tree():
                if not isinstance(n, N.NiAVObject) or n.name in old_ids: continue
                assert n.controller is None and n.collision_object is None
                if isinstance(n, N.NiTriBasedGeom):
                    assert n.skin_instance is None
                    assert np.isfinite(np.array([v.as_list() for v in n.data.vertices])).all()
                    assert np.isfinite(np.array([v.as_list() for v in n.data.normals])).all()
                    if n.name.endswith(b'Housing'):
                        v = np.array([v.as_list() for v in n.data.vertices])
                        for t in n.data.get_triangles():
                            p = v[list(t)]
                            normal = np.cross(p[1]-p[0], p[2]-p[0])
                            radial = p.mean(0);radial[0] = 0
                            assert normal@radial > 0, (car, 'housing winding')
            for i, d in enumerate(rigs[car]):
                pivot = find(root, d['node']);mount = find(root, d['node']+'Mount')
                needle = find(root, d['node']+'Needle')
                assert pivot and mount and needle and pivot.flags & 1 and pivot.rotation.is_identity()
                m = np.array(mount.get_transform(root).as_list());basis, centre = m[:3, :3], m[3, :3]
                assert np.allclose(basis@basis.T, np.eye(3), atol=1e-6) and np.linalg.det(basis)>.9999
                p = np.array([v.as_list() for v in needle.data.vertices])*needle.scale
                tip = p[p[:, 2] > p[:, 2].max()*.8].mean(0)
                assert np.linalg.norm(p[:, 1:], axis=1).max() < d['radius'], (car, 'rim clearance')
                assert abs(tip[1]) < .025, (car, d['node'], 'needle centreline')
                assert tip[2] > 0 and np.isfinite(tip).all()
                for label, index, value, angle in samples:
                    if label != car or int(index) != i: continue
                    a = float(angle);c, s = math.cos(-a), math.sin(-a)
                    check_printed_face(old, root, car, d, float(value), a)
                    native = np.array([[1,0,0],[0,c,s],[0,-s,c]])
                    rotated = tip@native.T
                    observed = math.atan2(-rotated[1], rotated[2])
                    assert abs(math.remainder(observed-a, math.tau))<.007, (car, d['node'], value)
                    face = find(root, d['node']+'Face')
                    if face:
                        shader = next(p for p in face.properties if isinstance(p, N.BSShaderPPLightingProperty))
                        texture = args.mod/shader.texture_set.textures[0].decode().replace('\\','/')
                        im = np.array(Image.open(texture).convert('RGBA'))
                        x,y=round(128+104*math.sin(a)),round(128-104*math.cos(a))
                        patch=im[y-3:y+4,x-3:x+4]
                        assert np.ptp(patch[:,:,3])>200 or np.ptp(patch[:,:,:3])>50, (car,d['node'],value,'missing scale tick')
            assert builder.install(root, car) is None
            stream=io.BytesIO();data.write(stream);assert stream.getvalue()==path.read_bytes(), (car,'idempotence')
            fitted=builder.install(old,car)
            assert fitted == rigs[car], (car,'calibration reproduction')
            stream=io.BytesIO();old_model.write(stream);assert stream.getvalue()==path.read_bytes(), (car,'baseline reproduction')
            print(car, 'preservation, rig and scale checks passed', flush=True)
        for path in builder.TEXTURES.glob('*.dds'):
            actual=args.mod/'textures/drivables/road_instruments'/path.name
            assert path.read_bytes()==actual.read_bytes(), ('texture reproduction',path.name)
        print(total, 'original meshes checked; all eleven models reproduce from their deployed baselines')


if __name__ == '__main__': main()
