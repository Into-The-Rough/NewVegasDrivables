"""Build private partial-body reactions; mounted head yaw remains owned by steering."""
import hashlib
import json
import math
from pathlib import Path
import numpy as np
from scipy.spatial.transform import Rotation
from pyffi.formats.nif import NifFormat as N
from build_vehicle_onebody import load
from finalize_pogo_rider_kf import copy_link
from build_horse_mounted_pat import rotation_at, translation_at

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'mod/meshes/drivables/hap_horse/reactions'
HORSE = ROOT / 'mod/meshes/drivables/hap_horse/life/horse_Idle_Neutral.kf'
PACK = ROOT / 'mod/meshes/characters/_male/idleanims/drivables/horse_pack'
EARS = (b'Bip01 Ear L', b'Bip01 Ear R')
HEAD = EARS + (b'Bip01 Neck2', b'Bip01 Head')
ARM = (b'Bip01 R Hand',)
GAITS = ('Idle','Walk','WalkBack','WalkLeft','WalkRight','Trot','TrotLeft','TrotRight',
         'Gallop','GallopLeft','GallopRight','Sprint','SprintLeft','SprintRight','Canter','CanterLeft','CanterRight')
NAMES = ('CareStill', 'CareRide', 'Greeting', 'AlarmStill', 'AlarmRide',
         'RecoveryStill', 'RecoveryRide', 'Tail') + tuple('Calm'+g for g in GAITS)

def smooth(x):
    x = np.clip(x, 0, 1)
    return x*x*x*(x*(x*6-15)+10)

def build():
    OUT.mkdir(parents=True, exist_ok=True)
    report = []
    (OUT/'CalmRider.kf').unlink(missing_ok=True)
    for name in NAMES:
        calm = name.startswith('Calm')
        seconds = 4 if name == 'Tail' else 3
        source = (ROOT / 'mod/meshes/drivables/hap_horse/actions/SpecialIdle_DrvHorse_Crap.kf'
                  if name == 'Tail' else PACK / ('SpecialIdle_DrvHorse_Rider_'+name[4:]+'.kf')
                  if calm else HORSE)
        data = load(source)
        seq = data.roots[0]
        if calm: seconds = seq.stop_time
        names = (tuple(f'Bip01 Tail{i:02}'.encode() for i in range(1,6)) if name == 'Tail'
                 else ARM if calm else EARS if name.endswith('Ride') else HEAD)
        links = [b for b in seq.controlled_blocks if b.node_name in names]
        assert set(b.node_name for b in links) == set(names)
        seq.num_controlled_blocks = len(links)
        seq.controlled_blocks.update_size()
        for dest, src in zip(seq.controlled_blocks, links):
            copy_link(dest, src)
            dest.priority = 98
            if name == 'Tail':
                continue
            ip = dest.interpolator
            times = np.linspace(0, seconds, max(2,round(seconds*120)+1)) if calm else np.linspace(0,3,91)
            reference = [rotation_at(ip,float(t)) for t in times] if calm else None
            rest = rotation_at(ip, 0)
            ip.translation.x, ip.translation.y, ip.translation.z = ([-3.4028234663852886e38]*3
                if calm else translation_at(ip, 0))
            if calm: ip.scale = -3.4028234663852886e38
            ip.data = N.NiTransformData()
            track = ip.data
            track.rotation_type = N.KeyType.LINEARKEY
            track.num_rotation_keys = len(times)
            track.quaternion_keys.update_size()
            for i, key in enumerate(track.quaternion_keys):
                t = float(times[i])
                envelope = smooth(t/.65) * smooth((seconds-t)/1.15)
                ear = dest.node_name in EARS
                side = -1 if dest.node_name == EARS[0] else 1
                alarm = name.startswith('Alarm')
                if calm:
                    angles = (0, 7, 0)
                elif ear:
                    angles = (0, side*(18 if alarm else -10)*envelope,
                              side*4*envelope*math.sin(t*math.pi))
                else:
                    #small local pitch; neck yaw and the saddle are not reaction tracks
                    angles = (0, (3 if alarm else -2)*envelope, 0)
                q = (Rotation.from_euler('xyz', angles, degrees=True)*(reference[i] if calm else rest)).as_quat()
                key.time = t
                key.value.x, key.value.y, key.value.z, key.value.w = q
        seq.name = ('DrvHorseReaction_'+name).encode()
        seq.start_time, seq.stop_time, seq.frequency = 0, seconds, 1
        seq.cycle_type = N.CycleType.CYCLELOOP if calm else N.CycleType.CYCLECLAMP
        seq.text_keys.num_text_keys = 0
        seq.text_keys.text_keys.update_size()
        path = OUT/(name+'.kf')
        with path.open('wb') as f: data.write(f)
        report.append({'path':str(path.relative_to(ROOT/'mod')), 'seconds':seconds,
                       'tracks':[x.decode() for x in names], 'loop':calm, 'sha256':hashlib.sha256(path.read_bytes()).hexdigest()})
    dest = ROOT/'assets/game/horse-reactions'
    dest.mkdir(parents=True,exist_ok=True)
    (dest/'manifest.json').write_text(json.dumps({'files':report},indent=2)+'\n')
    print('Built',len(report),'private clips; no action-group text keys')

if __name__ == '__main__': build()
