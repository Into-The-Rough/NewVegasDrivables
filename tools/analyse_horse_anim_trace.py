#!/usr/bin/env python3
"""Summarise a player horse trace; discontinuities are candidates, not visual verdicts."""

import argparse
import csv
import json
import math
import re
from collections import Counter
from pathlib import Path

SLOTS = ("horse_move", "horse_action", "rider")
NECK_NODES = ("Neck", "Neck1", "Neck2", "Head")
RIDER_NODES = ("Spine1", "L UpperArm", "L Forearm", "L Hand", "R UpperArm", "R Forearm", "R Hand", "Spine", "Head")
INERTIA_RESULTS = ("not called", "invalid input", "no state", "stale frame", "root changed", "horse/cell changed",
                   "sequence changed", "blending", "weapon", "sway evaluated", "context lost")
SWAY_RESULTS = ("not run", "invalid frame", "negligible", "invalid bone", "invalid rotation",
                "arm solve", "hand reach", "bend reversal", "applied")


def read_trace(path):
    metadata, clips, lines = {}, {}, []
    with Path(path).open(newline="", encoding="utf-8") as stream:
        for line in stream:
            if line.startswith("#"):
                values = next(csv.reader([line[1:]]))
                if values[0] == "clip":
                    clips[int(values[1])] = values[2]
                else:
                    metadata[values[0]] = values[1]
            else:
                lines.append(line)
    if metadata.get("horse_anim_trace") not in ("1", "2", "3", "4", "5", "6", "7", "8", "9", "10"):
        raise ValueError("unsupported or missing horse animation trace version")
    rows = [{key: float(value) for key, value in row.items()} for row in csv.DictReader(lines)]
    if len(rows) != int(metadata["rows"]):
        raise ValueError("incomplete trace: row count differs from metadata")
    return metadata, clips, rows


def percentile(values, fraction):
    values = sorted(v for v in values if math.isfinite(v))
    if not values:
        return None
    index = (len(values) - 1) * fraction
    lo, hi = math.floor(index), math.ceil(index)
    return values[lo] + (values[hi] - values[lo]) * (index - lo)


def stats(values):
    return {key: percentile(values, fraction) for key, fraction in
            (("median", .5), ("p95", .95), ("p99", .99), ("max", 1))}


def wrap(value):
    return (value + .5) % 1 - .5


def phase(row, slot):
    return (row[f"{slot}_sample"] - row[f"{slot}_begin"]) / (
        row[f"{slot}_end"] - row[f"{slot}_begin"])


def loop(row, slot):
    fields = ("begin", "end", "sample", "clock", "frequency")
    return (all(math.isfinite(row[f"{slot}_{key}"]) for key in fields)
            and row[f"{slot}_token"] != 0 and row[f"{slot}_clip"] != 0
            and row[f"{slot}_state"] == 1 and row[f"{slot}_cycle"] == 0
            and row[f"{slot}_end"] - row[f"{slot}_begin"] > .01)


def context(row):
    return {key: row[key] for key in
            ("frame", "elapsed_s", "game_dt", "speed_units_s", "grounded", "airborne",
             "takeoff", "action", "carries", "horse_move_clip", "rider_clip")}


def relative_pelvis(row):
    x, y, z = (row[f"pelvis_{axis}"] - row[f"saddle_{axis}"] for axis in "xyz")
    cosine, sine = math.cos(row["heading_rad"]), math.sin(row["heading_rad"])
    return cosine * x - sine * y, sine * x + cosine * y, z


def rotation_step(previous, row, prefix, old_prefix=None):
    old_prefix = old_prefix or prefix
    if not row.get(prefix + "_token") or previous.get(old_prefix + "_token") != row[prefix + "_token"]:
        return None
    old = [previous[f"{old_prefix}_r{i}{j}"] for i in range(3) for j in range(3)]
    new = [row[f"{prefix}_r{i}{j}"] for i in range(3) for j in range(3)]
    if not all(math.isfinite(v) for v in old + new):
        return None
    #trace(old transpose * new) gives the relative rotation, independent of bone axes.
    cosine = (sum(a * b for a, b in zip(old, new)) - 1) * .5
    return math.degrees(math.acos(max(-1, min(1, cosine))))


