"""Validate the actual native paired loops, roots, phase markers and sampled contacts."""
import gzip
import hashlib
import json
import math
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from validate_hap_rider_kf import load_nif

BASE = ROOT / 'mod/meshes/drivables/horse_motion'
samples = json.load(gzip.open(ROOT / 'docs/horse-footwork/samples.json.gz'))


def vector(v):
	return (v.x, v.y, v.z)


def quaternion(q):
	return (q.w, q.x, q.y, q.z)


for name in ('Piaffe', 'SidestepLeft', 'SidestepRight'):
	for actor in ('horse', 'rider'):
		file = name if actor == 'horse' else 'SpecialIdle_DrvHorse_Rider_' + name
		path = BASE / actor / 'footwork' / (file + '.kf')
		seq = load_nif(path).roots[0]
		assert seq.cycle_type == 0 and seq.start_time == 0 and abs(seq.stop_time - 1.2) < 1e-6
		assert seq.frequency == 1
		keys = {key.value: key.time for key in seq.text_keys.text_keys}
		assert keys[b'm:stride'] == 0 and abs(keys[b'm:stride_half'] - .6) < 1e-6
		template = load_nif(BASE / actor / ('mtforward.kf' if actor == 'horse' else 'SpecialIdle_DrvHorse_Rider_Walk.kf')).roots[0]
		roots = {b.get_node_name(): b.interpolator for b in template.controlled_blocks}
		for block in seq.controlled_blocks:
			bone = block.get_node_name()
			track = block.interpolator.data
			if bone in (b'Bip01', b'Bip01 NonAccum'):
				original = roots[bone]
				assert vector(block.interpolator.translation) == vector(original.translation)
				assert quaternion(block.interpolator.rotation) == quaternion(original.rotation)
				if track:
					assert not track.translations.num_keys or all(vector(k.value) == vector(track.translations.keys[0].value) for k in track.translations.keys)
				continue
			assert track and track.num_rotation_keys == track.translations.num_keys == 145
			assert abs(track.quaternion_keys[-1].time - 1.2) < 1e-6
			for k in track.quaternion_keys:
				q = quaternion(k.value)
				assert all(math.isfinite(v) for v in q) and abs(sum(v*v for v in q) - 1) < .001
			assert math.dist(vector(track.translations.keys[0].value), vector(track.translations.keys[-1].value)) < .001
			assert abs(abs(sum(a*b for a, b in zip(quaternion(track.quaternion_keys[0].value), quaternion(track.quaternion_keys[-1].value)))) - 1) < .001
		if actor == 'horse':
			assert samples[name]['sha256'] == hashlib.sha256(path.read_bytes()).hexdigest()
			assert len(samples[name]['rows']) == 240
print('footwork assets PASS: six looped pairs, fixed roots, finite unit rotations, seamless endpoints, phase markers and sampled source hashes')
