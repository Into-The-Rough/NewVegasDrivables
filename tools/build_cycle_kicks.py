import argparse
import hashlib
import json
import math
import shutil
import subprocess
import sys
from pathlib import Path

from build_cyclist_animation_pack import BLENDER, BODY, ROOT, SKELETON, windows_path

PACK = ROOT / "assets/work/bike-rampage"
SOURCE = PACK / "source"
WORK = ROOT / "build/cycle_kicks"
MOD = ROOT / "mod/meshes/characters/_male/idleanims/drivables/cyclist_pack"
DEPLOY = Path("/mnt/d/Modding/VNV/mods/New Vegas Drivables/meshes/characters/_male/idleanims/drivables/cyclist_pack")
TOOLS = ROOT.parent / "MorbidMotionsFNV/tools"
WINDUP_END = .8
WINDUP_SPEED = 2.0
CONTACT_WINDOW = (.5, .666667)
CLIPS = (("anim_Kick_Left_Slow", "SpecialIdle_DrvCycle_KickLeft"),
         ("anim_Kick_Right_Slow", "SpecialIdle_DrvCycle_KickRight"))


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def kick_time(time):
    if time <= WINDUP_END:
        return time / WINDUP_SPEED
    return WINDUP_END / WINDUP_SPEED + time - WINDUP_END


