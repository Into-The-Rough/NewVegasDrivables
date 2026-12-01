"""add native gear-only sequences to an existing onebody, preserving its payload.

usage: python3 tools/build_vertibird_gear.py donor.nif onebody.nif output.nif
       [--report assets/work/vertibird-gear/build_report.json]
requires pyffi and numpy. reads assets only; never launches the game.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import time

if not hasattr(time, "clock"):
    time.clock = time.perf_counter

import numpy as np
from pyffi.formats.nif import NifFormat as N

GEAR_NODES = tuple(
    [f"LGback{i:02}" for i in range(1, 6)]
    + ["LGleft06", "LGleft05", "LGleft07", "LGleft08"]
    + [f"LGleft{i:02}" for i in range(1, 5)]
    + [f"LGfront{i:02}" for i in range(1, 5)]
)
FOOT_NODES = ("LGback05", "LGleft08", "LGleft04", "LGfront04")
DURATION = 3.0
SAMPLE_HZ = 120
BSX_ANIMATED = 1
BSX_COMPLEX = 8
LINEAR_KEY = 1
QUADRATIC_KEY = 2
XYZ_ROTATION_KEY = 4
CYCLE_LOOP = 0
CYCLE_CLAMP = 2


def load(path):
    data = N.Data()
    with open(path, "rb") as stream:
        data.read(stream)
    return data


def name(block):
    return getattr(block, "name", b"").decode("ascii")


def scene(root):
    #follow scene children only; controller back-links are not scene children
    yield root
    for child in getattr(root, "children", []):
        if child is not None:
            yield from scene(child)


def sample(group, seconds, fallback):
    keys = group.keys
    if not keys:
        return np.asarray(fallback, dtype=float)
    value = lambda key: np.asarray(
        key.value.as_list() if hasattr(key.value, "as_list") else key.value,
        dtype=float)
    if seconds <= keys[0].time:
        return value(keys[0])
    if seconds >= keys[-1].time:
        return value(keys[-1])
    for a, b in zip(keys, keys[1:]):
        if seconds <= b.time:
            t = (seconds - a.time) / (b.time - a.time)
            av, bv = value(a), value(b)
            if int(group.interpolation) == LINEAR_KEY:
                return av + (bv - av) * t
            if int(group.interpolation) != QUADRATIC_KEY or av.ndim:
                raise ValueError("unsupported donor key interpolation")
            #fnv NiBezFloatKey (0xA26FE0 -> 0xA42070): stored backward is
            #outgoing, next forward is incoming; tangents use normalized time
            out_tan, in_tan = a.backward, b.forward
            delta = bv - av
            return av + t * (out_tan + t * (
                3 * delta - in_tan - 2 * out_tan
                + t * (out_tan + in_tan - 2 * delta)))
    raise ValueError("unordered donor keys")


def donor_tracks(donor):
    manager = donor.roots[0].controller
    if not isinstance(manager, N.NiControllerManager):
        raise ValueError("expected vanilla encounter controller manager")
    sequence = next(s for s in manager.controller_sequences if name(s) == "Backward")
    tracks = {c.get_node_name().decode(): c for c in sequence.controlled_blocks
              if c.get_node_name().decode() in GEAR_NODES}
    if set(tracks) != set(GEAR_NODES):
        raise ValueError("donor must contain all 17 gear tracks")
    #use the donor's exact float key times: main retraction starts after liftoff
    #settling, and the last front hinge completes before the scripted departure
    front = tracks["LGfront01"].interpolator.data.xyz_rotations[0].keys
    start, stop = front[1].time, front[2].time
    if abs(start - 2.7) > 0.001 or abs(stop - 8.366667) > 0.001:
        raise ValueError("unexpected vanilla retraction window")
    return manager, tracks, start, stop


def pose(tracks, nodes, seconds):
    result = {}
    for joint, link in tracks.items():
        data = link.interpolator.data
        if int(data.rotation_type) != XYZ_ROTATION_KEY:
            raise ValueError("expected vanilla XYZ gear rotations")
        result[joint] = {
            "rotation": [float(sample(axis, seconds, 0)) for axis in data.xyz_rotations],
            "translation": sample(data.translations, seconds, nodes[joint].translation.as_list()).tolist(),
            "scale": float(sample(data.scales, seconds, nodes[joint].scale)),
        }
    return result


def set_keys(group, times, values, vector=False):
    #constant channels need one key, not hundreds of identical samples
    if all(np.max(np.abs(np.asarray(v) - values[0])) < 1e-9 for v in values):
        times, values = [0.0], [values[0]]
    group.interpolation = LINEAR_KEY
    group.num_keys = len(times)
    group.keys.update_size()
    for key, seconds, value in zip(group.keys, times, values):
        key.time = seconds
        if vector:
            key.value.x, key.value.y, key.value.z = value
        else:
            key.value = value


def make_sequence(label, frames, times, tracks, root, manager, controller, loop=False):
    seq = N.NiControllerSequence()
    seq.name = label.encode()
    seq.unknown_int_1 = 1
    seq.weight = seq.frequency = 1.0
    seq.start_time, seq.stop_time = 0.0, times[-1]
    seq.cycle_type = CYCLE_LOOP if loop else CYCLE_CLAMP
    seq.target_name = root.name
    seq.manager = manager
    seq.text_keys = N.NiTextKeyExtraData()
    seq.text_keys.num_text_keys = 2
    seq.text_keys.text_keys.update_size()
    for key, seconds, text in zip(seq.text_keys.text_keys, [0, times[-1]], [b"start", b"end"]):
        key.time, key.value = seconds, text
    seq.num_controlled_blocks = len(GEAR_NODES)
    seq.controlled_blocks.update_size()
    for cb, joint in zip(seq.controlled_blocks, GEAR_NODES):
        cb.node_name = joint.encode()
        cb.controller_type = b"NiTransformController"
        cb.controller = controller
        cb.priority = tracks[joint].priority
        cb.interpolator = N.NiTransformInterpolator()
        it = cb.interpolator
        it.translation.x, it.translation.y, it.translation.z = frames[0][joint]["translation"]
        it.rotation.w, it.rotation.x, it.rotation.y, it.rotation.z = 1, 0, 0, 0
        it.scale = frames[0][joint]["scale"]
        it.data = N.NiTransformData()
        it.data.num_rotation_keys = 1
        it.data.rotation_type = XYZ_ROTATION_KEY
        for axis, group in enumerate(it.data.xyz_rotations):
            set_keys(group, times, [f[joint]["rotation"][axis] for f in frames])
        set_keys(it.data.translations, times, [f[joint]["translation"] for f in frames], True)
        set_keys(it.data.scales, times, [f[joint]["scale"] for f in frames])
    return seq


def install_gear(rig, donor):
    root = rig.roots[0]
    nodes = {name(b): b for b in scene(root) if isinstance(b, N.NiNode)}
    if not set(GEAR_NODES).issubset(nodes):
        raise ValueError("onebody is missing gear joints")
    if root.controller is not None:
        raise ValueError("input already has controllers; rebuild from the unanimated onebody")
    source_manager, tracks, start, stop = donor_tracks(donor)
    samples = [i / SAMPLE_HZ for i in range(round(DURATION * SAMPLE_HZ) + 1)]
    #retain each original knot as well as uniform samples; sharp tangent changes
    #at the folding joints otherwise get rounded across the knot by linear keys
    for cb in tracks.values():
        td = cb.interpolator.data
        for group in [*td.xyz_rotations, td.translations, td.scales]:
            samples.extend((key.time - start) * DURATION / (stop - start)
                           for key in group.keys if start < key.time < stop)
    times = []
    for seconds in sorted(samples):
        if not times or seconds - times[-1] > 1e-6:
            times.append(seconds)
    frames = [pose(tracks, nodes, start + (stop - start) * t / DURATION) for t in times]
    manager = N.NiControllerManager()
    controller = N.NiMultiTargetTransformController()
    #mirror the vanilla manager/multi-target graph, binding only retained joints
    for out, source in [(manager, source_manager), (controller, source_manager.next_controller)]:
        out.flags = source.flags
        out.frequency = source.frequency
        out.phase = source.phase
        out.start_time, out.stop_time = source.start_time, source.stop_time
        out.target = root
    manager.cumulative = False
    manager.next_controller = controller
    controller.num_extra_targets = len(GEAR_NODES)
    controller.extra_targets.update_size()
    for i, joint in enumerate(GEAR_NODES):
        controller.extra_targets[i] = nodes[joint]
    palette = N.NiDefaultAVObjectPalette()
    palette.num_objs = len(GEAR_NODES)
    palette.objs.update_size()
    for entry, joint in zip(palette.objs, GEAR_NODES):
        entry.name, entry.av_object = joint.encode(), nodes[joint]
    manager.object_palette = palette
    sequences = [
        make_sequence("Forward", frames[::-1], [DURATION - t for t in reversed(times)],
                      tracks, root, manager, controller),
        make_sequence("Backward", frames, times, tracks, root, manager, controller),
        make_sequence("Left", [frames[0]] * 2, [0, 1], tracks, root, manager, controller, True),
        make_sequence("Right", [frames[-1]] * 2, [0, 1], tracks, root, manager, controller, True),
    ]
    manager.num_controller_sequences = len(sequences)
    manager.controller_sequences.update_size()
    for i, seq in enumerate(sequences):
        manager.controller_sequences[i] = seq
    root.controller = manager
    bsx = next(x for x in root.extra_data_list if isinstance(x, N.BSXFlags))
    bsx.integer_data |= BSX_ANIMATED | BSX_COMPLEX
    return frames[0], frames[-1], (start, stop)


def rotation_xyz(angles):
    #row-vector NIF matrices; checked against all 17 vanilla bind transforms
    x, y, z = angles
    cx, sx, cy, sy, cz, sz = math.cos(x), math.sin(x), math.cos(y), math.sin(y), math.cos(z), math.sin(z)
    return (np.array([[1, 0, 0], [0, cx, sx], [0, -sx, cx]])
            @ np.array([[cy, 0, -sy], [0, 1, 0], [sy, 0, cy]])
            @ np.array([[cz, sz, 0], [-sz, cz, 0], [0, 0, 1]]))


def geometry(root, overrides, gear_only=False):
    result = []
    def visit(node, parent, foot=None, gear=False):
        joint = name(node)
        local = np.array(node.get_transform().as_list())
        if joint in overrides:
            p = overrides[joint]
            local[:3, :3] = rotation_xyz(p["rotation"]) * p["scale"]
            local[3, :3] = p["translation"]
        matrix = local @ parent
        foot = joint if joint in FOOT_NODES else foot
        gear = gear or joint in GEAR_NODES
        if isinstance(node, N.NiTriBasedGeom) and (gear or not gear_only):
            if node.skin_instance is not None:
                raise ValueError("clearance measurement requires rigid geometry")
            vertices = np.array([v.as_list() + [1] for v in node.data.vertices]) @ matrix
            result.append((joint, vertices[:, :3], foot, gear))
        for child in getattr(node, "children", []):
            if child is not None:
                visit(child, matrix, foot, gear)
    visit(root, np.identity(4))
    return result


def measure(rig, down, up):
    report = {}
    for label, p in [("down", down), ("up", up)]:
        meshes = geometry(rig.roots[0], p)
        feet = {}
        for joint in FOOT_NODES:
            vertices = np.concatenate([v for _, v, foot, _ in meshes if foot == joint])
            low = float(vertices[:, 2].min())
            sole = vertices[vertices[:, 2] <= low + 1.0]
            feet[joint] = {
                "bounds_min": vertices.min(axis=0).tolist(),
                "bounds_max": vertices.max(axis=0).tolist(),
                "lowest_vertex": vertices[vertices[:, 2].argmin()].tolist(),
                "sole_probe": [float(sole[:, 0].mean()), float(sole[:, 1].mean()), low],
            }
        gear_low = min(float(v[:, 2].min()) for _, v, _, gear in meshes if gear)
        hull_low = min(float(v[:, 2].min()) for _, v, _, gear in meshes if not gear)
        foot_heights = [f["lowest_vertex"][2] for f in feet.values()]
        report[label] = {"feet": feet, "gear_min_z": gear_low,
                         "non_gear_mesh_min_z": hull_low,
                         "foot_height_spread": max(foot_heights) - min(foot_heights),
                         "required_origin_raise_for_visual_clearance": max(0.0, -min(gear_low, hull_low))}
    return report


def measure_travel(rig):
    root = rig.roots[0]
    nodes = {name(b): b for b in scene(root) if isinstance(b, N.NiNode)}
    seq = next(s for s in root.controller.controller_sequences if name(s) == "Backward")
    tracks = {c.get_node_name().decode(): c for c in seq.controlled_blocks}
    result = {"minimum_z": math.inf}
    #doors and linkages can swing below the deployed wheels during retraction
    for i in range(round(DURATION * SAMPLE_HZ) + 1):
        seconds = i / SAMPLE_HZ
        for mesh, vertices, _, _ in geometry(root, pose(tracks, nodes, seconds), True):
            point = vertices[vertices[:, 2].argmin()]
            if point[2] < result["minimum_z"]:
                result.update({"minimum_z": float(point[2]), "mesh": mesh,
                               "retract_time_seconds": seconds, "point": point.tolist()})
    result["required_origin_raise_for_visual_clearance"] = max(0.0, -result["minimum_z"])
    result["sample_hz"] = SAMPLE_HZ
    result["note"] = "sampled visual envelope; allow an additional margin in the landing controller"
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("donor", type=Path)
    parser.add_argument("onebody", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    digest = lambda path: hashlib.sha256(path.read_bytes()).hexdigest()
    report = {"donor": args.donor.name, "donor_sha256": digest(args.donor),
              "input_sha256": digest(args.onebody)}
    rig, donor = load(args.onebody), load(args.donor)
    down, up, window = install_gear(rig, donor)
    report.update({"source_sequence": "Backward", "source_window": window,
                   "duration_seconds": DURATION, "sample_hz": SAMPLE_HZ,
                   "sampling": "uniform samples plus original donor knots",
                   "gear_nodes": GEAR_NODES, "poses": {"down": down, "up": up},
                   "clearance": measure(rig, down, up),
                   "travel_clearance": measure_travel(rig),
                   "coordinate_space": "onebody root, model scale 1, game units",
                   "default_pose": "up; original bind transforms retained",
                   "sequences": {"Forward": "deploy", "Backward": "retract",
                                 "Left": "down hold", "Right": "up hold"}})
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with open(args.output, "wb") as stream:
        rig.write(stream)
    #force a complete serialized read before recording success
    load(args.output)
    report["output_sha256"] = digest(args.output)
    if args.report:
        args.report.parent.mkdir(parents=True, exist_ok=True)
        args.report.write_text(json.dumps(report, indent=2) + "\n")
    print(f"gear: 17 joints, 4 embedded sequences -> {args.output}")
    for label, data in report["clearance"].items():
        print(f"{label}: lowest gear z={data['gear_min_z']:.3f}, required visual clearance={data['required_origin_raise_for_visual_clearance']:.3f}")


if __name__ == "__main__":
    main()
