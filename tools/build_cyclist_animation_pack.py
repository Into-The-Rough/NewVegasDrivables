import argparse
import concurrent.futures
import json
import shutil
import subprocess
import sys
from pathlib import Path

from finalize_cyclist_shoulders import shoulder_corrections, rebase_shoulders


ROOT = Path(__file__).resolve().parents[1]
PACK = ROOT / "assets/work/cyclist-animation-pack"
FBX_ROOT = PACK / "source/CyclistAnimations/Fbx"
WORK_ROOT = PACK / "retargeted"
MOD_ROOT = ROOT / "mod/meshes/characters/_male/idleanims/drivables/cyclist_pack"
DEPLOY_ROOT = Path("/mnt/d/Modding/VNV/mods/New Vegas Drivables/meshes/characters/_male/idleanims/drivables/cyclist_pack")
BLENDER = Path("/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe")
RETARGET_ROOT = ROOT.parent / "MorbidMotionsFNV"
RETARGETER = RETARGET_ROOT / "tools/retarget_object_root_fbx_to_fnv.py"
FINALIZER = RETARGET_ROOT / "tools/finalize_fnv_kf.py"
VALIDATOR = RETARGET_ROOT / "tools/validate_fnv_kf_pack.py"
SKELETON = ROOT / "assets/work/wheelchair/rider_sources/vanilla_skeleton.nif"
BODY = ROOT / "assets/work/wheelchair/rider_sources/vanilla_vaultsuit.nif"
ARMOUR = Path("/mnt/d/Modding/VNV/mods/skinned mesh improvement mod/meshes/armor/powdergang/powdergang03.nif")
LEFT_HAND = Path("/mnt/d/Modding/VNV/mods/skinned mesh improvement mod/meshes/characters/_male/lefthand.nif")
RIGHT_HAND = Path("/mnt/d/Modding/VNV/mods/skinned mesh improvement mod/meshes/characters/_male/righthand.nif")

#38 mapped bones plus NonAccum
EXPECTED_CONTROLS = 39


def windows_path(path):
	path = Path(path).resolve()
	parts = path.parts
	if len(parts) >= 4 and parts[:2] == ("/", "mnt") and len(parts[2]) == 1:
		return parts[2].upper() + ":\\" + "\\".join(parts[3:])
	raise ValueError(f"cannot convert to a Windows path: {path}")


#exact stems, a substring test once clamped OnBicycle_01_Idle as if it were the
#Onbicycle_01 mount clip, so the seated idle ended after one play
ONE_SHOT_CLIPS = frozenset((
	"onbicycle_01", "startpush_01", "crash_01", "win_01",
	"disappointment_01", "reachdestination_01", "acrobat_02", "acrobat_03",
))


def cycle_type(stem):
	return "CYCLE_CLAMP" if stem.lower() in ONE_SHOT_CLIPS else "CYCLE_LOOP"


def sequence_name(stem):
	base = stem
	if base.lower().startswith("b@"):
		base = base[2:]
	return "SpecialIdle_DrvCy_" + base


def require_inputs():
	paths = [BLENDER, RETARGETER, FINALIZER, VALIDATOR, SKELETON, BODY, ARMOUR, LEFT_HAND, RIGHT_HAND]
	missing = [str(path) for path in paths if not path.exists()]
	if missing:
		raise FileNotFoundError("missing required input(s):\n" + "\n".join(missing))


