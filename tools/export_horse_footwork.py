"""Export paired footwork loops with explicit phase markers and fixed actor roots."""
import hashlib
import json
from pathlib import Path

from pyffi.formats.nif import NifFormat as N
from validate_hap_rider_kf import load_nif
from export_horse_motion_assets import write_clip
from expand_horse_motion_imports import expand

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'build/horse-footwork'
OUT = ROOT / 'mod/meshes/drivables/horse_motion'


def main():
	report = []
	for name in ('Piaffe', 'SidestepLeft', 'SidestepRight'):
		rows = json.loads((WORK / (name + '.json')).read_text())
		for actor in ('horse', 'rider'):
			template = OUT / actor / ('mtforward.kf' if actor == 'horse' else 'SpecialIdle_DrvHorse_Rider_Walk.kf')
			data = load_nif(template)
			seq = data.roots[0]
			seq.start_time, seq.stop_time = 0, rows[-1]['time']
			seq.frequency, seq.weight, seq.cycle_type = 1, 1, N.CycleType.CYCLELOOP
			seq.name = ('DrvHorseMotion_' + name).encode()
			for block in seq.controlled_blocks:
				if block.get_node_name() == b'Bip01':
					block.interpolator.data = None
					block.interpolator.translation.x = block.interpolator.translation.y = block.interpolator.translation.z = 0
					block.interpolator.rotation.w = 1
					block.interpolator.rotation.x = block.interpolator.rotation.y = block.interpolator.rotation.z = 0

			seq.text_keys.num_text_keys = 2
			seq.text_keys.text_keys.update_size()
			for key, time, text in zip(seq.text_keys.text_keys, (0, rows[-1]['time']), (b'start', b'end')):
				key.time, key.value = time, text
			intermediate = WORK / (actor + '-' + name + '-template.kf')
			with intermediate.open('wb') as stream:
				data.write(stream)
			output = OUT / actor / 'footwork' / ((name if actor == 'horse' else 'SpecialIdle_DrvHorse_Rider_' + name) + '.kf')
			entry = write_clip(intermediate, output, rows, actor)
			entry['path'] = str(output.relative_to(ROOT))
			actual = load_nif(output).roots[0]
			assert actual.cycle_type == N.CycleType.CYCLELOOP
			assert abs(actual.stop_time - 1.2) < 1e-6
			for block in actual.controlled_blocks:
				name_ = block.get_node_name().decode()
				if name_ in ('Bip01', 'Bip01 NonAccum'):
					continue
				track = block.interpolator.data
				assert track.num_rotation_keys == len(rows)
				first, last = track.quaternion_keys[0].value, track.quaternion_keys[-1].value
				assert max(abs(getattr(first, n) - getattr(last, n)) for n in ('w', 'x', 'y', 'z')) < .0001
			expand(output)
			report.append(entry)
	(WORK / 'exports.json').write_text(json.dumps(report, indent=2))
	print('exported six paired 1.2-second loops; actor roots retained and rotation seams verified')


if __name__ == '__main__':
	main()
