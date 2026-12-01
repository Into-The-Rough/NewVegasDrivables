import argparse
import io
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

from pyffi.formats.nif import NifFormat
from add_kf_blend_keys import add_blend_keys


ROOT = Path(__file__).resolve().parents[1]
PACK = ROOT / "assets/work/parachute-animation-pack"
SOURCE = PACK / "matrices/AS_Parachute_Open_Normal_Start.json"
WORK = PACK / "retargeted/Parachute_Crouch_Loop"
MOD_ROOT = ROOT / "mod/meshes/characters/_male/idleanims/drivables/chute/crouch"
DEPLOY_ROOT = Path("/mnt/d/Modding/VNV/mods/New Vegas Drivables/meshes/characters/_male/idleanims/drivables/chute/crouch")
BLENDER = Path("/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe")
RETARGET_ROOT = ROOT.parent / "MorbidMotionsFNV"
RETARGETER = RETARGET_ROOT / "tools/retarget_object_root_fbx_to_fnv.py"
FINALIZER = RETARGET_ROOT / "tools/finalize_fnv_kf.py"
SKELETON = ROOT / "assets/work/wheelchair/rider_sources/vanilla_skeleton.nif"
BODY = ROOT / "assets/work/wheelchair/rider_sources/vanilla_vaultsuit.nif"
SEQUENCE = "SpecialIdle_DrvChute_Parachute_Crouch_Loop"
GROUPS = ("JumpLoop", "JumpLoopForward", "JumpLoopBackward", "JumpLoopLeft", "JumpLoopRight")
POSE_FRAME = 30
HOLD_FRAMES = 61
BLEND_FRAMES = 6

sys.path.insert(0, str(RETARGET_ROOT / "tools"))
from validate_fnv_kf_pack import validate as validate_fnv_kf


def windows_path(path):
	path = Path(path).resolve()
	parts = path.parts
	if len(parts) >= 4 and parts[:2] == ("/", "mnt") and len(parts[2]) == 1:
		return parts[2].upper() + ":\\" + "\\".join(parts[3:])
	raise ValueError(f"cannot convert to a Windows path: {path}")


def game_running():
	try:
		out = subprocess.run(["tasklist.exe", "/FI", "IMAGENAME eq FalloutNV.exe"],
			capture_output=True, text=True, timeout=15).stdout
		return "FalloutNV.exe" in out
	except Exception:
		return False


def load_kf(path):
	data = NifFormat.Data()
	with path.open("rb") as stream:
		data.inspect(stream)
		stream.seek(0)
		data.read(stream)
	return data


def write_source():
	source = json.loads(SOURCE.read_text(encoding="utf-8"))
	if source["fps"] != 30 or len(source["frames"]) <= POSE_FRAME:
		raise RuntimeError("unexpected parachute donor timing")
	frames = [source["frames"][POSE_FRAME]] * HOLD_FRAMES
	output = WORK / "source.json"
	output.parent.mkdir(parents=True, exist_ok=True)
	output.write_text(json.dumps({
		"action": "AS_Parachute_Crouch_Loop",
		"fps": source["fps"],
		"rest": source["rest"],
		"frames": frames,
	}), encoding="utf-8")
	return output, len(frames)


def retarget(source):
	raw = WORK / "raw.kf"
	base = WORK / f"{SEQUENCE}.kf"
	with (WORK / "build.log").open("w", encoding="utf-8") as log:
		subprocess.run([
			str(BLENDER), "-b", "--python", windows_path(RETARGETER), "--",
			"--source-animation", windows_path(source),
			"--fnv-skeleton", windows_path(SKELETON),
			"--fnv-body", windows_path(BODY),
			"--blend", windows_path(WORK / "retarget.blend"),
			"--raw-kf", windows_path(raw),
			"--preview", windows_path(WORK / "preview.png"),
			"--report", windows_path(WORK / "retarget_report.json"),
			"--sequence", SEQUENCE,
			"--cycle-type", "CYCLE_LOOP",
			"--ground-mode", "none",
			"--recentre-mode", "pelvis",
			"--pin-root-horizontal",
		], stdout=log, stderr=subprocess.STDOUT, check=True)
	subprocess.run([
		"python3", str(FINALIZER),
		"--skeleton", str(SKELETON),
		"--input", str(raw),
		"--output", str(base),
		"--visual-root-to-body",
	], check=True, capture_output=True, text=True)
	return base


