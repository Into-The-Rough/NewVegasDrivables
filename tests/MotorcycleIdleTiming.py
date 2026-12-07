from pathlib import Path

from pyffi.formats.nif import NifFormat


import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from align_seat_idle_timing import CLIPS, MESHES


characters = MESHES / "characters"
clips = [(folder, f"{bike}{suffix}") for bike in ("Motorcycle", "Shuriken", "Scrambler")
	for folder, suffix in (("_male", "Rider"), ("_1stperson", "Arms"))]
paths = [characters / folder / "idleanims/drivables" / f"SpecialIdle_Drv{clip}.kf" for folder, clip in clips]
paths += [MESHES / f"{clip}.kf" for clip in CLIPS]
for path in paths:
	data = NifFormat.Data()
	with path.open("rb") as stream:
		data.read(stream)
	sequence, = data.roots
	end_times = [key.time for key in sequence.text_keys.text_keys if key.value == b"end"]
	assert end_times == [sequence.stop_time] == [600.0], (path.name, end_times, sequence.stop_time)
	for link in sequence.controlled_blocks:
		transform = link.interpolator.data
		for keys in (transform.quaternion_keys, transform.translations.keys, transform.scales.keys):
			if len(keys) > 1:
				assert keys[0].time == sequence.start_time and keys[-1].time == sequence.stop_time, (
					path.name, link.get_node_name(), keys[0].time, keys[-1].time)