def neck_step(previous, row, node):
    return rotation_step(previous, row, f"neck{node}")


def point(row, prefix):
    return tuple(row[f"{prefix}_{axis}"] for axis in "xyz")


def rein_shape(row, side):
    """Where the guide sits against the straight line from the hand to the bit."""
    if not row.get(f"rein_{side}_applied"):
        return None
    hand, guide, bit = (point(row, f"rein_{side}_{name}") for name in ("target", "guide", "bit"))
    line = [b - a for a, b in zip(hand, bit)]
    straight = math.sqrt(sum(v * v for v in line))
    if not straight or not all(math.isfinite(v) for v in hand + guide + bit):
        return None
    t = sum((g - a) * v for a, g, v in zip(hand, guide, line)) / straight ** 2
    off = [g - (a + t * v) for a, g, v in zip(hand, guide, line)]
    near = math.dist(hand, guide) + math.dist(guide, bit)
    shape = {"arch": math.sqrt(sum(v * v for v in off)), "arch_up": off[2], "along": t,
             "straight": straight, "slack": near - straight}
    neck, head = point(row, "neck"), point(row, "head")
    spine = [b - a for a, b in zip(neck, head)]
    length = sum(v * v for v in spine)
    if length and any(neck):
        u = max(0, min(1, sum((g - a) * v for a, g, v in zip(neck, guide, spine)) / length))
        shape["neck_clearance"] = math.dist(guide, [a + u * v for a, v in zip(neck, spine)])
    return shape


FINGER_JOINTS = [f"finger{digit}{'' if joint == 0 else joint}" for digit in range(5) for joint in range(3)]


def rein_ends():
    """The strap's stiff end in the grip bone's space, as the game's solve uses it."""
    text = (Path(__file__).resolve().parent.parent / "dynamics/ReinHold.h").read_text(encoding="utf-8")
    body = text[text.index("kEnds[2]"):text.index("kAnchorInset")]
    numbers = [float(v) for v in re.findall(r"-?\d+\.\d+", body)]
    return [(numbers[i:i + 3], [numbers[i + 3:i + 6], numbers[i + 6:i + 9], numbers[i + 9:i + 12]])
            for i in (0, 12)]


def rein_hand(row, side, end):
    """Each finger joint against the strap's centreline through the fist: off it, along it, toward the guide, across."""
    prefix = f"rein_{side}"
    if not row.get(f"{prefix}_applied") or f"{prefix}_grip_r00" not in row:
        return None
    rotate = [[row[f"{prefix}_grip_r{r}{c}"] for c in range(3)] for r in range(3)]
    #the solve turns the bone by the strap frame times the transpose of kEnds' frame, so the strap's axes are its columns
    axes = [[sum(rotate[r][k] * end[1][k][i] for k in range(3)) for r in range(3)] for i in range(3)]
    target = point(row, f"{prefix}_target")
    joints = {}
    for name in FINGER_JOINTS + (["hand"] if f"{prefix}_hand_x" in row else []):
        joint = point(row, f"{prefix}_{name}")
        if not any(joint):
            continue
        offset = [a - b for a, b in zip(joint, target)]
        along, guide, across = (sum(o * a for o, a in zip(offset, axis)) for axis in axes)
        joints[name] = {"off_strap": math.hypot(guide, across), "along": along, "toward_guide": guide, "across": across}
    return joints


