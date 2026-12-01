"""Retain the installed NVMIM sagebrush fixes for reversible vehicle bending."""
import argparse
import hashlib
import io
import json
from pathlib import Path
from build_roadside_burst import ROOT, read, N
from make_esp import write_atomic

SOURCE = Path('/mnt/d/Modding/VNV/mods/New Vegas Mesh Improvement Mod/meshes/landscape/plants/nvsagebrush.nif')
MODEL = 'meshes/landscape/plants/nvsagebrush.nif'
NAMES = ('DrvSagebrush0', 'DrvSagebrush1')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=SOURCE)
    args = parser.parse_args()
    blob = args.source.read_bytes()
    data = read(blob)
    shapes = [o for o in data.get_global_iterator() if isinstance(o, N.NiGeometry)]
    assert len(shapes) == len(NAMES)
    for shape, name in zip(shapes, NAMES):
        assert isinstance(shape, N.NiTriStrips)
        assert not shape.controller and not shape.skin_instance and not shape.collision_object
        assert shape.translation.as_list() == [0, 0, 0] and shape.scale == 1
        assert shape.rotation.as_list() == [[1, 0, 0], [0, 1, 0], [0, 0, 1]]
        assert shape.data.has_normals and shape.data.num_uv_sets == 1
        shape.name = name.encode()
        shape.data.keep_flags = 63
    output = io.BytesIO()
    data.write(output)
    checked = read(output.getvalue())
    copies = [o for o in checked.get_global_iterator() if isinstance(o, N.NiGeometry)]
    for source, copy in zip(shapes, copies):
        assert [v.as_list() for v in source.data.vertices] == [v.as_list() for v in copy.data.vertices]
        assert list(source.data.get_triangles()) == list(copy.data.get_triangles())
        assert copy.data.keep_flags == 63
    write_atomic(ROOT / 'mod' / MODEL, output.getvalue())
    report = dict(model=MODEL, source=str(args.source), source_sha256=hashlib.sha256(blob).hexdigest(),
                  output_sha256=hashlib.sha256(output.getvalue()).hexdigest(),
                  parts=[dict(name=s.name.decode(), vertices=s.data.num_vertices, triangles=s.data.num_triangles) for s in shapes])
    write_atomic(ROOT / 'build/sagebrush_trial_20260913/assets.json', (json.dumps(report, indent=2)+'\n').encode())
    print('Prepared both sagebrush parts; installed geometry and materials preserved')


if __name__ == '__main__':
    main()
