"""Export and independently re-read private social KFs; retain every legacy clip."""
import hashlib
import json
import math
from pathlib import Path
from pyffi.formats.nif import NifFormat as N
from build_vehicle_onebody import load
from build_horse_mounted_pat import rotation_at, translation_at
from finalize_pogo_rider_kf import copy_link
from export_horse_affinity_contact import normalized, angle
from expand_horse_motion_imports import expand

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT/'assets/work/horse-social'
OUT = ROOT/'mod/meshes/drivables/hap_horse/affinity'
TEMPLATE = ROOT/'mod/meshes/drivables/hap_horse/life/horse_Idle_Neutral.kf'


def main():
    document = json.loads((WORK/'authoring.json').read_text())
    OUT.mkdir(parents=True, exist_ok=True)
    report = []
    for name, clip in document['clips'].items():
        data = load(TEMPLATE)
        seq = data.roots[0]
        links = [b for b in seq.controlled_blocks if b.node_name.decode() in clip['mask']]
        assert len(links) == 4
        seq.num_controlled_blocks = len(links)
        seq.controlled_blocks.update_size()
        for dest, source in zip(seq.controlled_blocks, links):
            copy_link(dest, source)
            dest.priority = 98
            ip = dest.interpolator
            bone = dest.node_name.decode()
            expected = translation_at(ip, 0)
            qs = []
            for row in clip['samples']:
                pose = row['horse'][bone]
                assert math.dist(pose['p'], expected) < .002
                assert max(abs(s-1) for s in pose['s']) < .00001
                q = normalized(pose['q'])
                if qs and sum(a*b for a,b in zip(qs[-1],q)) < 0: q = [-v for v in q]
                qs.append(q)
            assert angle(qs[0], qs[-1]) < .001
            ip.translation.x, ip.translation.y, ip.translation.z = expected
            ip.rotation.w, ip.rotation.x, ip.rotation.y, ip.rotation.z = qs[0]
            ip.scale = 1
            ip.data = N.NiTransformData()
            ip.data.rotation_type = N.KeyType.LINEARKEY
            ip.data.num_rotation_keys = len(qs)
            ip.data.quaternion_keys.update_size()
            for key, row, q in zip(ip.data.quaternion_keys, clip['samples'], qs):
                key.time = row['time']
                key.value.w, key.value.x, key.value.y, key.value.z = q
        seq.name = ('DrvHorseReaction_'+name).encode()
        seq.start_time, seq.stop_time, seq.frequency, seq.weight = 0, clip['duration'], 1, 1
        seq.cycle_type = N.CycleType.CYCLECLAMP
        seq.text_keys.num_text_keys = 0
        seq.text_keys.text_keys.update_size()
        path = OUT/(name+'.kf')
        with path.open('wb') as f: data.write(f)
        exported = load(path).roots[0]
        maximum = 0
        for link in exported.controlled_blocks:
            assert link.priority == 98 and not link.interpolator.data.translations.num_keys
            assert not link.interpolator.data.scales.num_keys
            for row in clip['samples']:
                q = rotation_at(link.interpolator, row['time']).as_quat()
                actual = [q[3], *q[:3]]
                maximum = max(maximum, angle(actual, row['horse'][link.node_name.decode()]['q']))
        assert maximum < .001
        expand(path)
        report.append({'name': name, 'path': str(path.relative_to(ROOT)), 'seconds': float(exported.stop_time),
                       'tracks': clip['mask'], 'sha256': hashlib.sha256(path.read_bytes()).hexdigest(),
                       'maximum_rotation_readback_degrees': maximum})
    data = load(ROOT/'mod/meshes/drivables/hap_horse/reactions/CareRide.kf')
    data.roots[0].name = b'DrvHorseReaction_WhistleEars'
    path = OUT/'WhistleEars.kf'
    with path.open('wb') as f: data.write(f)
    expand(path)
    report.append({'name': 'WhistleEars', 'path': str(path.relative_to(ROOT)), 'seconds': 3,
                   'tracks': ['Bip01 Ear L', 'Bip01 Ear R'],
                   'source': 'mod/meshes/drivables/hap_horse/reactions/CareRide.kf',
                   'sha256': hashlib.sha256(path.read_bytes()).hexdigest()})
    (WORK/'exports.json').write_text(json.dumps({'clips': report}, indent=2)+'\n')
    print('exported/re-read five social KFs; legacy 25 files untouched')


if __name__ == '__main__':
    main()
