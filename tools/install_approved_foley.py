#!/usr/bin/env python3

import argparse
import configparser
import hashlib
import json
import shutil
import wave
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
DEFAULT_WORKING_SET = ROOT.parent / "DrivablesNVSE-audio-work-foley"
DEFAULT_OUTPUT = ROOT / "mod/sound/fx/drivables/foley"
DEFAULT_MANIFEST = ROOT / "docs/audio/foley_runtime_manifest.json"
VEHICLE_DIR = {
	"apocalyptic_buggy": "apocalyptic",
	"hotrod": "hotrod",
	"old_rusty_car": "rusty",
	"type_736_buggy": "type736",
	"corvega": "corvega",
	"flatbed": "flatbed",
	"highwayman": "highwayman",
	"patrol": "patrol",
	"death_car": "death",
}
EXPECTED_CLIPS = 94
EXPECTED_FILES = 131
VEHICLE_SECTION = {
	"apocalyptic": "Vehicle1",
	"hotrod": "Vehicle2",
	"rusty": "Vehicle7",
	"type736": "Vehicle9",
	"corvega": "Vehicle10",
	"flatbed": "Vehicle11",
	"highwayman": "Vehicle13",
	"patrol": "Vehicle14",
	"death": "Vehicle16",
}
CRASH_TIER = {
	"apocalyptic": "medium", "hotrod": "medium", "rusty": "medium",
	"type736": "medium", "corvega": "large", "flatbed": "truck",
	"highwayman": "medium", "patrol": "medium", "death": "medium",
}
STARTUP_OVERRIDE = {"apocalyptic", "rusty", "type736", "corvega", "patrol", "death"}
DOOR_LAYER = {"rusty", "death"}


def sha256(path):
	digest = hashlib.sha256()
	with path.open("rb") as stream:
		for block in iter(lambda: stream.read(1024 * 1024), b""):
			digest.update(block)
	return digest.hexdigest()


def check_wav(path):
	with wave.open(str(path), "rb") as audio:
		shape = (audio.getnchannels(), audio.getframerate(), audio.getsampwidth(), audio.getcomptype())
	if shape != (1, 44100, 2, "NONE"):
		raise RuntimeError(f"unexpected runtime wav shape {shape}: {path}")


def eligible_vehicles(clip):
	return [VEHICLE_DIR[name] for name in clip["vehicles"] if name in VEHICLE_DIR]


def destinations(clip):
	category = clip["category"]
	name = Path(clip["output"]).name
	vehicles = eligible_vehicles(clip)
	if category == "Crashes":
		if "car_medium" in clip["id"]:
			tier = "medium"
		elif "car_large" in clip["id"]:
			tier = "large"
		elif "truck" in clip["id"]:
			tier = "truck"
		else:
			return []
		return [Path("crashes") / tier / name]
	if category in ("Door open", "Door close"):
		direction = "open" if category == "Door open" else "close"
		return [Path("doors") / vehicle / direction / name for vehicle in vehicles]
	if category == "Door texture":
		return [Path("doors") / vehicle / "layer" / name for vehicle in vehicles]
	if category in ("Lights on", "Lights off"):
		state = "on" if category == "Lights on" else "off"
		return [Path("lights") / vehicle / state / name for vehicle in vehicles]
	if category == "Startup":
		return [Path("startups") / vehicle / name for vehicle in vehicles]
	if category == "Mount / dismount":
		direction = "exit" if "dismount" in clip["id"] else "enter"
		return [Path("mount") / vehicle / direction / name for vehicle in vehicles]
	if category == "Body knocks":
		return [Path("knocks") / vehicle / name for vehicle in vehicles]
	if category.startswith("Hover Bike"):
		return []
	raise RuntimeError(f"unhandled approved category {category}: {clip['id']}")


def runtime_folder(*parts):
	return "Data\\Sound\\fx\\drivables\\foley\\" + "\\".join(parts) + "\\"