def run_clip(source, force):
	sequence = sequence_name(source.stem)
	cycle = cycle_type(source.stem[2:] if source.stem.lower().startswith("b@") else source.stem)
	work = WORK_ROOT / sequence.replace("SpecialIdle_DrvCy_", "")
	output = work / f"{sequence}.kf"
	mod_output = MOD_ROOT / output.name
	deployed_output = DEPLOY_ROOT / output.name
	if not force and (work / "raw.kf").exists() and (work / "raw.kf").stat().st_mtime >= source.stat().st_mtime:
		status = "cached"
	else:
		work.mkdir(parents=True, exist_ok=True)
		command = [
			str(BLENDER),
			"-b",
			"--python", windows_path(RETARGETER),
			"--",
			"--source-animation", windows_path(source),
			"--fnv-skeleton", windows_path(SKELETON),
			"--fnv-body", windows_path(BODY),
			"--blend", windows_path(work / "retarget.blend"),
			"--raw-kf", windows_path(work / "raw.kf"),
			"--preview", windows_path(work / "preview.png"),
			"--report", windows_path(work / "retarget_report.json"),
			"--sequence", sequence,
			"--cycle-type", cycle,
			"--ground-mode", "none",
			"--arm-source-ik",
			"--arm-clearance-geometry", windows_path(ARMOUR),
			"--arm-clearance-geometry", windows_path(LEFT_HAND),
			"--arm-clearance-geometry", windows_path(RIGHT_HAND),
			"--recentre-mode", "pelvis",
			"--pin-root-horizontal",
			"--root-vertical-floor",
			#the pack faces 180 from the legacy rider convention, baked here
			"--body-yaw", "180",
		]
		with (work / "build.log").open("w", encoding="utf-8") as log:
			subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, check=True)
		status = "built"
	return {
		"source": source.name,
		"sequence": sequence,
		"cycle_type": cycle,
		"kf": mod_output.relative_to(ROOT).as_posix(),
		"deployed_kf": windows_path(deployed_output),
		"_status": status,
	}


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--workers", type=int, default=4)
	parser.add_argument("--force", action="store_true")
	args = parser.parse_args()
	require_inputs()
	paths = sorted(FBX_ROOT.glob("*.fbx")) + sorted(FBX_ROOT.glob("*.FBX"))
	paths = sorted(set(paths))
	if not paths:
		raise RuntimeError("no cyclist FBXs found")
	results = []
	with concurrent.futures.ThreadPoolExecutor(max_workers=args.workers) as executor:
		futures = {executor.submit(run_clip, path, args.force): path for path in paths}
		for index, future in enumerate(concurrent.futures.as_completed(futures), 1):
			path = futures[future]
			try:
				result = future.result()
			except Exception as exception:
				print(f"failed: {path.name}: {exception}", flush=True)
				raise
			results.append(result)
			print(f"{index}/{len(paths)} {result['_status']}: {result['source']}", flush=True)

	#finalize from raw every time, so a cached build cannot apply the rebase twice
	sys.path.insert(0, str(RETARGET_ROOT / "tools"))
	from finalize_fnv_kf import finalize
	from validate_fnv_kf_pack import validate
	corrections = shoulder_corrections(SKELETON, WORK_ROOT / "OnBicycle_01_Idle/raw.kf")
	checks = []
	for result in sorted(results, key=lambda entry: entry["source"].lower()):
		work = WORK_ROOT / result["sequence"].replace("SpecialIdle_DrvCy_", "")
		output = work / (result["sequence"] + ".kf")
		finalize(SKELETON, work / "raw.kf", output, visual_root_to_body=True)
		rebase_shoulders(output, corrections)
		checks.append(validate(output, EXPECTED_CONTROLS))
	validation = PACK / "fnv-validation-report.json"
	validation.write_text(json.dumps({
		"files": len(checks), "passed": sum(not check["errors"] for check in checks),
		"failed": sum(bool(check["errors"]) for check in checks), "results": checks,
	}, indent=2), encoding="utf-8")
	if any(check["errors"] for check in checks):
		raise ValueError(f"cyclist validation failed: {validation}")
	#the MSBuild post-build event owns deployment and its running-game guard
	for result in results:
		work = WORK_ROOT / result["sequence"].replace("SpecialIdle_DrvCy_", "")
		destination = ROOT / result["kf"]
		destination.parent.mkdir(parents=True, exist_ok=True)
		shutil.copy2(work / destination.name, destination)
	results.sort(key=lambda entry: entry["source"].lower())
	for result in results:
		result.pop("_status")
	manifest = {
		"schema": "drivables-cyclist-fnv-assets-v1",
		"source_animations": len(paths),
		"fnv_animations": len(results),
		"entries": results,
	}
	(PACK / "fnv-import-manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
	print(f"staged and validated {len(results)} FNV cyclist animation assets; deploy with MSBuild")


if __name__ == "__main__":
	main()
