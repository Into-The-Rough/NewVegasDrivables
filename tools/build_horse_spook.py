"""Author a brief ridden startle from the horse's own alarm and side-attention poses."""
from pathlib import Path

import numpy as np
from scipy.io import wavfile
from scipy.signal import butter, sosfilt
from scipy.spatial.transform import Rotation
from pyffi.formats.nif import NifFormat as N

from build_horse_mounted_pat import rotation_at
from build_vehicle_onebody import load

ROOT = Path(__file__).resolve().parents[1]
HORSE = ROOT / 'mod/meshes/drivables/hap_horse'


def pose(path, time):
    seq = load(path).roots[0]
    return {b.node_name: rotation_at(b.interpolator, time) for b in seq.controlled_blocks}


def weight(t, keys):
    for (a, x), (b, y) in zip(keys, keys[1:]):
        if t <= b:
            u = np.clip((t - a) / (b - a), 0, 1)
            return x + (y - x) * u * u * (3 - 2 * u)
    return keys[-1][1]


def build_clip(name, side):
    alarm = HORSE / 'reactions/AlarmStill.kf'
    neutral, raised = pose(alarm, 0), pose(alarm, 1.0)
    attend = pose(HORSE / f'affinity/Attend_{side}.kf', 1.1) if side else neutral
    data = load(alarm)
    seq = data.roots[0]
    seq.name = ('DrvHorseReaction_' + name).encode()
    seq.stop_time = 1
    for block in seq.controlled_blocks:
        bone = block.node_name
        rest = neutral[bone]
        lift = (raised[bone] * rest.inv()).as_rotvec()
        turn = (attend[bone] * rest.inv()).as_rotvec()
        ip = block.interpolator
        ip.data = N.NiTransformData()
        track = ip.data
        track.rotation_type = N.KeyType.LINEARKEY
        track.num_rotation_keys = 31
        track.quaternion_keys.update_size()
        ear = b'Ear' in bone
        for i, key in enumerate(track.quaternion_keys):
            t = i / 30
            throw = weight(t, ((0, 0), (.17, 1), (.38, .58), (.68, .12), (.88, 0)))
            look = weight(t, ((0, 0), (.23, 1), (.40, .85), (.78, 0)))
            delta = lift * throw * (1.15 if ear else 2.5) + turn * look * (0.5 if ear else 1.6)
            key.time = t
            key.value.x, key.value.y, key.value.z, key.value.w = (Rotation.from_rotvec(delta) * rest).as_quat()
    with (HORSE / f'reactions/{name}.kf').open('wb') as stream:
        data.write(stream)


def build_voice():
    #unvoiced double shush keeps the courier's voice independent of character creation
    rate = 44100
    t = np.arange(rate) / rate
    noise = np.random.default_rng(47).normal(size=t.size)
    sibilant = sosfilt(butter(3, (1300, 4200), btype='bandpass', fs=rate, output='sos'), noise)
    breath = sosfilt(butter(2, (350, 1500), btype='bandpass', fs=rate, output='sos'), noise)
    signal = np.zeros_like(t)
    for start, duration, gain in ((.03, .32, 1), (.40, .53, .85)):
        u = np.clip((t - start) / duration, 0, 1)
        env = np.sin(np.pi * u) ** 1.2
        signal += gain * env * ((1 - .75 * u) * sibilant + (.18 + .5 * u) * breath)
    out = ROOT / 'mod/sound/fx/drivables/rider/soothe.wav'
    out.parent.mkdir(parents=True, exist_ok=True)
    wavfile.write(out, rate, (signal * (13500 / np.max(np.abs(signal)))).astype(np.int16))


if __name__ == '__main__':
    for name, side in [('SpookFront', None), ('SpookLeft', 'L'), ('SpookRight', 'R')]:
        build_clip(name, side)
    build_voice()
