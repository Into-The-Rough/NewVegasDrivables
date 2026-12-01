import json
import math
import sys
import tempfile
from pathlib import Path

import numpy as np
from scipy.spatial.transform import Rotation

from build_cyclist_animation_pack import ROOT, WORK_ROOT, MOD_ROOT, SKELETON, RETARGET_ROOT
from finalize_cyclist_shoulders import load, SHOULDERS

sys.path.insert(0, str(RETARGET_ROOT / "tools"))
from finalize_fnv_kf import finalize
from validate_fnv_kf_pack import validate


def rotation(q):
    return Rotation.from_quat((q.x, q.y, q.z, q.w))


def tracks(sequence):
    return {block.get_node_name(): block for block in sequence.controlled_blocks}


def check_clip(path, temporary, bind):
    name = path.stem.replace("SpecialIdle_DrvCy_", "")
    original = temporary / path.name
    finalize(SKELETON, WORK_ROOT / name / "raw.kf", original, visual_root_to_body=True)
    before = load(original).roots[0]
    after = load(path).roots[0]
    assert not validate(path, 39)["errors"], path
    assert before.name == after.name
    assert before.start_time == after.start_time and before.stop_time == after.stop_time
    assert before.cycle_type == after.cycle_type
    assert before.text_keys.get_hash() == after.text_keys.get_hash()
    old, new = tracks(before), tracks(after)
    assert list(old) == list(new)
    maximum_motion_error = 0
    for bone, block in new.items():
        prior = old[bone]
        assert block.priority == prior.priority
        if bone not in SHOULDERS:
            assert block.interpolator.get_hash() == prior.interpolator.get_hash(), (path, bone)
            continue
        a, b = prior.interpolator, block.interpolator
        assert a.translation.get_hash() == b.translation.get_hash()
        assert a.scale == b.scale
        assert a.data.translations.get_hash() == b.data.translations.get_hash()
        assert a.data.scales.get_hash() == b.data.scales.get_hash()
        ka, kb = a.data.quaternion_keys, b.data.quaternion_keys
        assert [k.time for k in ka] == [k.time for k in kb]
        ra, rb = rotation(ka[0].value), rotation(kb[0].value)
        previous = None
        for original_key, corrected_key in zip(ka, kb):
            q = corrected_key.value
            components = np.array((q.w, q.x, q.y, q.z))
            assert abs(np.linalg.norm(components) - 1) < 1e-6
            if previous is not None:
                assert np.dot(previous, components) >= 0, (path, bone, "hemisphere flip")
            previous = components
            #native slerp must see the same animation delta around the new reference
            delta_a = ra.inv() * rotation(original_key.value)
            delta_b = rb.inv() * rotation(q)
            error = math.degrees((delta_a.inv() * delta_b).magnitude())
            maximum_motion_error = max(maximum_motion_error, error)
            assert error < 0.0001, (path, bone, error)
            if name == "OnBicycle_01_Idle":
                assert math.degrees((bind[bone].inv() * rotation(q)).magnitude()) < 0.0001
        assert math.degrees((rb.inv() * rotation(b.rotation)).magnitude()) < 0.0001
    assert path.read_bytes() == (WORK_ROOT / name / path.name).read_bytes()
    return {"clip": path.name, "maximum_motion_error_degrees": maximum_motion_error}


def main():
    skeleton = load(SKELETON)
    bind = {node.name: Rotation.from_matrix(np.array(node.rotation.as_list()).T)
            for node in skeleton.get_global_iterator() if getattr(node, "name", None) in SHOULDERS}
    paths = sorted(MOD_ROOT.glob("SpecialIdle_DrvCy_*.kf"))
    assert len(paths) == 24
    with tempfile.TemporaryDirectory() as temporary:
        results = [check_clip(path, Path(temporary), bind) for path in paths]
    output = ROOT / "build/bicycle-shoulders/validation.json"
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps({"passed": len(results), "results": results}, indent=2))
    print(f"passed: {len(results)} clips; native shoulder rest, motion, channels, timing and continuity")


if __name__ == "__main__":
    main()
