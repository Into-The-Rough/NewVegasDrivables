"""Verify native needle rotations against DDS marks and preserve the fitted cabin."""
import argparse
import io
import math
from pathlib import Path
import sys
import numpy as np
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from build_desoto_instruments import DIALS, install, N, load, find


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('samples', type=Path)
    parser.add_argument('--before', type=Path, required=True)
    parser.add_argument('--mod', type=Path, default=ROOT/'mod')
    parser.add_argument('--preview', type=Path)
    args = parser.parse_args()
    path = args.mod/'meshes/drivables/desoto/desoto_onebody.nif'
    data, old_data = load(path), load(args.before)
    root, old_root = data.roots[0], old_data.roots[0]
    assert root.collision_object.get_hash() == old_root.collision_object.get_hash()
    pairs = {}
    def pair(old, current):
        pairs[id(old)] = current
        if isinstance(old, N.NiNode):
            for a, b in zip(old.children, current.children):
                if a is not None:
                    assert b is not None and a.name == b.name
                    pair(a, b)
    pair(old_root, root)
    shapes = 0
    for old in old_root.tree():
        if isinstance(old, N.NiTriBasedGeom):
            current = pairs[id(old)]
            assert np.allclose(current.get_transform(root).as_list(), old.get_transform(old_root).as_list(), atol=1e-7)
            if old.name.startswith(b'DeSotoGauge'):
                for field in ('vertices', 'normals', 'triangles', 'vertex_colors'):
                    assert getattr(current.data, field).get_hash() == getattr(old.data, field).get_hash()
                for before, after in zip(old.data.uv_sets[0], current.data.uv_sets[0]):
                    assert after.u == 1-before.u and after.v == before.v
                old_props = list(old.properties)
                new_props = list(current.properties)
                for a, b in zip(old_props, new_props):
                    if isinstance(a, N.BSShaderPPLightingProperty):
                        saved = b.texture_set
                        b.texture_set = a.texture_set
                        assert b.get_hash() == a.get_hash()
                        b.texture_set = saved
                        assert saved.textures[1] == a.texture_set.textures[1]
                    else:
                        assert a.get_hash() == b.get_hash()
            else:
                assert current.get_hash() == old.get_hash(), old.name
            shapes += 1
        if isinstance(old, N.NiTimeController):
            assert any(type(n) is type(old) and n.get_hash() == old.get_hash() for n in root.tree())
        if isinstance(old, N.NiNode):
            current = pairs[id(old)]
            assert current.flags == old.flags
            assert current.translation.get_hash() == old.translation.get_hash(), (old.name, current.translation.as_list(), old.translation.as_list())
            assert current.rotation.get_hash() == old.rotation.get_hash()
            assert current.scale == old.scale
    preview = Image.new('RGB', (7*256, 3*256))
    counts = [0]*3
    original = np.array(Image.open(args.mod/'textures/drivables/desoto_instruments_d.dds').convert('RGB'))
    y, x = np.mgrid[:256, :256]
    outer = (x-128)**2+(y-128)**2 > 90**2
    for line in args.samples.read_text().splitlines():
        dial, value, radians, expected_degrees = line.split()
        index = int(dial)
        name, centre_y, _, _ = DIALS[index]
        face = find(root, 'DeSotoGauge'+str(centre_y))
        pivot = find(root, 'DeSotoDial'+name)
        needle = find(root, 'DeSotoNeedle'+name)
        assert list(pivot.children) == [needle]
        assert pivot.flags & 1 and pivot.controller is None and pivot.collision_object is None
        assert needle.controller is None and needle.collision_object is None and needle.skin_instance is None
        assert all(not prop.shader_flags.sf_skinned for prop in needle.properties if isinstance(prop, N.BSShaderPPLightingProperty))
        assert np.allclose(pivot.rotation.as_list(), np.eye(3))
        assert np.allclose(pivot.translation.as_list(), [42.3, centre_y, 79], atol=1e-5)
        assert all(v.x < 0 for v in needle.data.vertices)
        vertices = np.array([v.as_list() for v in needle.data.vertices])
        c, s = math.cos(-float(radians)), math.sin(-float(radians))
        native = np.array([[1, 0, 0], [0, c, s], [0, -s, c]])
        moved = vertices@native.T+np.array(pivot.translation.as_list())
        assert np.cross(moved[1]-moved[0], moved[2]-moved[0])[0] < 0
        tip = moved[1]
        face_points = np.array([(v*face.get_transform(root)).as_list() for v in face.data.vertices])
        #body has no pose here; project actual world-space vertices through the face's uv mapping
        parent = next(n for n in root.tree() if isinstance(n, N.NiNode) and pivot in n.children)
        point = N.Vector3();point.x, point.y, point.z = tip
        tip = np.array((point*parent.get_transform(root)).as_list())
        points = np.column_stack((face_points[:, 1:3], np.ones(4)))
        uvs = np.array([v.as_list() for v in face.data.uv_sets[0]])
        mapping = np.linalg.lstsq(points, uvs, rcond=None)[0]
        uv = np.array([tip[1], tip[2], 1])@mapping
        expected = math.radians(float(expected_degrees))
        assert abs(math.remainder(math.atan2(uv[0]-.5, .5-uv[1])-expected, math.tau)) < 1e-5
        shader = next(p for p in face.properties if isinstance(p, N.BSShaderPPLightingProperty))
        image = Image.open(args.mod/shader.texture_set.textures[0].decode().replace('\\', '/')).convert('RGB')
        assert np.array_equal(np.array(image)[outer], original[outer]), 'original face marks changed'
        px, py = round(128+102*math.sin(expected)), round(128-102*math.cos(expected))
        assert max(image.getpixel((px, py))) > 100, (name, value)
        draw = ImageDraw.Draw(image)
        draw.polygon([tuple((np.array([v[1], v[2], 1])@mapping)*256) for v in moved], fill=(210, 111, 65))
        draw.text((4, 4), value, fill='white')
        preview.paste(image, (256*counts[index], 256*index))
        counts[index] += 1
    assert counts == [7, 4, 3]
    install(root)
    stream = io.BytesIO();data.write(stream)
    assert stream.getvalue() == path.read_bytes(), 'not idempotent'
    install(old_root)
    stream = io.BytesIO();old_data.write(stream)
    assert stream.getvalue() == path.read_bytes(), 'cannot reproduce from deployed baseline'
    if args.preview:
        preview.save(args.preview)
    print(f'PASS: {sum(counts)} scale marks, {shapes} original meshes, cabin, collision, controllers and reproducible build')


if __name__ == '__main__':
    main()
