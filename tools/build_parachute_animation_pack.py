import argparse
import concurrent.futures
import json
import shutil
import subprocess
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
PACK = ROOT / "assets/work/parachute-animation-pack"
MATRIX_ROOT = PACK / "matrices"
WORK_ROOT = PACK / "retargeted"
MOD_ROOT = ROOT / "mod/meshes/characters/_male/idleanims/drivables/chute_pack"
DEPLOY_ROOT = Path("/mnt/d/Modding/VNV/mods/New Vegas Drivables/meshes/characters/_male/idleanims/drivables/chute_pack")
BLENDER = Path("/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe")
RETARGET_ROOT = ROOT.parent / "MorbidMotionsFNV"
RETARGETER = RETARGET_ROOT / "tools/retarget_object_root_fbx_to_fnv.py"
FINALIZER = RETARGET_ROOT / "tools/finalize_fnv_kf.py"
SKELETON = ROOT / "assets/work/wheelchair/rider_sources/vanilla_skeleton.nif"
BODY = ROOT / "assets/work/wheelchair/rider_sources/vanilla_vaultsuit.nif"

ONE_SHOT_MARKERS = ("_open", "_land", "_end", "jump", "_to_", "_start", "_hook")


def windows_path(path):
	path = Path(path).resolve()
	parts = path.parts
	if len(parts) >= 4 and parts[:2] == ("/", "mnt") and len(parts[2]) == 1:
		return parts[2].upper() + ":\\" + "\\".join(parts[3:])
	raise ValueError(f"cannot convert to a Windows path: {path}")


def cycle_type(stem):
	low = stem.lower()
	return "CYCLE_CLAMP" if any(m in low for m in ONE_SHOT_MARKERS) else "CYCLE_LOOP"


def sequence_name(stem):
	base = stem[3:] if stem.startswith("AS_") else stem
	return "SpecialIdle_DrvChute_" + base


def game_running():
	try:
		out = subprocess.run(["tasklist.exe", "/FI", "IMAGENAME eq FalloutNV.exe"],
			capture_output=True, text=True, timeout=15).stdout
		return "FalloutNV.exe" in out
	except Exception:
		return False


def run_clip(source, force, deploy):
	sequence = sequence_name(source.stem)
	cycle = cycle_type(source.stem)
	work = WORK_ROOT / sequence.replace("SpecialIdle_DrvChute_", "")
	output = work / f"{sequence}.kf"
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
			"--cycle-type", cycle,
			"--ground-mode", "none",
			"--recentre-mode", "pelvis",
			"--pin-root-horizontal",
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
	mod_output = MOD_ROOT / output.name
	mod_output.parent.mkdir(parents=True, exist_ok=True)
	shutil.copy2(output, mod_output)
	if deploy:
		deployed = DEPLOY_ROOT / output.name
		deployed.parent.mkdir(parents=True, exist_ok=True)
		shutil.copy2(output, deployed)
	return {"sequence": sequence, "cycle": cycle, "_status": status}


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--workers", type=int, default=4)
	parser.add_argument("--force", action="store_true")
	args = parser.parse_args()
	sources = sorted(MATRIX_ROOT.glob("*.json"))
	if not sources:
		raise RuntimeError("no matrix sources, run rebuild_parachute_source.py first")
	deploy = not game_running()
	if not deploy:
		print("game running, deploy copy skipped, repo copy still written")
	results = []
	with concurrent.futures.ThreadPoolExecutor(max_workers=args.workers) as executor:
		futures = {executor.submit(run_clip, path, args.force, deploy): path for path in sources}
		for future in concurrent.futures.as_completed(futures):
			result = future.result()
			results.append(result)
			print(f"{result['_status']:6s} {result['sequence']} ({result['cycle']})")
	manifest = PACK / "pack-manifest.json"
	manifest.write_text(json.dumps(sorted(results, key=lambda r: r["sequence"]), indent=1))
	print(f"{len(results)} clips, manifest {manifest}")


if __name__ == "__main__":
	main()