def rein_hands(clips, rows):
    """Finger clearance from each rein's centreline, all frames the rider holds it."""
    ends, report = rein_ends(), {}
    for index, side in enumerate(("l", "r")):
        frames = [hand for hand in (rein_hand(row, side, ends[index]) for row in rows) if hand]
        if not frames:
            continue
        report[side] = {"frames": len(frames), "joints": {
            name: {key: stats([f[name][key] for f in frames if name in f])
                   for key in ("off_strap", "along", "toward_guide", "across")}
            for name in FINGER_JOINTS + ["hand"] if any(name in f for f in frames)}}
    return report


def reins(clips, rows):
    """Arch, slack and neck clearance of each rein's guide bone, per horse gait clip."""
    report = {}
    for side in ("l", "r"):
        by_clip, worst = {}, []
        for row in rows:
            shape = rein_shape(row, side)
            if shape is None:
                continue
            name = clips.get(int(row.get("horse_move_clip", 0)), "none")
            by_clip.setdefault(name, []).append(shape)
            worst.append({**context(row), **shape})
        if not worst:
            continue
        report[side] = {
            "frames": len(worst),
            "clips": {name: {"frames": len(items), **{key: stats([v[key] for v in items if key in v])
                      for key in ("arch", "arch_up", "along", "slack", "neck_clearance")}}
                      for name, items in sorted(by_clip.items())},
            "largest_arches": sorted(worst, key=lambda v: v["arch"], reverse=True)[:10],
            "closest_to_neck": sorted((v for v in worst if "neck_clearance" in v),
                                      key=lambda v: v["neck_clearance"])[:10],
        }
    return report


def pacing(rows):
    intervals, camera_steps = [], []
    for old, new in zip(rows, rows[1:]):
        if not old["playing"] or not new["playing"] or not new.get("loop_interval_ms", 0) > 0:
            continue
        #entry-to-entry time includes the previous update, not the one just starting
        sample = {**context(new), "interval_ms": new["loop_interval_ms"]}
        for field in ("drivables_ms", "lanes_ms", "blockers_ms"):
            sample["previous_" + field] = old[field]
        if (old["camera_calls"] and new["camera_calls"] and old["third_person"] == new["third_person"]
                and old["camera_token"] == new["camera_token"]):
            sample["camera_ms"] = (new["camera_elapsed_s"] - old["camera_elapsed_s"]) * 1000
            sample["camera_units"] = math.dist(point(old, "camera"), point(new, "camera"))
            sample["camera_degrees"] = rotation_step(old, new, "camera")
            camera_steps.append(sample)
        intervals.append(sample)
    return {"loop_interval_ms": stats([s["interval_ms"] for s in intervals]),
            "drivables_ms": stats([s["previous_drivables_ms"] for s in intervals]),
            "blockers_ms": stats([s["previous_blockers_ms"] for s in intervals]),
            "camera_ms": stats([s["camera_ms"] for s in camera_steps]),
            "longest_intervals": sorted(intervals, key=lambda s: s["interval_ms"], reverse=True)[:20],
            "largest_camera_steps": sorted(camera_steps, key=lambda s: s["camera_degrees"] or 0, reverse=True)[:20]}


