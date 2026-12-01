"""validate serialized gear assets against vanilla curves and the original hull.

usage: python3 tools/validate_vertibird_gear.py donor.nif before.nif after.nif
       [--report path.json] [--preview path.png]
"""
import argparse
import io
import json
import math
from pathlib import Path

import numpy as np
from build_vertibird_gear import (
    N, GEAR_NODES, FOOT_NODES, DURATION, BSX_ANIMATED, BSX_COMPLEX,
    LINEAR_KEY, QUADRATIC_KEY, XYZ_ROTATION_KEY, CYCLE_LOOP, CYCLE_CLAMP,
    load, name, scene, donor_tracks, pose, rotation_xyz, geometry,
)


def packed(data):
    out = io.BytesIO()
    data.write(out)
    return out.getvalue()


def source_values(group, times):
    keys = group.keys
    kt = np.array([k.time for k in keys])
    values = np.array([k.value.as_list() if hasattr(k.value, "as_list") else k.value for k in keys])
    if values.ndim == 2:
        assert int(group.interpolation) == LINEAR_KEY
        return np.array([np.interp(times, kt, values[:, axis]) for axis in range(3)]).T
    if int(group.interpolation) == LINEAR_KEY or len(keys) == 1:
        return np.interp(times, kt, values)
    assert int(group.interpolation) == QUADRATIC_KEY
    index = np.clip(np.searchsorted(kt, times, side="right") - 1, 0, len(keys) - 2)
    t = np.clip((times - kt[index]) / (kt[index + 1] - kt[index]), 0, 1)
    incoming = np.array([k.forward for k in keys])
    outgoing = np.array([k.backward for k in keys])
    #independent Hermite basis oracle for fnv's normalized-time bezier primitive
    return ((2*t**3 - 3*t**2 + 1) * values[index]
            + (t**3 - 2*t**2 + t) * outgoing[index]
            + (-2*t**3 + 3*t**2) * values[index + 1]
            + (t**3 - t**2) * incoming[index + 1])


def curve_groups(data):
    return [*data.xyz_rotations, data.translations, data.scales]


def preview(data, path):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    from matplotlib.collections import PolyCollection
    root = data.roots[0]
    nodes = {name(b): b for b in scene(root) if isinstance(b, N.NiNode)}
    shapes = {name(b): b for b in scene(root) if isinstance(b, N.NiTriBasedGeom)}
    seq = next(s for s in root.controller.controller_sequences if name(s) == "Backward")
    tracks = {c.get_node_name().decode(): c for c in seq.controlled_blocks}
    fig, axes = plt.subplots(2, 3, figsize=(15, 8), facecolor="#101820")
    colors = dict(zip(FOOT_NODES, ["#ffcf70", "#66dbb8", "#75bfff", "#e599ed"]))
    for col, (label, seconds) in enumerate([("DOWN", 0), ("HALF TRAVEL", 1.5), ("UP", 3)]):
        meshes = geometry(root, pose(tracks, nodes, seconds))
        for row, (h, depth, view) in enumerate([(0, 1, "side: X / Z"), (1, 0, "front: Y / Z")]):
            ax = axes[row, col]
            triangles = []
            for mesh, vertices, foot, gear in meshes:
                #omit the parked blur discs from the diagnostic projection
                if "PropBlur" in mesh:
                    continue
                color = colors.get(foot, "#ed865f" if gear else "#697d8b")
                for tri in shapes[mesh].data.get_triangles():
                    v = vertices[list(tri)]
                    triangles.append((v[:, depth].mean(), v[:, [h, 2]], color, gear))
            triangles.sort(key=lambda t: t[0])
            ax.add_collection(PolyCollection([x[1] for x in triangles],
                facecolors=[x[2] for x in triangles], edgecolors="none", alpha=0.95))
            ax.axhline(0, color="#f56e6e", linewidth=0.8, linestyle="--")
            ax.set(xlim=(-680, 680), ylim=(-65, 650), aspect="equal",
                   title=f"{label} — {view}", facecolor="#101820")
            ax.tick_params(colors="#aabcc8", labelsize=8)
            ax.title.set_color("#e6eff5")
            for spine in ax.spines.values():
                spine.set_color("#344550")
    fig.suptitle("Vertibird gear • vanilla joints in the drivable hull • red line = current origin Z", color="#e6eff5", fontsize=14)
    fig.text(0.5, 0.02, "Asset inspection only. Collision and resting height are unchanged in stage 1. Units are game units at scale 1.", ha="center", color="#b9c9d3")
    fig.tight_layout(rect=(0, 0.04, 1, 0.94))
    path.parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(path, dpi=150)
    plt.close(fig)


