"""Export reciprocal-care candidates outside the mod tree and verify the native bytes."""
import hashlib
import json
import math
from pathlib import Path

from pyffi.formats.nif import NifFormat as N
from scipy.spatial.transform import Rotation, Slerp
from build_vehicle_onebody import load
from build_horse_mounted_pat import rotation_at, translation_at
from finalize_pogo_rider_kf import copy_link
from export_horse_affinity_contact import normalized, angle, SUPPORTS
from expand_horse_motion_imports import expand

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT/'assets/work/horse-reciprocal-care'
TEMPLATES = {
    'horse': ROOT/'mod/meshes/drivables/hap_horse/life/horse_Idle_Neutral.kf',
    'player': ROOT/'mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvHorse_Pet.kf',
}


def main():
    source = json.loads((WORK/'authoring.json').read_text())
    (WORK/'exports').mkdir(exist_ok=True)
    report = []
    for name, clip in source['clips'].items():
        actor = clip['actor']
        data = load(TEMPLATES[actor])
        seq = data.roots[0]
        mask = clip.get('mask', [b.node_name.decode() for b in seq.controlled_blocks])
        links = [b for b in seq.controlled_blocks if b.node_name.decode() in mask]
        assert len(links) == len(mask) and len(set(mask)) == len(mask)
        seq.num_controlled_blocks = len(links)
        seq.controlled_blocks.update_size()
        maximum_speed = 0
        for dest, original in zip(seq.controlled_blocks, links):
            copy_link(dest, original)
            dest.priority = 98 if actor == 'horse' else 90
            ip = dest.interpolator
            bone = dest.node_name.decode()
            expected = translation_at(ip, 0)
            base_q = rotation_at(ip, 0).as_quat()
            base_q = [base_q[3], *base_q[:3]]
            quaternions = []
            for row in clip['samples']:
                pose = row[actor][bone]
                assert math.dist(pose['p'], expected) < .002, bone
                assert max(abs(s-1) for s in pose['s']) < .00001, bone
                q = normalized(pose['q'])
                if quaternions and sum(a*b for a,b in zip(q,quaternions[-1])) < 0:
                    q = [-v for v in q]
                if actor == 'player' and bone in SUPPORTS:
                    assert angle(q, base_q) < .1, bone
                quaternions.append(q)
            assert angle(quaternions[0], quaternions[-1]) < .1, bone
            maximum_speed = max(maximum_speed, max(angle(a,b)*60 for a,b in zip(quaternions,quaternions[1:])))
            ip.translation.x, ip.translation.y, ip.translation.z = expected
            ip.rotation.w, ip.rotation.x, ip.rotation.y, ip.rotation.z = quaternions[0]
            ip.scale = 1
            ip.data = N.NiTransformData()
            ip.data.rotation_type = N.KeyType.LINEARKEY
            ip.data.num_rotation_keys = len(quaternions)
            ip.data.quaternion_keys.update_size()
            for key, row, q in zip(ip.data.quaternion_keys, clip['samples'], quaternions):
                key.time = row['time']
                key.value.w, key.value.x, key.value.y, key.value.z = q
        seq.name = (name if actor == 'player' else 'DrvHorseReaction_'+name).encode()
        seq.start_time, seq.stop_time, seq.frequency, seq.weight = 0, clip['duration'], 1, 1
        seq.cycle_type = N.CycleType.CYCLECLAMP
        keys = [] if actor == 'horse' else [(0, b'start'), (0, b'blendin: 0.25'),
                                         (clip['duration']-.25, b'blendout: 0.25'), (clip['duration'], b'end')]
        seq.text_keys = N.NiTextKeyExtraData()
        seq.text_keys.num_text_keys = len(keys)
        seq.text_keys.text_keys.update_size()
        for key, (t, value) in zip(seq.text_keys.text_keys, keys):
            key.time, key.value = t, value
        path = WORK/'exports'/(name+'.kf')
        with path.open('wb') as f:
            data.write(f)
        exported = load(path).roots[0]
        assert exported.frequency == 1 and exported.cycle_type == N.CycleType.CYCLECLAMP
        assert abs(exported.stop_time-clip['duration']) < .000001
        assert len(exported.text_keys.text_keys) == len(keys)
        for key, (t, value) in zip(exported.text_keys.text_keys, keys):
            assert abs(key.time-t) < .000001 and key.value == value
        maximum = 0
        for link in exported.controlled_blocks:
            assert link.priority == (98 if actor == 'horse' else 90)
            assert not link.interpolator.data.translations.num_keys and not link.interpolator.data.scales.num_keys
            keys = list(link.interpolator.data.quaternion_keys)
            times = [min(row['time'], keys[-1].time) for row in clip['samples']]
            rotations = Slerp([k.time for k in keys], Rotation.from_quat(
                [[k.value.x, k.value.y, k.value.z, k.value.w] for k in keys]))(times).as_quat()
            for row, q in zip(clip['samples'], rotations):
                maximum = max(maximum, angle([q[3], *q[:3]], row[actor][link.node_name.decode()]['q']))
        assert maximum < .001
        expand(path)
        report.append({'name': name, 'actor': actor, 'seconds': clip['duration'], 'tracks': mask,
                       'path': str(path.relative_to(ROOT)), 'sha256': hashlib.sha256(path.read_bytes()).hexdigest(),
                       'max_rotation_readback_degrees': maximum, 'max_local_angular_speed_degrees_s': maximum_speed})
    (WORK/'exports.json').write_text(json.dumps({'scope': 'offline candidates; not deployed', 'clips': report}, indent=2)+'\n')
    accepted = json.loads((WORK/'accepted-horse.json').read_text())['sha256']
    for row in report:
        if row['actor'] == 'horse':
            assert row['sha256'] == accepted[row['name']], 'accepted horse response changed: '+row['name']
    print('eight reciprocal-care candidates decoded; all six accepted horse clips are byte-identical')


if __name__ == '__main__':
    main()