def check_config_routes(path):
	config = configparser.ConfigParser(interpolation=None, strict=False)
	config.optionxform = str
	config.read(path, encoding="utf-8-sig")
	for vehicle, section_name in VEHICLE_SECTION.items():
		section = config[section_name]
		door_root = "mount" if vehicle in {"apocalyptic", "type736"} else "doors"
		enter = "enter" if door_root == "mount" else "open"
		exit_name = "exit" if door_root == "mount" else "close"
		expected = {
			"sSndDoorEnter": runtime_folder(door_root, vehicle, enter),
			"sSndDoorExit": runtime_folder(door_root, vehicle, exit_name),
			"sSndLightsOn": runtime_folder("lights", vehicle, "on"),
			"sSndLightsOff": runtime_folder("lights", vehicle, "off"),
			"sSndBodyKnockFolder": runtime_folder("knocks", vehicle),
			"sSndChassisCrashFolder": runtime_folder("crashes", CRASH_TIER[vehicle]),
		}
		if vehicle in STARTUP_OVERRIDE:
			expected["sSndIgnition"] = runtime_folder("startups", vehicle)
			if section.get("bIgnitionOverridesProfile") != "1":
				raise RuntimeError(f"{section_name} does not suppress its donor startup")
		if vehicle in DOOR_LAYER:
			expected["sSndDoorLayer"] = runtime_folder("doors", vehicle, "layer")
		for key, value in expected.items():
			if section.get(key) != value:
				raise RuntimeError(f"{section_name}:{key} expected {value}, found {section.get(key)}")
	for value in config["Vehicle15"].values():
		if "\\foley\\" in value.lower():
			raise RuntimeError("Golf Cart must remain outside the foley integration")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--working-set", type=Path, default=DEFAULT_WORKING_SET)
	parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT)
	parser.add_argument("--manifest", type=Path, default=DEFAULT_MANIFEST)
	parser.add_argument("--include-road-rage-local-test", action="store_true")
	args = parser.parse_args()

	source_manifest = args.working_set / "manifest.json"
	manifest = json.loads(source_manifest.read_text(encoding="utf-8"))
	selected = []
	excluded = []
	for clip in manifest["clips"]:
		targets = destinations(clip)
		if not targets:
			reason = "hover bike handled by its separate final mix" if clip["category"].startswith("Hover Bike") \
				else "Golf Cart deferred"
			excluded.append({"id": clip["id"], "reason": reason})
			continue
		if clip.get("review", {}).get("key") != "approved":
			raise RuntimeError(f"unapproved clip reached runtime selection: {clip['id']}")
		if clip.get("library") == "road_rage" and not args.include_road_rage_local_test:
			raise RuntimeError("Road Rage crashes require --include-road-rage-local-test")
		selected.append((clip, targets))
	if len(selected) != EXPECTED_CLIPS:
		raise RuntimeError(f"expected {EXPECTED_CLIPS} approved clips, found {len(selected)}")

	installed = []
	seen = set()
	for clip, targets in selected:
		source = args.working_set / clip["preview"]
		if not source.is_file():
			raise FileNotFoundError(source)
		actual_hash = sha256(source)
		if actual_hash != clip["output_sha256"]:
			raise RuntimeError(f"audition hash changed for {clip['id']}")
		check_wav(source)
		for relative in targets:
			if relative in seen:
				raise RuntimeError(f"duplicate runtime destination: {relative}")
			seen.add(relative)
			destination = args.output / relative
			destination.parent.mkdir(parents=True, exist_ok=True)
			shutil.copyfile(source, destination)
			if sha256(destination) != actual_hash:
				raise RuntimeError(f"copy verification failed: {destination}")
			installed.append({
				"clip_id": clip["id"],
				"library": clip["library"],
				"source_relative": clip["source_relative"],
				"audition_sha256": actual_hash,
				"runtime_path": str(Path("sound/fx/drivables/foley") / relative).replace("/", "\\"),
			})
	if len(installed) != EXPECTED_FILES:
		raise RuntimeError(f"expected {EXPECTED_FILES} runtime files, installed {len(installed)}")
	check_config_routes(ROOT / "config/NewVegasDrivables.ini")

	record = {
		"schema_version": 1,
		"source_manifest_sha256": sha256(source_manifest),
		"audition_decision": manifest["listening_feedback"]["default_decision"],
		"format": manifest["format"],
		"road_rage_release_status": "local test only; source licence must be cleared before release",
		"selected_clip_count": len(selected),
		"installed_file_count": len(installed),
		"installed": installed,
		"excluded": excluded,
	}
	args.manifest.parent.mkdir(parents=True, exist_ok=True)
	args.manifest.write_text(json.dumps(record, indent=2) + "\n", encoding="utf-8")
	print(f"installed {len(installed)} files from {len(selected)} approved clips")


if __name__ == "__main__":
	main()