def validate(donor, before, after):
    root = after.roots[0]
    manager = root.controller
    assert isinstance(manager, N.NiControllerManager)
    controller = manager.next_controller
    assert isinstance(controller, N.NiMultiTargetTransformController)
    assert controller.next_controller is None
    assert manager.target is root and controller.target is root
    assert not manager.cumulative
    nodes = {name(b): b for b in scene(root) if isinstance(b, N.NiNode)}
    assert set(name(n) for n in controller.extra_targets) == set(GEAR_NODES)
    assert controller.num_extra_targets == len(GEAR_NODES)
    palette = manager.object_palette
    assert palette.num_objs == len(GEAR_NODES)
    for entry in palette.objs:
        assert entry.av_object is nodes[entry.name.decode()]
    assert {e.name.decode() for e in palette.objs} == set(GEAR_NODES)
    sequences = {name(s): s for s in manager.controller_sequences}
    assert set(sequences) == {"Forward", "Backward", "Left", "Right"}
    for label, seq in sequences.items():
        assert seq.manager is manager and seq.target_name == root.name
        assert seq.frequency == 1 and seq.weight == 1 and seq.start_time == 0
        assert seq.stop_time == (DURATION if label in ("Forward", "Backward") else 1)
        assert int(seq.cycle_type) == (CYCLE_CLAMP if label in ("Forward", "Backward") else CYCLE_LOOP)
        assert [(k.time, k.value) for k in seq.text_keys.text_keys] == [(0, b"start"), (seq.stop_time, b"end")]
        assert seq.num_controlled_blocks == len(GEAR_NODES)
        assert {c.get_node_name().decode() for c in seq.controlled_blocks} == set(GEAR_NODES)
        for cb in seq.controlled_blocks:
            assert cb.controller is controller and cb.get_controller_type() == b"NiTransformController"
            assert cb.priority == 85, "vanilla gear track priority"
            assert isinstance(cb.interpolator, N.NiTransformInterpolator)
            td = cb.interpolator.data
            assert int(td.rotation_type) == XYZ_ROTATION_KEY and td.num_rotation_keys == 1
            for group in curve_groups(td):
                assert group.num_keys > 0 and int(group.interpolation) == LINEAR_KEY
                times = [k.time for k in group.keys]
                assert all(0 <= t <= seq.stop_time for t in times)
                assert all(a < b for a, b in zip(times, times[1:]))
                assert np.isfinite(source_values(group, np.array(times))).all()

    bsx = next(e for e in root.extra_data_list if isinstance(e, N.BSXFlags))
    old_bsx = next(e for e in before.roots[0].extra_data_list if isinstance(e, N.BSXFlags))
    assert bsx.integer_data == old_bsx.integer_data | BSX_ANIMATED | BSX_COMPLEX
    saved_flags = bsx.integer_data
    root.controller, bsx.integer_data = None, old_bsx.integer_data
    #full serialized payload comparison protects collision, node transforms,
    #materials, gun/seat anchors and all other original mesh data at once
    assert packed(after) == packed(before), "non-animation payload changed"
    root.controller, bsx.integer_data = manager, saved_flags

    _, source, start, stop = donor_tracks(donor)
    times = np.linspace(0, DURATION, 2401)
    errors = np.zeros(5)
    generated = {label: {c.get_node_name().decode(): c for c in seq.controlled_blocks}
                 for label, seq in sequences.items()}
    for joint in GEAR_NODES:
        #independent matrix convention check against the vanilla parked bind
        initial = next(s for s in donor.roots[0].controller.controller_sequences if name(s) == "Forward")
        cb = next(c for c in initial.controlled_blocks if c.get_node_name().decode() == joint)
        angles = [g.keys[0].value for g in cb.interpolator.data.xyz_rotations]
        assert np.max(np.abs(rotation_xyz(angles) - np.array(nodes[joint].rotation.as_list()))) < 1e-5
        for i, sg in enumerate(curve_groups(source[joint].interpolator.data)):
            backward = curve_groups(generated["Backward"][joint].interpolator.data)[i]
            forward = curve_groups(generated["Forward"][joint].interpolator.data)[i]
            down = curve_groups(generated["Left"][joint].interpolator.data)[i]
            up = curve_groups(generated["Right"][joint].interpolator.data)[i]
            bv = source_values(backward, times)
            fv = source_values(forward, DURATION - times)
            assert np.max(np.abs(bv - fv)) < 2e-5, (joint, i, "reversal")
            assert np.max(np.abs(bv[0] - source_values(down, times))) < 1e-6
            assert np.max(np.abs(bv[-1] - source_values(up, times))) < 1e-6
            if sg.num_keys:
                reference = source_values(sg, start + (stop - start) * times / DURATION)
                errors[i] = max(errors[i], float(np.max(np.abs(bv - reference))))
            else:
                assert i == 3
                assert np.max(np.abs(bv - nodes[joint].translation.as_list())) < 1e-6
    assert max(errors[:3]) < math.radians(0.03), errors
    assert errors[3] < 0.02 and errors[4] < 1e-6, errors
    return {"passed": True, "joint_count": len(GEAR_NODES), "sequence_count": len(sequences),
            "curve_comparison_samples_per_channel": len(times),
            "max_rotation_error_degrees": math.degrees(max(errors[:3])),
            "max_translation_error_units": errors[3], "max_scale_error": errors[4],
            "non_animation_payload_identical": True,
            "endpoint_continuity_and_constant_holds": True,
            "runtime_tested": False}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for label in ("donor", "before", "after"):
        parser.add_argument(label, type=Path)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--preview", type=Path)
    args = parser.parse_args()
    donor, before, after = load(args.donor), load(args.before), load(args.after)
    report = validate(donor, before, after)
    if args.preview:
        preview(after, args.preview)
    if args.report:
        args.report.parent.mkdir(parents=True, exist_ok=True)
        args.report.write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
