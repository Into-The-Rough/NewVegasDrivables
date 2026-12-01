import argparse
import json
from pathlib import Path

import numpy as np
from scipy.spatial.transform import Rotation, Slerp
from pyffi.formats.nif import NifFormat

from validate_hap_rider_kf import load_nif
from validate_rider_weapon_tracks import validate as validate_ownership

ROOT = Path(__file__).resolve().parents[1]
PACK = ROOT / "mod/meshes/characters/_male/idleanims/drivables/horse_pack"
SOURCE = ROOT / "build/horse-riding-polish/pat_preview/SpecialIdle_DrvHorse_Rider_PatPreview.kf"
OUTPUT = PACK / "SpecialIdle_DrvHorse_Rider_Pat.kf"


def rotation_at(interpolator, time):
    track = interpolator.data
    if track and track.num_rotation_keys:
        keys = track.quaternion_keys
        values = [[k.value.x, k.value.y, k.value.z, k.value.w] for k in keys]
        if len(keys) > 1:
            return Slerp([k.time for k in keys], Rotation.from_quat(values))([time])[0]
        return Rotation.from_quat(values[0])
    q = interpolator.rotation
    return Rotation.from_quat([q.x, q.y, q.z, q.w])


def translation_at(interpolator, time):
    track = interpolator.data
    if track and track.translations.num_keys:
        keys = track.translations.keys
        return np.array([np.interp(time, [k.time for k in keys],
            [getattr(k.value, axis) for k in keys]) for axis in "xyz"])
    return np.array(interpolator.translation.as_list())


def build(source=SOURCE, output=OUTPUT):
    data = load_nif(source)
    sequence = data.roots[0]
    idle = load_nif(PACK / "SpecialIdle_DrvHorse_Rider_Idle.kf").roots[0]
    idle_links = {b.get_node_name(): b.interpolator for b in idle.controlled_blocks}
    times = np.linspace(0, 3, 91)
    for link in sequence.controlled_blocks:
        ip = link.interpolator
        rest = idle_links[link.get_node_name()]
        track = ip.data
        if not track or not track.num_rotation_keys:
            continue
        rotations, translations = [], []
        for time in times:
            weight = min(1, time / 0.3, (3 - time) / 0.3)
            weight = weight * weight * (3 - 2 * weight)
            a, b = rotation_at(rest, 0), rotation_at(ip, time + 1)
            rotations.append(Slerp([0, 1], Rotation.from_quat([a.as_quat(), b.as_quat()]))([weight])[0].as_quat())
            if track.translations.num_keys:
                translations.append(translation_at(rest, 0) * (1 - weight)
                    + translation_at(ip, time + 1) * weight)
        track.num_rotation_keys = len(times)
        track.quaternion_keys.update_size()
        for key, time, q in zip(track.quaternion_keys, times, rotations):
            key.time = float(time)
            key.value.x, key.value.y, key.value.z, key.value.w = q
        if translations:
            track.translations.num_keys = len(times)
            track.translations.interpolation = NifFormat.KeyType.LINEARKEY
            track.translations.keys.update_size()
            for key, time, value in zip(track.translations.keys, times, translations):
                key.time = float(time)
                key.value.x, key.value.y, key.value.z = value
    sequence.name = b"SpecialIdle_DrvHorse_Rider_Pat"
    sequence.start_time, sequence.stop_time = 0, 3
    sequence.frequency = 1
    sequence.cycle_type = NifFormat.CycleType.CYCLECLAMP
    sequence.text_keys.num_text_keys = 4
    sequence.text_keys.text_keys.update_size()
    for key, (time, value) in zip(sequence.text_keys.text_keys,
            ((0, b"start"), (0, b"BlendIn: 6"), (0, b"BlendOut: 6"), (3, b"end"))):
        key.time, key.value = time, value
    output.parent.mkdir(parents=True, exist_ok=True)
    with output.open("wb") as stream:
        data.write(stream)
    validate_ownership(output)
    print(json.dumps({"output": str(output), "duration": 3, "source_trim": [1, 4],
        "idle_blends": 0.3, "samples": len(times)}))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", type=Path, default=SOURCE)
    parser.add_argument("--output", type=Path, default=OUTPUT)
    args = parser.parse_args()
    build(args.source, args.output)
