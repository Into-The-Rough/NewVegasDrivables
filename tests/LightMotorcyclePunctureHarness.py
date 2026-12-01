"""Exercise the shipped tyre skins with production deformation, including repair."""
import json
import math
import subprocess
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from build_fleet_punctures import selected
from build_truck_puncture import load, validate_wheel

work = ROOT / 'build/light_bike_punctures'
work.mkdir(parents=True, exist_ok=True)
source = work / 'pose.cpp'
source.write_text('''#include "dynamics/TyreDeformation.h"
#include <cstdio>
#include <cstdlib>
int main(int argc, char** argv) {
 if(argc != 6) return 1;
 float radius=std::atof(argv[1]), bead=std::atof(argv[2]), angle=std::atof(argv[3]);
 float contact=std::atof(argv[4]), flat=std::atof(argv[5]);
 for(int i=0; i<TyreDeformation::kSegments; ++i) {
  auto p=TyreDeformation::Segment(i,radius,bead,flat,contact,-std::sin(angle),std::cos(angle));
  std::printf("%.9g %.9g %.9g %.9g\\n",p.x,p.y,p.z,p.scale);
 }
 std::fprintf(stderr,"%.9g",TyreDeformation::Drop(radius,bead,flat));
}
''')
exe = work / 'pose'
subprocess.run(['g++', '-std=c++17', '-O2', '-I' + str(ROOT), str(source), '-o', str(exe)], check=True)
image = Image.new('RGB', (1200, 650), '#e9edf0')
draw = ImageDraw.Draw(image)
report = {}
for row, name in enumerate(('shuriken', 'scrambler')):
    for suffix in ('onebody', 'hulk'):
        root = load(ROOT / f'mod/meshes/drivables/{name}/{name}_{suffix}.nif').roots[0]
        for wheel, shape, fraction, prefix, _ in selected(root, name):
            entry = validate_wheel(wheel, shape, prefix)
            radius, bead = entry['radius'], entry['bead']
            original = np.array([v.as_list() for v in shape.data.vertices])
            normals = np.array([v.as_list() for v in shape.data.normals])
            bind, bind_normals = shape.get_skin_deformation()
            entry['bind_error'] = float(np.max(np.linalg.norm(np.array([v.as_list() for v in bind]) - original, axis=1)))
            assert entry['bind_error'] < .001
            assert np.max(np.linalg.norm(np.array([v.as_list() for v in bind_normals]) - normals, axis=1)) < .001
            fixed = np.hypot(original[:, 0], original[:, 2]) <= bead
            assert fixed.any()
            entry.update(rim_error=0, contact_error=0, poses=0)
            poses = [(0, 1, 0), (0, 1, 1), (0, 0, 1)]
            poses += [(angle, contact, flat) for angle in np.arange(0, 2 * math.pi, math.pi / 8)
                      for contact, flat in ((1, 1), (.5, .5))]
            poses.append((1.3, 1, 0))
            for index, (angle, contact, flat) in enumerate(poses):
                result = subprocess.run([str(exe), str(radius), str(bead), str(angle), str(contact), str(flat)],
                                        check=True, capture_output=True, text=True)
                transforms = np.array([list(map(float, line.split())) for line in result.stdout.splitlines()])
                assert transforms.shape == (16, 4)
                for bone, (x, y, z, scale) in zip(list(shape.skin_instance.bones)[1:], transforms):
                    bone.translation.x, bone.translation.y, bone.translation.z = x, y, z
                    bone.scale = scale
                vertices, _ = shape.get_skin_deformation()
                points = np.array([v.as_list() for v in vertices])
                assert np.isfinite(points).all()
                error = np.linalg.norm(points - original, axis=1)
                entry['rim_error'] = max(entry['rim_error'], float(error[fixed].max()))
                assert entry['rim_error'] < .001
                assert wheel.scale == 1 and shape.skin_instance.bones[0].scale == 1
                if flat == 0:
                    assert error.max() < .001
                c, s = math.cos(angle), math.sin(angle)
                rotated = points @ np.array([[c, 0, -s], [0, 1, 0], [s, 0, c]])
                drop = float(result.stderr)
                if flat == 1 and contact == 1:
                    penetration = max(0, -rotated[:, 2].min() - (radius - drop))
                    entry['contact_error'] = max(entry['contact_error'], float(penetration))
                    assert penetration < 1.5
                    assert error.max() > (radius - bead) * .5, 'rubber did not collapse'
                if index < 3 and wheel.name == b'WheelFL' and suffix == 'onebody':
                    left, top, scale = index * 400, row * 325, 5
                    height = radius - drop if contact else radius
                    ground = top + 295
                    draw.text((left + 12, top + 12), name + (' / inflated', ' / punctured', ' / unloaded')[index], fill='black')
                    draw.line((left + 15, ground, left + 385, ground), fill='#af8029', width=2)
                    geometry = [(rotated, list(shape.data.get_triangles()), '#48515a')]
                    for child in wheel.children:
                        if hasattr(child, 'data') and hasattr(child.data, 'vertices') and child is not shape:
                            assert not child.skin_instance
                            geometry.append((np.array([v.as_list() for v in child.data.vertices]), child.data.get_triangles(), '#a6acb2'))
                    for verts, triangles, color in geometry:
                        for tri in sorted(triangles, key=lambda t: verts[list(t), 1].mean()):
                            draw.polygon([(left + 200 + verts[i, 0] * scale, ground - (verts[i, 2] + height) * scale)
                                          for i in tri], fill=color, outline='#69727b')
                entry['poses'] += 1
            report[f'{name}/{suffix}/{wheel.name.decode()}'] = entry
            print(name, suffix, wheel.name.decode(), entry['poses'], 'poses, fixed rim and repair passed', flush=True)
output = ROOT / 'assets/work/new_bikes'
(output / 'puncture_report.json').write_text(json.dumps(report, indent=2) + '\n')
image.save(output / 'puncture-preview.png')