def speed_windup(data, nif):
    sequence = data.roots[0]
    sequence.start_time = kick_time(sequence.start_time)
    sequence.stop_time = kick_time(sequence.stop_time)
    for block in data.get_global_iterator():
        if isinstance(block, nif.NiTransformData):
            for key in block.quaternion_keys:
                key.time = kick_time(key.time)
            for group in (*block.xyz_rotations, block.translations, block.scales):
                for key in group.keys:
                    key.time = kick_time(key.time)
        elif isinstance(block, nif.NiTextKeyExtraData):
            for key in block.text_keys:
                key.time = kick_time(key.time)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--force", action="store_true")
    parser.add_argument("--deploy", action="store_true")
    args = parser.parse_args()
    sys.path.insert(0, str(TOOLS))
    from finalize_fnv_kf import finalize
    from validate_fnv_kf_pack import validate, _load
    from pyffi.formats.nif import NifFormat
    from validate_hap_rider_kf import animation_pose
    skeleton = _load(SKELETON)
    ride_reference = MOD / "SpecialIdle_DrvCy_RideLoop_Medium_01.kf"
    ride = animation_pose(skeleton, _load(ride_reference).roots[0], 0)
    ride_pelvis = ride(b"Bip01 Pelvis")[0]
    forward = [ride_pelvis[0][1], ride_pelvis[1][1]]
    length = math.hypot(*forward)
    forward = [axis / length for axis in forward]
    reports = []
    for source_name, sequence in CLIPS:
        source = SOURCE / (source_name + ".fbx")
        work = WORK / sequence
        work.mkdir(parents=True, exist_ok=True)
        output = work / (sequence + ".kf")
        if args.force or not (work / "raw.kf").exists() or source.stat().st_mtime > (work / "raw.kf").stat().st_mtime:
            command = [str(BLENDER), "-b", "--python", windows_path(TOOLS / "retarget_object_root_fbx_to_fnv.py"), "--",
                       "--source-animation", windows_path(source), "--fnv-skeleton", windows_path(SKELETON),
                       "--fnv-body", windows_path(BODY), "--blend", windows_path(work / "retarget.blend"),
                       "--raw-kf", windows_path(work / "raw.kf"), "--preview", windows_path(work / "preview.png"),
                       "--report", windows_path(work / "retarget.json"), "--sequence", sequence,
                       "--cycle-type", "CYCLE_CLAMP", "--ground-mode", "none", "--recentre-mode", "pelvis",
                       "--pin-root-horizontal", "--root-vertical-floor", "--arm-source-ik", "--leg-source-ik",
                       #unreal manny already faces the mounted rider convention
                       "--body-yaw", "0"]
            with (work / "build.log").open("w") as log:
                subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, check=True)
        finalize(SKELETON, work / "raw.kf", output, visual_root_to_body=True)
        data = _load(output)
        canonical = _load(output).roots[0]
        speed_windup(data, NifFormat)
        with output.open("wb") as stream:
            data.write(stream)
        report = validate(output, 53)
        data = _load(output)
        clip = data.roots[0]
        if clip.cycle_type != NifFormat.CycleType.CYCLECLAMP:
            report["errors"].append("kick must clamp")
        if abs(clip.stop_time - clip.start_time - kick_time(49 / 30)) > .002:
            report["errors"].append("unexpected kick duration")
        foot = b"Bip01 L Foot" if "Left" in sequence else b"Bip01 R Foot"
        extension = []
        facing = []
        maximum_pose_error = 0
        for frame in range(50):
            pose = animation_pose(skeleton, clip, kick_time(frame / 30))
            reference = animation_pose(skeleton, canonical, frame / 30)
            for link in clip.controlled_blocks:
                actual_r, actual_p = pose(link.get_node_name())
                expected_r, expected_p = reference(link.get_node_name())
                values = [abs(a - b) for a, b in zip(actual_p, expected_p)]
                values.extend(abs(a - b) for row_a, row_b in zip(actual_r, expected_r) for a, b in zip(row_a, row_b))
                maximum_pose_error = max(maximum_pose_error, max(values))
            distance = pose(foot)[1][1] - pose(b"Bip01 Pelvis")[1][1]
            extension.append((kick_time(frame / 30), distance))
            rotation = pose(b"Bip01 Pelvis")[0]
            direction = [rotation[0][1], rotation[1][1]]
            length = math.hypot(*direction)
            facing.append(sum(a * b / length for a, b in zip(forward, direction)))
        peak = max(extension, key=lambda sample: abs(sample[1]))
        if not CONTACT_WINDOW[0] <= peak[0] <= CONTACT_WINDOW[1] or abs(peak[1]) < 50:
            report["errors"].append("kick extension is outside the contact window")
        if ("Left" in sequence) != (peak[1] > 0):
            report["errors"].append("kick faces the wrong side")
        if min(facing) < .5:
            report["errors"].append("kick body does not face the riding animation")
        if maximum_pose_error > .001:
            report["errors"].append("retiming changed the authored pose")
        report["maximum_retimed_pose_error"] = maximum_pose_error
        report["minimum_forward_dot"] = min(facing)
        report["body_yaw"] = 0
        report["windup_source_end"] = WINDUP_END
        report["windup_seconds"] = kick_time(WINDUP_END)
        report["windup_speed"] = WINDUP_SPEED
        report["kick_speed"] = 1.0
        report["contact_window"] = list(CONTACT_WINDOW)
        report["ride_reference"] = ride_reference.relative_to(ROOT).as_posix()
        report["ride_reference_sha256"] = sha256(ride_reference)
        report["peak_side_extension"] = {"seconds": peak[0], "units": peak[1]}
        if report["errors"]:
            raise RuntimeError(json.dumps(report, indent=2))
        for destination in ((MOD, DEPLOY) if args.deploy else (MOD,)):
            destination.mkdir(parents=True, exist_ok=True)
            shutil.copy2(output, destination / output.name)
        report["source"] = source.relative_to(ROOT).as_posix()
        report["source_sha256"] = sha256(source)
        report["kf"] = (MOD / output.name).relative_to(ROOT).as_posix()
        report["sha256"] = sha256(output)
        report["file"] = output.relative_to(ROOT).as_posix()
        reports.append(report)
        print(sequence, "validated", flush=True)
    PACK.mkdir(parents=True, exist_ok=True)
    (PACK / "manifest.json").write_text(json.dumps({"clips": reports}, indent=2) + "\n")


if __name__ == "__main__":
    main()