def analyse(metadata, clips, rows):
    intervals, changes, pose_steps, carries, offsets = [], [], [], [], []
    residuals = {slot: [] for slot in SLOTS}
    phase_events = []
    neck_steps = []
    rider_steps, source_steps, adjustments, gains = [], [], [], []
    inertia_results, sway_results = Counter(), Counter()
    for row in rows:
        if row["playing"] and row["visual_calls"] and "inertia_apply" in row:
            state = int(row["inertia_apply"])
            inertia_results[INERTIA_RESULTS[state] if state < len(INERTIA_RESULTS) else str(state)] += 1
            if state == INERTIA_RESULTS.index("sway evaluated"):
                result = int(row["sway_result"])
                sway_results[SWAY_RESULTS[result] if result < len(SWAY_RESULTS) else str(result)] += 1
                if result == SWAY_RESULTS.index("applied"):
                    gains.append(row["sway_gain"])
                if row["sway_before_valid"]:
                    for node, name in enumerate(RIDER_NODES[:7]):
                        angle = rotation_step(row, row, f"rider_joint{node}", f"rider_before{node}")
                        if angle is not None:
                            adjustments.append({**context(row), "bone": name, "degrees": angle,
                                                "gain": row["sway_gain"], "sway_result": result})
        if row["carries"]:
            carries.append({**context(row), "before_s": row["carry_before"], "after_s": row["carry_after"]})
        if (row["playing"] and row["control"] and row["visual_calls"] and row["grounded"]
                and not row["action"] and not row["carry_pending"] and not row["carries"]
                and row["horse_action_state"] == 0 and loop(row, "horse_move") and loop(row, "rider")):
            offsets.append(abs(wrap(phase(row, "rider") - phase(row, "horse_move"))))
    for previous, row in zip(rows, rows[1:]):
        if not previous["playing"] or not row["playing"]:
            continue
        if math.isfinite(row["update_wall_ms"]) and row["update_wall_ms"] > 0:
            intervals.append(row["update_wall_ms"])
        if not row["visual_calls"] or not previous["visual_calls"]:
            continue
        if 0 < row["update_wall_ms"] <= 100 and row["third_person"] == previous["third_person"]:
            for node, name in enumerate(NECK_NODES):
                angle = neck_step(previous, row, node)
                if angle is not None:
                    neck_steps.append({**context(row), "bone": name, "degrees": angle,
                                       "degrees_per_wall_second": angle * 1000 / row["update_wall_ms"],
                                       "life_waiting_for_pivot": row.get("life_waiting_for_pivot", 0)})
            if all(x.get("inertia_apply") != INERTIA_RESULTS.index("context lost") for x in (row, previous)):
                for node, name in enumerate(RIDER_NODES):
                    angle = rotation_step(previous, row, f"rider_joint{node}")
                    if angle is not None:
                        rider_steps.append({**context(row), "bone": name, "degrees": angle,
                                            "degrees_per_wall_second": angle * 1000 / row["update_wall_ms"],
                                            "inertia_apply": row.get("inertia_apply", 0),
                                            "sway_result": row.get("sway_result", 0), "gain": row.get("sway_gain", 0)})
                    if node < 7 and row.get("sway_before_valid") and previous.get("sway_before_valid"):
                        raw = rotation_step(previous, row, f"rider_before{node}")
                        if raw is not None:
                            source_steps.append({**context(row), "bone": name, "degrees": raw})
        for slot in SLOTS:
            old, new = int(previous[f"{slot}_clip"]), int(row[f"{slot}_clip"])
            if new != old:
                changes.append({**context(row), "slot": slot, "from": clips.get(old, "missing"),
                                "to": clips.get(new, "missing")})
            if not loop(previous, slot) or not loop(row, slot):
                continue
            if any(previous[f"{slot}_{key}"] != row[f"{slot}_{key}"]
                   for key in ("clip", "token", "begin", "end", "frequency")):
                continue
            if row["carries"] or previous["carries"] or row["carry_pending"] or previous["carry_pending"]:
                continue
            clock_dt = row[f"{slot}_clock"] - previous[f"{slot}_clock"]
            duration = row[f"{slot}_end"] - row[f"{slot}_begin"]
            expected = clock_dt * row[f"{slot}_frequency"] / duration
            #larger gaps can hide full loops; pause exits and blends are excluded above.
            if not 0 < clock_dt <= .1 or not 0 <= expected < .5:
                continue
            error = abs(wrap(phase(row, slot) - phase(previous, slot) - expected))
            residuals[slot].append(error)
            if error > .06:
                phase_events.append({**context(row), "slot": slot, "error_cycles": error})
        if (row["pelvis_valid"] and previous["pelvis_valid"]
                and row["third_person"] == previous["third_person"]
                and 0 < row["update_wall_ms"] <= 100):
            values = [row[f"{part}_{axis}"] for part in ("pelvis", "saddle") for axis in "xyz"]
            values += [previous[f"{part}_{axis}"] for part in ("pelvis", "saddle") for axis in "xyz"]
            values += [row["heading_rad"], previous["heading_rad"]]
            if all(math.isfinite(v) for v in values):
                distance = math.dist(relative_pelvis(previous), relative_pelvis(row))
                pose_steps.append({**context(row), "distance_units": distance,
                                   "units_per_wall_second": distance * 1000 / row["update_wall_ms"]})
    largest_neck = sorted(neck_steps, key=lambda v: v["degrees"], reverse=True)[:20]
    by_frame = {r["frame"]: i for i, r in enumerate(rows)}
    for event in largest_neck:
        index = by_frame[event["frame"]]
        if "head_blend_token" in rows[index]:
            event["head_blend_before_after"] = [
                {key: value for key, value in r.items() if key.startswith(("head_blend", "head_look"))}
                for r in rows[index-1:index+1]]
    return {
        "metadata": metadata, "clip_names": clips, "rows": len(rows),
        "pacing": pacing(rows),
        "playing_rows": sum(bool(r["playing"]) for r in rows),
        "missing_visual_rows": sum(bool(r["playing"]) and not r["visual_calls"] for r in rows),
        "missing_pelvis_rows": sum(bool(r["visual_calls"]) and not r["pelvis_valid"] for r in rows),
        "update_wall_ms": stats(intervals), "updates_over_33ms": sum(v > 33.333 for v in intervals),
        "updates_over_50ms": sum(v > 50 for v in intervals),
        "clip_changes": len(changes), "clip_transitions": changes,
        "phase_carries": carries, "loop_residual_cycles": {slot: stats(v) for slot, v in residuals.items()},
        "loop_comparisons": {slot: len(v) for slot, v in residuals.items()},
        "phase_discontinuity_candidates": sorted(phase_events, key=lambda v: v["error_cycles"], reverse=True)[:20],
        "grounded_loop_phase_separation_cycles": stats(offsets),
        "pelvis_step_units": stats([v["distance_units"] for v in pose_steps]),
        "largest_pelvis_steps": sorted(pose_steps, key=lambda v: v["distance_units"], reverse=True)[:20],
        "neck_step_degrees": {name: stats([v["degrees"] for v in neck_steps if v["bone"] == name])
                              for name in NECK_NODES},
        "largest_neck_steps": largest_neck,
        "life_waiting_for_pivot_rows": sum(bool(r.get("life_waiting_for_pivot")) for r in rows),
        "inertia_apply_results": dict(inertia_results), "sway_results": dict(sway_results),
        "applied_sway_gains": dict(Counter(gains)),
        "rider_joint_step_degrees": {name: stats([v["degrees"] for v in rider_steps if v["bone"] == name])
                                     for name in RIDER_NODES},
        "largest_rider_joint_steps": sorted(rider_steps, key=lambda v: v["degrees"], reverse=True)[:20],
        "largest_rider_source_steps": sorted(source_steps, key=lambda v: v["degrees"], reverse=True)[:20],
        "largest_inertia_adjustments": sorted(adjustments, key=lambda v: v["degrees"], reverse=True)[:20],
        "reins": reins(clips, rows),
        "rein_hands": rein_hands(clips, rows),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", type=Path)
    parser.add_argument("--json", type=Path, help="save the complete report including event timestamps")
    args = parser.parse_args()
    report = analyse(*read_trace(args.trace))
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    compact = {key: value for key, value in report.items()
               if key not in ("clip_names", "clip_transitions", "phase_carries")}
    print(json.dumps(compact, indent=2))
    print("Update spacing measures the main loop, not GPU presentation. Pose motion includes intended animation;")
    print("phase separation and discontinuity candidates need clip/jump context before calling them faults.")


if __name__ == "__main__":
    main()
