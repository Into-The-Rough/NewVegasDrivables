from pathlib import Path

from pyffi.formats.nif import NifFormat


MESHES = Path(__file__).resolve().parents[1] / "mod/meshes"
ANIMS = "characters/_male/idleanims/drivables"
#held seat poses, their idle records play once so the clip lasts as long as its sequence
CLIPS = (
	f"{ANIMS}/SpecialIdle_DrvHoverBikeRider",
	f"{ANIMS}/SpecialIdle_DrvVertibirdPilot",
	f"{ANIMS}/SpecialIdle_DrvSmallPlanePilot",
	f"{ANIMS}/SpecialIdle_DrvB29Pilot",
	f"{ANIMS}/SpecialIdle_DrvStuntBiplanePilot",
	f"{ANIMS}/SpecialIdle_DrvChariotRider",
	f"{ANIMS}/SpecialIdle_DrvChariotRiderLeft",
	f"{ANIMS}/SpecialIdle_DrvChariotRiderRight",
	f"{ANIMS}/SpecialIdle_DrvPogoRider",
	"drivables/street_cleaner/SpecialIdle_DrvStreetCleaner",
	"drivables/bucket_loader/SpecialIdle_DrvBucketLoader",
)


def stretch(keys, start, stop):
	if len(keys) < 2 or (keys[0].time, keys[-1].time) == (start, stop):
		return False
	first, last = keys[0].time, keys[-1].time
	for key in keys:
		key.time = start + (key.time - first) * (stop - start) / (last - first)
	return True


def align(path):
	data = NifFormat.Data()
	with path.open("rb") as stream:
		data.read(stream)
	sequence, = data.roots
	end_key, = (key for key in sequence.text_keys.text_keys if key.value == b"end")
	changed = end_key.time != sequence.stop_time
	end_key.time = sequence.stop_time
	for link in sequence.controlled_blocks:
		transform = link.interpolator.data
		for keys in (transform.quaternion_keys, transform.translations.keys, transform.scales.keys):
			changed |= stretch(keys, sequence.start_time, sequence.stop_time)
	if not changed:
		return
	with path.open("wb") as stream:
		data.write(stream)


if __name__ == "__main__":
	for clip in CLIPS:
		align(MESHES / f"{clip}.kf")
