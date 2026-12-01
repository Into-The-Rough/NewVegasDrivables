"""Project actual tilted Corvega needles onto scale marks and preserve every original mesh."""
import argparse
import io
import math
from pathlib import Path
import sys
import numpy as np
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from build_corvega_instruments import N, load, find, install, DIALS, components


def points(shape, root):
    matrix = np.array(shape.get_transform(root).as_list())
    return np.array([v.as_list() for v in shape.data.vertices])@matrix[:3, :3]+matrix[3, :3]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('samples', type=Path)
    parser.add_argument('--before', type=Path, required=True)
    parser.add_argument('--mod', type=Path, default=ROOT/'mod')
    parser.add_argument('--preview', type=Path)
    args = parser.parse_args()
    path = args.mod/'meshes/drivables/corvega/corvega_onebody.nif'
    data, before = load(path), load(args.before)
    root, old_root = data.roots[0], before.roots[0]
    pairs = {}
    def pair(a, b):
        pairs[id(a)] = b
        if isinstance(a, N.NiNode):
            for old, new in zip(a.children, b.children):
                if old is not None:
                    assert new is not None and new.name == old.name
                    pair(old, new)
    pair(old_root, root)
    shapes = 0
    for old in old_root.tree():
        if isinstance(old, N.NiTriBasedGeom):
            current = pairs[id(old)]
            assert current.get_hash() == old.get_hash(), old.name
            assert np.array_equal(points(current, root), points(old, old_root)), old.name
            shapes += 1
        if isinstance(old, N.NiNode):
            current = pairs[id(old)]
            for field in ('translation', 'rotation'):
                assert getattr(current, field).get_hash() == getattr(old, field).get_hash()
            assert current.flags == old.flags and current.scale == old.scale
            if old.collision_object:
                assert current.collision_object.get_hash() == old.collision_object.get_hash()
        if isinstance(old, N.NiTimeController):
            assert any(type(n) is type(old) and n.get_hash() == old.get_hash() for n in root.tree())
    source = find(root, 'CorvegaInstruments')
    connected = components(source.data)
    preview = Image.new('RGB', (7*256, 3*256))
    counts = [0]*3
    for line in args.samples.read_text().splitlines():
        dial, value, angle, expected = line.split()
        index = int(dial)
        name, component, _, _ = DIALS[index]
        mount, pivot, face, needle = [find(root, 'Corvega'+prefix+name) for prefix in ('Mount', 'Dial', 'Face', 'Needle')]
        assert list(mount.children) == [face, pivot] and list(pivot.children) == [needle]
        for node in (mount, pivot, face, needle):
            assert node.controller is None and node.collision_object is None
        assert needle.skin_instance is None and face.skin_instance is None
        assert pivot.flags & 1 and pivot.rotation.is_identity() and pivot.translation.as_list() == [0, 0, 0]
        for shape in (face, needle):
            shader = next(p for p in shape.properties if isinstance(p, N.BSShaderPPLightingProperty))
            assert not shader.shader_flags.sf_skinned
        alpha = next(p for p in face.properties if isinstance(p, N.NiAlphaProperty))
        assert alpha.flags == 4845 and alpha.threshold == 0
        matrix = np.array(mount.get_transform(root).as_list())
        basis, centre = matrix[:3, :3], matrix[3, :3]
        assert np.allclose(basis@basis.T, np.eye(3), atol=1e-6) and np.linalg.det(basis) > .9999
        assert basis[0, 0] > .93 and basis[0, 2] < -.33
        #verify clearance inside the original front cap, using the source triangles
        cap_points = []
        all_points = points(source, root)
        for triangle in connected[component]:
            p = all_points[list(triangle)]
            normal = np.cross(p[1]-p[0], p[2]-p[0])
            if normal@basis[0] < -.99*np.linalg.norm(normal):
                cap_points.extend(p)
        cap_points = (np.array(cap_points)-centre)@basis.T
        assert len(cap_points) == 90 and np.all((cap_points[:, 0] > .029) & (cap_points[:, 0] < .031))
        local_face = (points(face, root)-centre)@basis.T
        radius = np.linalg.norm(local_face[:, 1:], axis=1).max()
        assert radius < np.linalg.norm(cap_points[:, 1:], axis=1).min()*.97
        c, s = math.cos(-float(angle)), math.sin(-float(angle))
        native = np.array([[1, 0, 0], [0, c, s], [0, -s, c]])
        rotated = np.array([v.as_list() for v in needle.data.vertices])@native.T
        assert np.all(rotated[:, 0] < -.024)
        assert np.linalg.norm(rotated[:, 1:], axis=1).max() < radius*.86
        world = rotated@basis+centre
        normal = np.cross(world[1]-world[0], world[2]-world[0])
        assert normal@basis[0] < 0
        #solve the face's authored uv projection in world space, retaining its tilt
        vertices = points(face, root)
        uv = np.array([v.as_list() for v in face.data.uv_sets[0]])
        mapping = np.linalg.lstsq(np.column_stack((vertices, np.ones(len(vertices)))), uv, rcond=None)[0]
        #project the needle back onto the parallel face plane before solving its uv
        on_face = world-rotated[:, 0, None]*basis[0]
        projected = np.column_stack((on_face, np.ones(3)))@mapping
        actual = math.atan2(projected[1, 0]-.5, .5-projected[1, 1])
        expected = math.radians(float(expected))
        assert abs(math.remainder(actual-expected, math.tau)) < 1e-5, (name, value)
        shader = next(p for p in face.properties if isinstance(p, N.BSShaderPPLightingProperty))
        texture = args.mod/shader.texture_set.textures[0].decode().replace('\\', '/')
        image = Image.open(texture).convert('RGBA')
        assert (np.array(image)[:, :, 3] == 0).mean() > .85
        px, py = round(128+102*math.sin(expected)), round(128-102*math.cos(expected))
        assert image.getpixel((px, py))[3] == 255, (name, value, 'missing mark')
        canvas = Image.new('RGB', (256, 256), (32, 30, 25))
        canvas.paste(image, mask=image.getchannel('A'))
        draw = ImageDraw.Draw(canvas)
        draw.polygon([tuple(p*256) for p in projected], fill=(210, 111, 65))
        draw.text((4, 4), value, fill='white')
        preview.paste(canvas, (256*counts[index], 256*index))
        counts[index] += 1
    assert counts == [7, 4, 3]
    install(root)
    stream = io.BytesIO();data.write(stream)
    assert stream.getvalue() == path.read_bytes(), 'not idempotent'
    install(old_root)
    stream = io.BytesIO();before.write(stream)
    assert stream.getvalue() == path.read_bytes(), 'not reproducible from deployed baseline'
    if args.preview:
        preview.save(args.preview)
    print(f'PASS: {shapes} original meshes unchanged, 14 scale marks, native tilt, cap/rim clearance, transparency, collision and controllers')


if __name__ == '__main__':
    main()
