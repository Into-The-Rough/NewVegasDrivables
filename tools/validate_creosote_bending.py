"""Check the production bend on prepared shrubs and render a geometry preview."""
import ctypes as C
import io
import json
import math
import subprocess
import numpy as np
from build_roadside_burst import ROOT, BSA, BSAReader, read, N
from prepare_sagebrush_bending import SOURCE, MODEL, NAMES

WORK = ROOT / 'build/creosote_trial_20260913'


def main():
    WORK.mkdir(parents=True, exist_ok=True)
    bridge = WORK / 'bend.cpp'
    bridge.write_text('''#include "dynamics/CreosoteBend.h"
extern "C" void bend(const float* p,float amount,float angle,float* out,float* jacobian){
 auto s=CreosoteBend::Evaluate({p[0],p[1],p[2]},amount,{std::cos(angle),std::sin(angle),0});
 out[0]=s.position.x;out[1]=s.position.y;out[2]=s.position.z;
 float j[9]={s.lateral,0,s.dx,0,s.lateral,s.dy,0,0,s.dz};
 for(int i=0;i<9;++i)jacobian[i]=j[i];
}
''')
    subprocess.run(['g++', '-std=c++17', '-O2', '-shared', '-fPIC', '-I', str(ROOT), str(bridge), '-o', str(WORK/'bend.so')], check=True)
    library = C.CDLL(str(WORK/'bend.so'))
    pointer = C.POINTER(C.c_float)
    library.bend.argtypes = [pointer, C.c_float, C.c_float, pointer, pointer]

    def bend(vertices, amount, angle):
        result, jacobians = [], []
        for vertex in vertices:
            p = (C.c_float*3)(*vertex); out = (C.c_float*3)(); jacobian = (C.c_float*9)()
            library.bend(p, amount, angle, out, jacobian)
            result.append(list(out)); jacobians.append(list(jacobian))
        return np.array(result), np.array(jacobians).reshape(-1, 3, 3)

    archive = BSAReader(str(BSA)); previews = []; reports = []
    models = [(f'creosote {s}', f'meshes/clutter/creosotebush/creosotebush{s}.nif',
               archive.extract(f'meshes/clutter/creosotebush/creosotebush{s}.nif'), ('DrvCreosote'+s.title(),)) for s in ('sm', 'lg')]
    models.append(('sagebrush', MODEL, SOURCE.read_bytes(), NAMES))
    for suffix, path, blob, names in models:
        original = read(blob); prepared = read((ROOT/'mod'/path).read_bytes())
        sources = [o for o in original.get_global_iterator() if isinstance(o, N.NiTriStrips)]
        copies = [o for o in prepared.get_global_iterator() if isinstance(o, N.NiTriStrips)]
        assert len(sources) == len(copies) == len(names)
        for source, copy, name in zip(sources, copies, names):
            assert copy.name == name.encode() and copy.data.keep_flags == 63
            copy.name = source.name; copy.data.keep_flags = source.data.keep_flags
        a = io.BytesIO(); b = io.BytesIO(); original.write(a); prepared.write(b)
        assert a.getvalue() == b.getvalue(), 'unexpected mesh, texture, material or hierarchy change'
        vertices = np.array([v.as_list() for s in sources for v in s.data.vertices], dtype=np.float32)
        triangles = []; offset = 0; ranges = []
        for s in sources:
            triangles.extend([tuple(i+offset for i in t) for t in s.data.get_triangles()])
            ranges.append((offset, offset+s.data.num_vertices, s.data))
            offset += s.data.num_vertices
        triangles = np.array(triangles)
        edge_a = vertices[triangles[:, 1]]-vertices[triangles[:, 0]]
        edge_b = vertices[triangles[:, 2]]-vertices[triangles[:, 0]]
        rest_normals = np.cross(edge_a, edge_b)
        centers = vertices[triangles].mean(axis=1)
        min_jacobian = 1.; min_area = 1.
        for amount in (0, .1, .35, .7, 1):
            for angle in np.linspace(0, math.tau, 9)[:-1]:
                result, jacobians = bend(vertices, amount, angle)
                assert np.isfinite(result).all() and np.isfinite(jacobians).all()
                assert np.array_equal(result[vertices[:, 2] <= 0], vertices[vertices[:, 2] <= 0])
                assert (result[vertices[:, 2] > 0, 2] > 0).all()
                determinant = np.linalg.det(jacobians)
                assert (determinant > 0).all()
                min_jacobian = min(min_jacobian, float(determinant.min()))
                if amount == 0: assert np.array_equal(result, vertices)
                faces = np.cross(result[triangles[:, 1]]-result[triangles[:, 0]], result[triangles[:, 2]]-result[triangles[:, 0]])
                _, center_j = bend(centers, amount, angle)
                transported = np.linalg.solve(center_j.transpose(0, 2, 1), rest_normals[..., None])[..., 0]
                good = np.linalg.norm(rest_normals, axis=1) > 1e-4
                assert (np.sum(faces[good]*transported[good], axis=1) > 0).all(), 'triangle folds against transported normal'
                ratio = np.linalg.norm(faces[good], axis=1)/np.linalg.norm(rest_normals[good], axis=1)
                min_area = min(min_area, float(ratio.min()))
                for start, end, data in ranges:
                    bound = np.array(data.center.as_list()); radius = data.radius
                    assert (np.linalg.norm(result[start:end]-bound, axis=1) <= radius*2.75).all()
        for amount in (0, .5, 1): previews.append((suffix, amount, bend(vertices, amount, 0)[0], triangles))
        reports.append(dict(variant=suffix, vertices=len(vertices), triangles=len(triangles), minimum_jacobian=min_jacobian, minimum_area_ratio=min_area))
    import matplotlib
    matplotlib.use('Agg')
    import matplotlib.pyplot as plt
    from matplotlib.collections import PolyCollection
    fig, axes = plt.subplots(len(models), 3, figsize=(13, 3.5*len(models)), constrained_layout=True)
    for ax, (suffix, amount, vertices, triangles) in zip(axes.flat, previews):
        ax.add_collection(PolyCollection(vertices[triangles][:, :, [0, 2]], facecolors='#839463', edgecolors='#394632', linewidths=.12, alpha=.45))
        ax.axhline(0, color='#82694c'); ax.set_xlim(-170, 250); ax.set_ylim(-30, 180); ax.set_aspect('equal')
        ax.set_title(f'{suffix}: {amount:.0%} pressure'); ax.set_xlabel('local x'); ax.set_ylabel('height')
    fig.savefig(WORK/'geometry-preview.png', dpi=140)
    (WORK/'geometry-validation.json').write_text(json.dumps(reports, indent=2)+'\n')
    print('PASS: three prepared assets, 120 deformation/angle cases, planted roots, positive Jacobians, face orientation and bounds')


if __name__ == '__main__':
    main()
