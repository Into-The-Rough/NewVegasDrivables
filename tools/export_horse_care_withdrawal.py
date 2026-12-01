"""Derive private withdrawal KFs from the current standing stroke exports."""
import hashlib
import json
import math
from pathlib import Path

from pyffi.formats.nif import NifFormat as N
from scipy.optimize import brentq
from scipy.spatial.transform import Rotation, Slerp
from build_vehicle_onebody import load
from expand_horse_motion_imports import expand

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT/'assets/work/horse-reciprocal-care'


def smooth(t):
    t = min(1, max(0, t))
    return min(1, max(0, t*t*t*(t*(t*6-15)+10)))


def sampler(interpolator):
    keys = list(interpolator.data.quaternion_keys)
    return Slerp([k.time for k in keys], Rotation.from_quat(
        [[k.value.x, k.value.y, k.value.z, k.value.w] for k in keys]))


def main():
    accepted = {row['name']: row['sha256'] for row in json.loads((WORK/'exports.json').read_text())['clips']
                if row['actor'] == 'player'}
    report = {'scope': 'private native withdrawal candidates; engine checkpoint pending', 'clips': []}
    for side in ('L', 'R'):
        source = 'SpecialIdle_DrvHorse_ReciprocalPet_'+side
        source_path = WORK/'exports'/(source+'.kf')
        assert hashlib.sha256(source_path.read_bytes()).hexdigest() == accepted[source]
        data = load(source_path)
        seq = data.roots[0]
        times = set(.4*i/96 for i in range(97))
        for link in seq.controlled_blocks:
            for key in link.interpolator.data.quaternion_keys:
                if 0 < key.time < .85:
                    times.add(.4*brentq(lambda u: .85*(1-smooth(u))-key.time, 0, 1))
        times = sorted(times)
        for link in seq.controlled_blocks:
            link.priority = 98
            original = link.interpolator
            samples = sampler(original)([.85*(1-smooth(t/.4)) for t in times]).as_quat()
            original.data = N.NiTransformData()
            original.data.rotation_type = N.KeyType.LINEARKEY
            original.data.num_rotation_keys = len(samples)
            original.data.quaternion_keys.update_size()
            for t, key, q in zip(times, original.data.quaternion_keys, samples):
                key.time = t
                key.value.w, key.value.x, key.value.y, key.value.z = q[3], *q[:3]
            q = samples[0]
            original.rotation.w, original.rotation.x, original.rotation.y, original.rotation.z = q[3], *q[:3]
        seq.name = ('DrvHorseCareWithdraw_'+side).encode()
        seq.start_time, seq.stop_time, seq.frequency, seq.weight = 0, .4, 1, 1
        seq.cycle_type = N.CycleType.CYCLECLAMP
        seq.text_keys = N.NiTextKeyExtraData()
        seq.text_keys.num_text_keys = 0
        dest = WORK/'exports'/('CareWithdraw_'+side+'.kf')
        with dest.open('wb') as f:
            data.write(f)
        readback = load(dest).roots[0]
        baseline = load(source_path).roots[0]
        error = 0
        for block, original in zip(readback.controlled_blocks, baseline.controlled_blocks):
            assert block.node_name == original.node_name and block.priority == 98
            assert not block.interpolator.data.translations.num_keys and not block.interpolator.data.scales.num_keys
            expected = sampler(original.interpolator)([.85*(1-smooth(i/384)) for i in range(385)])
            actual = sampler(block.interpolator)([min(readback.stop_time, .4*i/384) for i in range(385)])
            error = max(error, math.degrees(max((expected.inv()*actual).magnitude())))
        assert error < .03, error
        expand(dest)
        report['clips'].append({'name': 'CareWithdraw_'+side, 'path': str(dest.relative_to(ROOT)),
                               'sha256': hashlib.sha256(dest.read_bytes()).hexdigest(),
                               'source_sha256': accepted[source], 'duration': .4,
                               'tracks': [b.node_name.decode() for b in readback.controlled_blocks],
                               'max_readback_error_degrees': error})
    (WORK/'withdrawal-exports.json').write_text(json.dumps(report, indent=2)+'\n')
    print('two private withdrawal KFs exported and independently decoded')


if __name__ == '__main__':
    main()
