"""Decode the private native clips independently of the authoring scene."""
import hashlib
import json
import math
from pathlib import Path

from validate_hap_rider_kf import load_nif

ROOT = Path(__file__).resolve().parents[1]


def main():
    work = ROOT/'build/horse-life'
    manifest = json.loads((work/'manifest.json').read_text())
    rows = manifest['files']
    assert len(rows) == 104 and len({row['path'] for row in rows}) == 104
    report = {'files': 104, 'tracks': 0, 'keys': 0, 'max_quaternion_error': 0,
              'max_loop_position_error': 0, 'max_loop_rotation_error': 0, 'bytes': 0}
    durations = {}
    for row in rows:
        path = work/'staged'/row['path']
        assert hashlib.sha256(path.read_bytes()).hexdigest() == row['sha256']
        report['bytes'] += path.stat().st_size
        data = load_nif(path)
        seq = data.roots[0]
        kind, gait, mode = path.stem.split('_')
        assert data.version == 0x14020007 and data.user_version == 11
        assert seq.name == ('DrvHorseLife_'+path.stem).encode()
        assert seq.start_time == 0 and seq.cycle_type == 0 and seq.frequency == seq.weight == 1
        assert [(k.time, k.value) for k in seq.text_keys.text_keys] == [
            (0, b'start'), (0, b'm:stride'), (seq.stop_time/2, b'm:stride_half'), (seq.stop_time, b'end')]
        if gait == 'Idle': assert seq.stop_time == 30
        pair = (gait, mode)
        if pair in durations: assert durations[pair] == seq.stop_time
        durations[pair] = seq.stop_time
        names = [b.node_name.decode() for b in seq.controlled_blocks]
        assert len(names) == len(set(names)) == row['tracks']
        assert 'Bip01' not in names and 'Bip01 NonAccum' not in names
        if kind == 'rider': assert all(name.startswith('Bip01') for name in names)
        if gait != 'Idle':
            assert set(names) == ({'Bip01 Spine', 'Bip01 Head'} if kind == 'rider' else {
                'DrvHorseReinGripL', 'DrvHorseReinGripR', 'DrvHorseReinGuideL', 'DrvHorseReinGuideR'})
        for block in seq.controlled_blocks:
            assert block.priority == 97 and block.controller_type == b'NiTransformController'
            interp = block.interpolator
            assert interp.scale == 1 and interp.data
            track = interp.data
            assert track.rotation_type == 1 and track.translations.interpolation == 1
            keys = list(track.quaternion_keys)
            translations = list(track.translations.keys)
            assert len(keys) == len(translations) >= 2
            for series in (keys, translations):
                times = [k.time for k in series]
                assert times[0] == 0 and abs(times[-1]-seq.stop_time) < .00001
                assert all(math.isfinite(t) for t in times) and all(a < b for a,b in zip(times,times[1:]))
            quats = [(k.value.w,k.value.x,k.value.y,k.value.z) for k in keys]
            positions = [(k.value.x,k.value.y,k.value.z) for k in translations]
            assert all(math.isfinite(v) for values in quats+positions for v in values)
            report['max_quaternion_error'] = max(report['max_quaternion_error'],
                max(abs(sum(v*v for v in q)-1) for q in quats))
            report['max_loop_position_error'] = max(report['max_loop_position_error'],
                math.dist(positions[0],positions[-1]))
            report['max_loop_rotation_error'] = max(report['max_loop_rotation_error'],
                1-abs(sum(a*b for a,b in zip(quats[0],quats[-1]))))
            report['tracks'] += 1
            report['keys'] += len(keys)+len(translations)
    assert report['max_quaternion_error'] < .00001
    assert report['max_loop_position_error'] < .00001
    assert report['max_loop_rotation_error'] < .00001
    (work/'asset-contract.json').write_text(json.dumps(report,indent=2)+'\n')
    print('LIFE ASSET CONTRACT PASS', report)


if __name__ == '__main__': main()
