import argparse
import json
from pathlib import Path

from pyffi.formats.nif import NifFormat
from rider_kf import strip_weapon_track

from finalize_motorcycle_rider_kf import copy_link, copy_rotation, load_nif, write
from validate_motorcycle_rider_kf import animation_pose


ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / "assets/work/companion-seats"
DOG_NAME = b"SpecialIdle_DrvDogPassenger"
HUMAN_NAME = b"SpecialIdle_DrvChariotPassenger"
DOG_KF = ROOT / "mod/meshes/creatures/dog/idleanims/drivables/SpecialIdle_DrvDogPassenger.kf"
HUMAN_KF = ROOT / "mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvChariotPassenger.kf"
HUMAN_SKELETON = ROOT / "assets/work/motor_chariot-rider/rider_sources/vanilla_skeleton.nif"
HUMAN_TEMPLATE = ROOT / "mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvChariotRider.kf"


def text_keys(sequence, start, end):
	keys = sequence.text_keys
	keys.num_text_keys = 2
	keys.text_keys.update_size()
	for key, time, value in zip(keys.text_keys, (start, end), (b"start", b"end")):
		key.time = time
		key.value = value


def build_dog():
	data = load_nif(WORK / "dog_sit_source.kf")
	sequence = data.roots[0]
	keys = {key.value.lower(): key.time for key in sequence.text_keys.text_keys}
	start, end = keys[b"startloop"], keys[b"endloop"]
	kept = [link for link in sequence.controlled_blocks if link.node_name != b"Bip01"]
	sequence.num_controlled_blocks = len(kept)
	sequence.controlled_blocks.update_size()
	for slot, link in zip(sequence.controlled_blocks, kept):
		copy_link(slot, link)
		slot.priority = 0 if slot.node_name == b"Bip01 NonAccum" else 90
	#keep the original compressed interpolators and loop only their seated interval
	sequence.name = DOG_NAME
	sequence.start_time = start
	sequence.stop_time = end
	sequence.cycle_type = NifFormat.CycleType.CYCLELOOP
	text_keys(sequence, start, end)
	write(data, str(DOG_KF))
	return {"start": start, "end": end, "controls": len(kept)}


def build_human():
	data = load_nif(HUMAN_TEMPLATE)
	raw = load_nif(WORK / "chariot_passenger.raw.kf")
	sequence = data.roots[0]
	strip_weapon_track(sequence)
	links = {link.node_name: link for link in raw.roots[0].controlled_blocks}
	for link in sequence.controlled_blocks:
		copy_rotation(links[link.node_name].interpolator, link.interpolator, 2.0)
	sequence.name = HUMAN_NAME
	sequence.start_time = 0.0
	sequence.stop_time = 600.0
	sequence.cycle_type = NifFormat.CycleType.CYCLELOOP
	text_keys(sequence, 0.0, 600.0)
	skeleton = load_nif(HUMAN_SKELETON)
	pose = animation_pose(skeleton, sequence)
	toes = [pose(b"Bip01 " + side + b" Toe0")[1][2] for side in (b"L", b"R")]
	root = next(link.interpolator for link in sequence.controlled_blocks
		if link.node_name == b"Bip01 NonAccum")
	#the clone cancels the actor's parent transform; its feet are relative to the seat root
	root.translation.z += 13.0 - sum(toes) / len(toes)
	write(data, str(HUMAN_KF))
	pose = animation_pose(skeleton, sequence)
	return {name.decode(): pose(name)[1] for name in (
		b"Bip01 Pelvis", b"Bip01 Head", b"Bip01 L Hand", b"Bip01 R Hand",
		b"Bip01 L Finger1", b"Bip01 R Finger1", b"Bip01 L Toe0", b"Bip01 R Toe0")}


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--dog-only", action="store_true")
	args = parser.parse_args()
	report = {"dog": build_dog()}
	if not args.dog_only:
		report["human"] = build_human()
	(WORK / "seat_assets.json").write_text(json.dumps(report, indent=2) + "\n")
	print(json.dumps(report, indent=2))


if __name__ == "__main__":
	main()
