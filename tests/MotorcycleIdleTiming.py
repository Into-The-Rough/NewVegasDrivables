from pathlib import Path

from pyffi.formats.nif import NifFormat


characters = Path(__file__).resolve().parents[1] / "mod/meshes/characters"
for bike in ("Motorcycle", "Shuriken", "Scrambler"):
	for folder, suffix in (("_male", "Rider"), ("_1stperson", "Arms")):
		path = characters / folder / "idleanims/drivables" / f"SpecialIdle_Drv{bike}{suffix}.kf"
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