def write_variants(base):
	outputs = []
	for group in GROUPS:
		data = load_kf(base)
		data.roots[0].name = group.encode("ascii")
		output = WORK / "variants" / f"{group}.kf"
		output.parent.mkdir(parents=True, exist_ok=True)
		with output.open("wb") as stream:
			data.write(stream)
		add_blend_keys(output, BLEND_FRAMES)
		outputs.append(output)
	return outputs


def write_hang_variants():
	outputs = []
	for group in GROUPS:
		output = WORK / "hang" / f"{group}.kf"
		output.parent.mkdir(parents=True, exist_ok=True)
		shutil.copy2(MOD_ROOT.parent / "hang" / output.name, output)
		add_blend_keys(output, BLEND_FRAMES)
		outputs.append(output)
	return outputs


def validate(outputs, held=True):
	if len(outputs) != len(GROUPS):
		raise RuntimeError("missing JumpLoop directional variants")
	expected_duration = (HOLD_FRAMES - 1) / 30.0
	reports = []
	held_payload = None
	for output, group in zip(outputs, GROUPS):
		report = validate_fnv_kf(output, 53)
		data = load_kf(output)
		sequence = data.roots[0]
		errors = report["errors"]
		if sequence.name != group.encode("ascii"):
			errors.append(f"sequence is {sequence.name!r}")
		if sequence.cycle_type != NifFormat.CycleType.CYCLELOOP:
			errors.append("not a loop")
		if held and (abs(sequence.start_time) > 0.0001
				or abs(sequence.stop_time - expected_duration) > 0.002):
			errors.append(f"timing is {sequence.start_time}..{sequence.stop_time}")
		keys = [(key.time, key.value) for key in sequence.text_keys.text_keys]
		if keys != [(0.0, b"start"), (0.0, b"BlendIn: %d" % BLEND_FRAMES),
				(0.0, b"BlendOut: %d" % BLEND_FRAMES), (sequence.stop_time, b"end")]:
			errors.append(f"unexpected blend keys: {keys}")
		if held and report["maximum_rotation_delta_from_first"] > 0.1:
			errors.append("held pose has animated rotations")
		if held and report["maximum_visual_root_translation_delta"] > 0.00001:
			errors.append("held pose has animated root translation")
		if held:
			for block in sequence.controlled_blocks:
				track = block.interpolator.data
				if track and any(axis.num_keys for axis in track.xyz_rotations):
					errors.append("held pose uses unchecked Euler rotation keys")
			sequence.name = b"JumpLoop"
			stream = io.BytesIO()
			data.write(stream)
			payload = stream.getvalue()
			if held_payload is not None and payload != held_payload:
				errors.append("directional held poses differ")
			held_payload = payload
		if errors:
			raise RuntimeError(f"{output}: {'; '.join(errors)}")
		reports.append(report)
	return reports


def install(outputs, deploy, state):
	roots = (MOD_ROOT.parent, DEPLOY_ROOT.parent) if deploy else (MOD_ROOT.parent,)
	for root in roots:
		root = root / state
		root.mkdir(parents=True, exist_ok=True)
		for output in outputs:
			shutil.copy2(output, root / output.name)


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--validate-only", action="store_true")
	parser.add_argument("--deployed", action="store_true")
	args = parser.parse_args()
	if args.deployed and not args.validate_only:
		parser.error("--deployed requires --validate-only")
	if args.validate_only:
		root = DEPLOY_ROOT.parent if args.deployed else MOD_ROOT.parent
		for state in ("crouch", "hang"):
			validate([root / state / f"{group}.kf" for group in GROUPS],
				held=state == "crouch")
		print("all 10 canopy KFs passed")
		return
	source, frame_count = write_source()
	base = retarget(source)
	outputs = write_variants(base)
	hang_outputs = write_hang_variants()
	reports = validate(outputs)
	hang_reports = validate(hang_outputs, held=False)
	deploy = not game_running()
	install(outputs, deploy, "crouch")
	install(hang_outputs, deploy, "hang")
	report = {
		"donor": str(SOURCE),
		"pose_frame": POSE_FRAME,
		"source_frame_count": frame_count,
		"blend_frames": BLEND_FRAMES,
		"deployed": deploy,
		"outputs": reports,
		"hang_outputs": hang_reports,
	}
	(WORK / "crouch_report.json").write_text(json.dumps(report, indent=2) + "\n",
		encoding="utf-8")
	print(json.dumps(report, indent=2))


if __name__ == "__main__":
	#pyffi builds its string table from a set
	if os.environ.get("PYTHONHASHSEED") != "0":
		os.execve(sys.executable, [sys.executable, *sys.argv],
			{**os.environ, "PYTHONHASHSEED": "0"})
	main()
