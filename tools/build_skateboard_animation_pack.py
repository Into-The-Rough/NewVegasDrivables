import argparse
import concurrent.futures
import hashlib
import json
import shutil
import subprocess
from collections import Counter
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
PACK = ROOT / "assets/work/skateboard-animation-pack"
FBX_ROOT = PACK / "exported/fbx"
WORK_ROOT = PACK / "retargeted"
MOD_ROOT = ROOT / "mod/meshes/characters/_male/idleanims/drivables/skateboard_pack"
DEPLOY_ROOT = Path("/mnt/d/Modding/VNV/mods/New Vegas Drivables/meshes/characters/_male/idleanims/drivables/skateboard_pack")
BLENDER = Path("/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe")
RETARGET_ROOT = ROOT.parent / "MorbidMotionsFNV"
RETARGETER = RETARGET_ROOT / "tools/retarget_object_root_fbx_to_fnv.py"
FINALIZER = RETARGET_ROOT / "tools/finalize_fnv_kf.py"
VALIDATOR = RETARGET_ROOT / "tools/validate_fnv_kf_pack.py"
SKELETON = ROOT / "assets/work/wheelchair/rider_sources/vanilla_skeleton.nif"
MANNY_REST = PACK / "manny-bind-rest.json"
BODY = ROOT / "assets/work/wheelchair/rider_sources/vanilla_vaultsuit.nif"
ARMOUR = Path("/mnt/d/Modding/VNV/mods/skinned mesh improvement mod/meshes/armor/powdergang/powdergang03.nif")
LEFT_HAND = Path("/mnt/d/Modding/VNV/mods/skinned mesh improvement mod/meshes/characters/_male/lefthand.nif")
RIGHT_HAND = Path("/mnt/d/Modding/VNV/mods/skinned mesh improvement mod/meshes/characters/_male/righthand.nif")


def windows_path(path):
	path = Path(path).resolve()
	parts = path.parts
	if len(parts) >= 4 and parts[:2] == ("/", "mnt") and len(parts[2]) == 1:
		return parts[2].upper() + ":\\" + "\\".join(parts[3:])
	raise ValueError(f"cannot convert to a Windows path: {path}")


def cycle_type(relative):
	name = relative.stem.lower()
	one_shot = (
		"_to_",
		"change_direction",
		"jump_start",
		"hard_land",
		"soft_land",
		"jump_land",
		"_fall_",
		"leave_obstacle",
		"rideon_obstacle",
		"to_stop",
		"to_rail",
	)
	if any(token in name for token in one_shot):
		return "CYCLE_CLAMP"
	looping = ("idle", "pose", "lean", "balance", "turn", "drag", "forward")
	return "CYCLE_LOOP" if any(token in name for token in looping) else "CYCLE_CLAMP"


def sequence_names(paths):
	counts = Counter(path.stem.lower() for path in paths)
	result = {}
	for path in paths:
		base = path.stem
		if base.lower().startswith("as_"):
			base = base[3:]
		sequence = "SpecialIdle_DrvSk_" + base
		if counts[path.stem.lower()] > 1:
			digest = hashlib.sha1(str(path.parent.relative_to(FBX_ROOT)).encode()).hexdigest()[:6]
			sequence += "_" + digest
		if len(sequence.encode("ascii")) > 63:
			digest = hashlib.sha1(str(path.relative_to(FBX_ROOT)).encode()).hexdigest()[:8]
			sequence = sequence.encode("ascii")[:54].decode("ascii") + "_" + digest
		result[path] = sequence
	return result


def require_inputs():
	paths = [BLENDER, RETARGETER, FINALIZER, VALIDATOR, SKELETON, BODY, ARMOUR, LEFT_HAND, RIGHT_HAND, MANNY_REST]
	missing = [str(path) for path in paths if not path.exists()]
	if missing:
		raise FileNotFoundError("missing required input(s):\n" + "\n".join(missing))


def recentre_mode(relative):
	#air poses anchor the body over the board, everything else anchors the stance
	return "pelvis" if "Jump/InAir" in relative.as_posix() else "feet"


def run_clip(source, sequence, force):
	relative = source.relative_to(FBX_ROOT)
	work = WORK_ROOT / relative.with_suffix("")
	output = work / f"{sequence}.kf"
	mod_output = MOD_ROOT / relative.parent / output.name
	deployed_output = DEPLOY_ROOT / relative.parent / output.name
	if not force and output.exists() and output.stat().st_mtime >= source.stat().st_mtime:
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
			"--cycle-type", cycle_type(relative),
			"--ground-mode", "none",
			"--arm-source-ik",
			"--arm-clearance-geometry", windows_path(ARMOUR),
			"--arm-clearance-geometry", windows_path(LEFT_HAND),
			"--arm-clearance-geometry", windows_path(RIGHT_HAND),
			"--source-rest-json", windows_path(MANNY_REST),
			#measured from the stand clips, source ankles ride 0.108m above the bind ankles
			"--source-ground-z-offset", "0.108",
			"--recentre-mode", recentre_mode(relative),
		]
		with (work / "build.log").open("w", encoding="utf-8") as log:
			subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, check=True)
		subprocess.run([
			"python3", str(FINALIZER),
			"--skeleton", str(SKELETON),
			"--input", str(work / "raw.kf"),
			"--output", str(output),
			"--visual-root-to-body",
		], check=True, capture_output=True, text=True)
		status = "built"
	for destination in (mod_output, deployed_output):
		destination.parent.mkdir(parents=True, exist_ok=True)
		shutil.copy2(output, destination)
	return {
		"source": relative.as_posix(),
		"sequence": sequence,
		"cycle_type": cycle_type(relative),
		"ground_mode": "none",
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
	paths = sorted(FBX_ROOT.rglob("*.FBX"))
	if len(paths) != 105:
		raise RuntimeError(f"expected 105 Manny FBXs, found {len(paths)}")
	names = sequence_names(paths)
	results = []
	with concurrent.futures.ThreadPoolExecutor(max_workers=args.workers) as executor:
		futures = {
			executor.submit(run_clip, path, names[path], args.force): path
			for path in paths
		}
		for index, future in enumerate(concurrent.futures.as_completed(futures), 1):
			path = futures[future]
			try:
				result = future.result()
			except Exception as exception:
				print(f"failed: {path.relative_to(FBX_ROOT)}: {exception}", flush=True)
				raise
			results.append(result)
			print(f"{index}/{len(paths)} {result['_status']}: {result['source']}", flush=True)

	validation = PACK / "fnv-validation-report.json"
	subprocess.run([
		"python3", str(VALIDATOR),
		"--input", str(MOD_ROOT),
		"--expected-controls", "53",
		"--output", str(validation),
	], check=True)
	results.sort(key=lambda entry: entry["source"].lower())
	for result in results:
		result.pop("_status")
	manifest = {
		"schema": "drivables-skateboard-fnv-assets-v1",
		"source_animations": len(paths),
		"fnv_animations": len(results),
		"runtime_integration": False,
		"root_policy": "source visual motion transferred from Bip01 NonAccum to pelvis/spine",
		"entries": results,
	}
	(PACK / "fnv-import-manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
	print(f"installed and validated {len(results)} FNV animation assets")


if __name__ == "__main__":
	main()
