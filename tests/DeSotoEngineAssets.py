"""Check engine fit, scene preservation and deterministic final-asset rebuilding."""
import argparse
import hashlib
import json
from pathlib import Path
import sys

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from build_desoto_shared_engine import MESH, PREFIX, OLD, apply, load, N, record, serialise
from validate_desoto_features import coordinates
from validate_desoto import ray_hits


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--candidates', type=Path, default=MESH)
    parser.add_argument('--baseline-manifest', type=Path, required=True)
    parser.add_argument('--report', type=Path, required=True)
    args = parser.parse_args()
    baseline = {e['path']: e['backup'] for e in json.loads(args.baseline_manifest.read_text())['entries']}
    results = {}
    for variant in ('onebody', 'hulk'):
        original = load(Path(baseline[str(MESH / f'desoto_{variant}.nif')]))
        model = load(args.candidates / f'desoto_{variant}.nif')
        canonical = serialise(original)
        root = original.roots[0]
        owner = root if variant == 'hulk' else next(n for n in root.tree() if getattr(n, 'name', None) == b'Body')
        children = list(owner.children)
        shell = next(n for n in children if getattr(n, 'name', None) == b'DeSotoBayShell')
        shell_data = shell.data
        assert apply(original, wreck=variant == 'hulk')
        assert serialise(original) == serialise(model), 'candidate differs from authoring output'
        assert not apply(original, wreck=variant == 'hulk')
        assert serialise(original) == serialise(model), 'second build changed assets'
        owner.num_children = len(children); owner.children.update_size()
        for i, child in enumerate(children): owner.children[i] = child
        shell.data = shell_data
        assert serialise(original) == canonical, 'changes escaped the engine shapes/enclosure data'
        assert (model.version, model.user_version, model.user_version_2) == (original.version, original.user_version, original.user_version_2)
        root = model.roots[0]
        shapes = [s for s in root.tree() if isinstance(s, N.NiTriShape)]
        new = [s for s in shapes if s.name.startswith(PREFIX)]
        assert len(new) == 6 and not any(s.name in OLD for s in shapes)
        parents = {id(c): n for n in root.tree() if isinstance(n, N.NiNode) for c in n.children if c}
        for s in new:
            assert parents[id(s)].name == (b'DeSotoHulk' if variant == 'hulk' else b'Body')
            assert not s.skin_instance and not s.controller and not s.flags & 1 and s.get_transform().is_identity()
            rec = record(s)
            p = np.array(rec['vertices']); t = np.array(rec['triangles']); n = np.array(rec['normals'])
            assert len(p) < 65536 and len(t) < 65536 and t.min() == 0 and t.max() < len(p)
            assert len(set(t.ravel())) == len(p)
            for key in ('vertices', 'normals', 'uv', 'colour'): assert np.isfinite(rec[key]).all()
            assert np.max(abs(np.linalg.norm(n, axis=1)-1)) < 1e-4
            assert np.min(np.linalg.norm(np.cross(p[t[:,1]]-p[t[:,0]],p[t[:,2]]-p[t[:,0]]),axis=1)) > 1e-6
            for vectors in (s.data.tangents, s.data.bitangents):
                assert len(vectors) == len(p) and np.isfinite([v.as_list() for v in vectors]).all()
            assert np.max(np.linalg.norm(p-np.array(s.data.center.as_list()),axis=1)) <= s.data.radius+1e-4
            shader = next(v for v in s.properties if isinstance(v, N.BSShaderPPLightingProperty))
            assert shader.shader_flags_2.sf_2_vertex_colors and not shader.shader_flags.sf_skinned
            for texture in shader.texture_set.textures:
                if texture: assert (ROOT / 'mod' / texture.decode().replace('\\','/')).is_file(), texture
        bay = [s for s in shapes if s.name.startswith(b'DeSotoBay')]
        triangles = np.concatenate([coordinates(s, root)[list(s.data.get_triangles())] for s in bay])
        exterior = [s for s in shapes if (s.name.startswith(b'DeSotoBody') or s.name == b'DeSotoCowlShelf') and not s.name.endswith(b'_Inner')]
        surface = np.concatenate([coordinates(s, root)[list(s.data.get_triangles())] for s in exterior])
        for vertex in np.unique(triangles.reshape(-1,3),axis=0):
            hits = ray_hits(surface, np.array((vertex[0],vertex[1],150)), np.array((0,0,-1)))
            if len(hits) and 150-hits.min() > 60:
                assert vertex[2] < 150-hits.min()+.05, ('engine clips exterior', vertex)
        for x in np.linspace(80,195,24):
            for y in np.linspace(-63,63,27):
                assert np.any(ray_hits(triangles,np.array((x,y,85)),np.array((0,0,-1))) < 65), 'open bay floor'
        results[variant] = dict(bay_triangles_before=2008, bay_triangles_after=sum(s.data.num_triangles for s in bay),
            mesh_triangles_before=sum(s.data.num_triangles for s in original.roots[0].tree() if isinstance(s,N.NiTriShape)),
            mesh_triangles_after=sum(s.data.num_triangles for s in shapes), shapes_before=sum(isinstance(s,N.NiTriShape) for s in original.roots[0].tree()),
            shapes_after=len(shapes), floor_probes=648, sha256=hashlib.sha256((args.candidates / f'desoto_{variant}.nif').read_bytes()).hexdigest(),
            checks=['NIF round trip', 'unrelated scene byte preservation', 'idempotence', 'rigid ownership', 'bonnet/body clearance',
                    'closed bay floor', 'indices/normals/tangents/bounds', 'no degenerate engine triangles', 'texture resolution'])
        print(variant, 'PASS', results[variant]['bay_triangles_after'], 'bay triangles', flush=True)
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(dict(variants=results, game_tested=False,
        broader_validator_limitation='Existing driver-head pose reference hash is stale; engine checks are independent and unaffected.'), indent=2)+'\n')


if __name__ == '__main__':
    main()
