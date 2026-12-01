"""Check needle calibration and preserve the accepted Vertibird cabin and flight rig."""
import argparse
import io
import math
from pathlib import Path
import sys
import numpy as np
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from build_small_plane import N, load, find
from build_vertibird_instruments import DIALS, install


def vertices(shape, root):
    return np.array([(v*shape.get_transform(root)).as_list() for v in shape.data.vertices])


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('samples', type=Path)
    parser.add_argument('--before', type=Path, required=True)
    parser.add_argument('--mod', type=Path, default=ROOT/'mod')
    parser.add_argument('--preview', type=Path)
    args = parser.parse_args()
    path = args.mod/'meshes/drivables/vertibird/vertibird_onebody.nif'
    data = load(path)
    root, before = data.roots[0], load(args.before).roots[0]
    cockpit = find(root, 'VertibirdCockpit')
    assert root.collision_object.get_hash() == before.collision_object.get_hash()
    for old in before.tree():
        if isinstance(old, N.NiTriBasedGeom):
            current = find(root, old.name.decode())
            assert np.allclose(vertices(current, root), vertices(old, before), atol=1e-5), old.name
            if not old.name.startswith(b'VertibirdNeedle'):
                assert current.get_hash() == old.get_hash(), old.name
            else:
                for field in ('normals', 'uv_sets', 'vertex_colors', 'triangles'):
                    assert getattr(current.data, field).get_hash() == getattr(old.data, field).get_hash()
                assert current.properties.get_hash() == old.properties.get_hash()
        if isinstance(old, N.NiTimeController):
            assert any(type(new) is type(old) and new.get_hash() == old.get_hash()
                       for new in root.tree()), type(old).__name__
    preview = Image.new('RGB', (7*256, 4*256))
    counts = [0]*4
    for dial, value, angle, expected in [line.split() for line in args.samples.read_text().splitlines()]:
        index = int(dial)
        name = DIALS[index]
        angle, expected = float(angle), math.radians(float(expected))
        pivot = find(root, 'VertibirdDial'+name)
        needle = find(root, 'VertibirdNeedle'+name)
        face = find(root, 'VertibirdFace'+name)
        assert pivot in cockpit.children and list(pivot.children) == [needle]
        assert pivot.controller is None and pivot.collision_object is None and pivot.flags & 1
        assert np.allclose(pivot.rotation.as_list(), np.eye(3))
        assert pivot.translation.x < face.translation.x
        assert np.allclose(pivot.translation.as_list()[1:], face.translation.as_list()[1:])
        local = np.array([v.as_list() for v in needle.data.vertices])
        tip = local[local[:, 2] == local[:, 2].max()].mean(axis=0)
        c, s = math.cos(-angle), math.sin(-angle)
        native = np.array([[1,0,0],[0,c,s],[0,-s,c]])
        rotated = local@native.T
        normal = np.cross(rotated[1]-rotated[0], rotated[2]-rotated[0])
        assert normal[0] < 0
        tip = native@tip
        points = np.array([[v.y,v.z,1] for v in face.data.vertices])
        uv = np.array([v.as_list() for v in face.data.uv_sets[0]])
        mapping = np.linalg.lstsq(points, uv, rcond=None)[0]
        assert np.allclose(points@mapping, uv, atol=1e-6)
        point = np.array([tip[1],tip[2],1])@mapping
        actual = math.atan2(point[0]-.5,.5-point[1])
        assert abs(math.remainder(actual-expected,math.tau)) < 1e-5, (name,value)
        shader = next(p for p in face.properties if isinstance(p,N.BSShaderPPLightingProperty))
        texture = args.mod/shader.texture_set.textures[0].decode().replace('\\','/')
        image = Image.open(texture).convert('RGB')
        x,y = round(128+100*math.sin(expected)),round(128-100*math.cos(expected))
        assert max(image.getpixel((x,y))) > 100, (name,value,'scale mark')
        draw = ImageDraw.Draw(image)
        draw.line([(128,128),tuple(point*256)], fill=(220,184,120), width=3)
        draw.text((5,5),value,fill='white')
        preview.paste(image,(counts[index]*256,index*256))
        counts[index] += 1
    assert counts == [7,6,5,5]
    install(root)
    buffer = io.BytesIO();data.write(buffer)
    assert buffer.getvalue() == path.read_bytes(), 'builder is not idempotent'
    rebuilt = load(args.before)
    install(rebuilt.roots[0])
    buffer = io.BytesIO();rebuilt.write(buffer)
    assert buffer.getvalue() == path.read_bytes(), 'builder does not reproduce the deployed rig'
    if args.preview:
        preview.save(args.preview)
    print('PASS: 23 scale marks, HUD telemetry, preserved cabin geometry/controllers/collision and idempotent builder')


if __name__ == '__main__':
    main()
