"""Compare native needle rotations with the authored face UVs and scale marks."""
import argparse
import math
from pathlib import Path
import sys
import numpy as np
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from build_small_plane import load, find, N
from build_small_plane_cockpit import DIALS


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('samples', type=Path)
    parser.add_argument('--mod', type=Path, default=ROOT/'mod')
    parser.add_argument('--preview', type=Path)
    args = parser.parse_args()
    root = load(args.mod/'meshes/drivables/smallplane/smallplane_onebody.nif').roots[0]
    panel = find(root, 'PlaneInstruments')
    rows = [line.split() for line in args.samples.read_text().splitlines()]
    preview = Image.new('RGB', (7*256, 8*256))
    counts = [0]*4
    for dial, value, angle, expected in rows:
        index = int(dial)
        angle, expected = float(angle), math.radians(float(expected))
        name = DIALS[index][0]
        pivot = find(root, 'PlaneDial'+name)
        assert pivot in panel.children and pivot.controller is None
        assert pivot.collision_object is None
        assert np.allclose(pivot.rotation.as_list(), np.eye(3))
        for lit in (False, True):
            needle = find(root, 'PlaneNeedle'+('Night' if lit else 'Day')+name)
            face = find(root, 'PlaneFace'+name+('Lit' if lit else ''))
            assert needle in pivot.children and needle.controller is None
            assert bool(needle.flags & 1) == lit
            vertices = np.array([v.as_list() for v in needle.data.vertices])
            tip = vertices[vertices[:, 2] == vertices[:, 2].max()].mean(axis=0)
            #0xa59540 writes rows, 0x4b4500 multiplies those rows by the point
            c, s = math.cos(-angle), math.sin(-angle)
            native = np.array([[1, 0, 0], [0, c, s], [0, -s, c]])
            tip = native@tip
            face_points = np.array([[v.y, v.z, 1] for v in face.data.vertices])
            uv = np.array([[v.u, v.v] for v in face.data.uv_sets[0]])
            mapping = np.linalg.lstsq(face_points, uv, rcond=None)[0]
            assert np.allclose(face_points@mapping, uv, atol=1e-6)
            point = np.array([tip[1], tip[2], 1])@mapping
            actual = math.atan2(point[0]-.5, .5-point[1])
            assert abs(math.remainder(actual-expected, math.tau)) < 1e-5, (name, value, actual)
            normal = np.cross(vertices[1]-vertices[0], vertices[2]-vertices[0])
            assert normal[0] < 0 and pivot.translation.x < face.translation.x
            texture = args.mod/'textures/drivables/smallplane'/(name.lower()+('_lit' if lit else '')+'.dds')
            image = Image.open(texture).convert('RGB')
            x, y = round(128+100*math.sin(expected)), round(128-100*math.cos(expected))
            assert max(image.getpixel((x, y))) > 100, (name, value, 'missing scale mark')
            draw = ImageDraw.Draw(image)
            draw.line([(128, 128), tuple(point*256)], fill=(220, 184, 120), width=3)
            draw.text((5, 5), value, fill='white')
            preview.paste(image, (counts[index]*256, (index*2+lit)*256))
        counts[index] += 1
    assert counts == [7, 6, 5, 5]
    if args.preview:
        preview.save(args.preview)
    print('PASS: 23 HUD samples align with native needle transforms and day/night scale marks')


if __name__ == '__main__':
    main()
