"""Read exported footwork back through the NIF importer and sample sole contacts."""
import configparser
import gzip
import hashlib
import json
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Vector

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import render_hap_horse_rider_composite as comp
from horse_motion_import import install
from horse_riding_preview_frame import SaddleFrame, node_matrix
import horse_motion_grips as grips

install()
bpy.ops.wm.open_mainfile(filepath=str(ROOT / 'build/horse-footwork/fitted.blend'))
horse, rider = bpy.data.objects['Horse'], bpy.data.objects['Rider']
horse.matrix_world = Matrix.Identity(4)
idle = comp.import_kf(horse, str(ROOT / 'mod/meshes/drivables/hap_horse/mtidle.kf'), sample_fps=960)
comp.apply_basis(horse, comp.sample_basis(horse, idle, comp.frame_range(idle)[0]))
idle = comp.import_kf(rider, str(ROOT / 'mod/meshes/characters/_male/idleanims/drivables/horse_pack/SpecialIdle_DrvHorse_Rider_Idle.kf'), sample_fps=960)
comp.apply_basis(rider, comp.sample_basis(rider, idle, comp.frame_range(idle)[0]))
config = configparser.ConfigParser(interpolation=None, strict=False)
config.read(ROOT / 'config/NewVegasDrivables.ini')
saddle = node_matrix(horse, 'DrvHorseSaddle')
attachment = SaddleFrame(saddle, config['Vehicle21'])
attachment.place_rider(rider, saddle)
hands = grips.capture(rider, saddle)
feet = {s: node_matrix(horse, 'Stirrup' + s).inverted() @ comp.bone_point(rider, 'Bip01 Foot.' + s) for s in ('L', 'R')}
points = json.loads((ROOT / 'docs/horse-hoof-research/native-points.json').read_text())
names = ('Bip01 Finger0.L', 'Bip01 Finger0.R', 'Bip01 Toe0.L', 'Bip01 Toe0.R')
samples, report = {}, {}
for name in ('Piaffe', 'SidestepLeft', 'SidestepRight'):
	path = ROOT / 'mod/meshes/drivables/horse_motion/horse/footwork' / (name + '.kf')
	ha = comp.import_kf(horse, str(path), sample_fps=960)
	ra = comp.import_kf(rider, str(ROOT / 'mod/meshes/drivables/horse_motion/rider/footwork' / ('SpecialIdle_DrvHorse_Rider_' + name + '.kf')), sample_fps=960)
	rows, max_error, max_hand_error = [], 0, 0
	for i in range(240):
		for actor, action in ((horse, ha), (rider, ra)):
			a, b = comp.frame_range(action)
			comp.apply_basis(actor, comp.sample_basis(actor, action, a + (b - a) * i / 240))
		attachment.place_rider(rider, node_matrix(horse, 'DrvHorseSaddle'))
		for s in ('L', 'R'):
			target = node_matrix(horse, 'Stirrup' + s) @ feet[s]
			max_error = max(max_error, (comp.bone_point(rider, 'Bip01 Foot.' + s) - target).length)
			wrist = node_matrix(horse, 'DrvHorseSaddle') @ hands[s]['Hand']
			max_hand_error = max(max_hand_error, (comp.bone_point(rider, 'Bip01 Hand.' + s) - wrist.translation).length)
		rows.append({n: {'sole': list(node_matrix(horse, n) @ Vector(points[n]['native']))} for n in names})
	assert max_error < .1 and max_hand_error < .1, (name, max_error, max_hand_error)
	samples[name] = {'name': name, 'path': path.relative_to(ROOT).as_posix(), 'seconds': 1.2,
		'sha256': hashlib.sha256(path.read_bytes()).hexdigest(), 'rows': rows}
	report[name] = {'max_exported_foot_error': max_error, 'max_exported_hand_error': max_hand_error,
		'height_ranges': {n: [min(r[n]['sole'][2] for r in rows), max(r[n]['sole'][2] for r in rows)] for n in names}}
out = ROOT / 'docs/horse-footwork'
out.mkdir(exist_ok=True)
with gzip.GzipFile(filename=str(out / 'samples.json.gz'), mode='wb', mtime=0) as stream:
	stream.write(json.dumps(samples, separators=(',', ':')).encode())
(ROOT / 'build/horse-footwork/readback.json').write_text(json.dumps(report, indent=2))
print(json.dumps(report, indent=2), flush=True)

profiles = []
for name, entry in samples.items():
	windows = []
	for foot in names:
		z = [row[foot]['sole'][2] for row in entry['rows']]
		low, span, peak = min(z), max(z) - min(z), z.index(max(z))
		def height(i):
			return (z[i % 240] - low) / span
		a = peak
		while height(a) > .1:
			a -= 1
		b = a
		while height(b) < .7:
			b += 1
		c = peak
		while height(c) > .2:
			c += 1
		d = c
		while height(d) > .04:
			d += 1
		windows.append([round((v / 240) % 1, 6) for v in (a, b, c, d + 12)])
	profiles.append({'name': name, 'sequence': 'DrvHorseMotion_' + name, 'file': name + '.kf',
		'duration': 1.2, 'loop': True, 'windows': windows, 'path': entry['path'], 'sha256': entry['sha256']})
(out / 'contact-windows.json').write_bytes((json.dumps(profiles, indent=2) + '\n').encode())
