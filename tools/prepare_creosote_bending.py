"""Retain vanilla creosote geometry for private, reversible runtime bending."""
import hashlib
import io
import json
from build_roadside_burst import ROOT, BSA, BSAReader, read, N
from make_esp import write_atomic


def main():
    archive = BSAReader(str(BSA))
    report = []
    for suffix in ('Sm', 'Lg'):
        path = f'meshes/clutter/creosotebush/creosotebush{suffix.lower()}.nif'
        blob = archive.extract(path)
        data = read(blob)
        shapes = [o for o in data.get_global_iterator() if isinstance(o, N.NiTriStrips)]
        assert len(shapes) == 1
        shape = shapes[0]
        assert not shape.controller and not shape.skin_instance and not shape.collision_object
        shape.name = ('DrvCreosote' + suffix).encode()
        shape.data.keep_flags = 63
        output = io.BytesIO()
        data.write(output)
        checked = read(output.getvalue())
        copy = next(o for o in checked.get_global_iterator() if isinstance(o, N.NiTriStrips))
        assert [v.as_list() for v in copy.data.vertices] == [v.as_list() for v in shape.data.vertices]
        assert list(copy.data.get_triangles()) == list(shape.data.get_triangles())
        assert copy.data.keep_flags == 63
        write_atomic(ROOT / 'mod' / path, output.getvalue())
        report.append(dict(model=path, source_sha256=hashlib.sha256(blob).hexdigest(),
                           output_sha256=hashlib.sha256(output.getvalue()).hexdigest(),
                           vertices=shape.data.num_vertices, triangles=shape.data.num_triangles))
    write_atomic(ROOT / 'build/creosote_trial_20260913/assets.json', (json.dumps(report, indent=2)+'\n').encode())
    print('Prepared both creosote variants; vertex positions and topology preserved')


if __name__ == '__main__':
    main()
