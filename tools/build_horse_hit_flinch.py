"""Strip the horse hit clips to the neck, head and tail for hits taken on the move."""
import hashlib
import json
from pathlib import Path
from pyffi.formats.nif import NifFormat as N
from build_vehicle_onebody import load
from finalize_pogo_rider_kf import copy_link

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'mod/meshes/drivables/hap_horse/actions'
OUT = ROOT / 'mod/meshes/drivables/hap_horse/hits'
#spine, pelvis and spine0 carry the legs, the saddle and the root height, so they stay with the gait
BONES = (b'Bip01 Neck', b'Bip01 Neck1', b'Bip01 Neck2', b'Bip01 Head', b'Bip01 Ear L', b'Bip01 Ear R',
         b'Bip01 Jaw') + tuple(f'Bip01 Tail{i:02}'.encode() for i in range(1, 6))
CLIPS = (('HitFrontLeft', 'hit_front_left'), ('HitFrontRight', 'hit_front_right'), ('HitLeft', 'hit_left'),
         ('HitRight', 'hit_right'), ('HitBackLeft', 'hit_back_left'), ('HitBackRight', 'hit_back_right'))


def build():
    OUT.mkdir(parents=True, exist_ok=True)
    report = []
    for name, source in CLIPS:
        data = load(SOURCE / (source + '.kf'))
        seq = data.roots[0]
        links = [b for b in seq.controlled_blocks if b.node_name in BONES]
        assert sorted(b.node_name for b in links) == sorted(BONES), (source, [b.node_name for b in links])
        assert all(isinstance(b.interpolator, N.NiTransformInterpolator) for b in links)
        seconds = seq.stop_time
        assert seq.start_time == 0 and seq.frequency == 1
        seq.num_controlled_blocks = len(links)
        seq.controlled_blocks.update_size()
        for dest, src in zip(seq.controlled_blocks, links):
            copy_link(dest, src)
            dest.priority = 98
        seq.name = ('DrvHorseReaction_' + name).encode()
        seq.cycle_type = N.CycleType.CYCLECLAMP
        seq.text_keys.num_text_keys = 0
        seq.text_keys.text_keys.update_size()
        path = OUT / (name + '.kf')
        with path.open('wb') as f:
            data.write(f)
        report.append({'path': str(path.relative_to(ROOT / 'mod')), 'source': source + '.kf', 'seconds': seconds,
                       'tracks': [b.decode() for b in BONES], 'sha256': hashlib.sha256(path.read_bytes()).hexdigest()})
    dest = ROOT / 'assets/game/horse-hits'
    dest.mkdir(parents=True, exist_ok=True)
    (dest / 'manifest.json').write_text(json.dumps({'files': report}, indent=2) + '\n')
    print('Built', len(report), 'flinch clips')


if __name__ == '__main__':
    build()
