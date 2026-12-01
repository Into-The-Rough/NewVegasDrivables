"""Append fitted rein-only tracks while preserving every original horse track."""
import hashlib
import json
from pathlib import Path
from horse_motion_sources import SOURCE

from pyffi.formats.nif import NifFormat
from validate_hap_rider_kf import load_nif

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT/'build/horse-motion-implementation'


def add_track(sequence,name,rows,priority):
    block = sequence.add_controlled_block()
    block.node_name = name.encode()
    block.property_type = b''
    block.controller_type = b'NiTransformController'
    block.variable_1 = block.variable_2 = b''
    block.priority = priority
    interp = NifFormat.NiTransformInterpolator()
    interp.scale = 1
    track = NifFormat.NiTransformData()
    track.rotation_type = 1
    track.num_rotation_keys = len(rows)
    track.quaternion_keys.update_size()
    track.translations.interpolation = 1
    track.translations.num_keys = len(rows)
    track.translations.keys.update_size()
    previous = None
    for row,rotation,translation in zip(rows,track.quaternion_keys,track.translations.keys):
        pose = row['horse'][name]
        q = pose['q']
        assert max(abs(value-1) for value in pose['s'])<.001
        if previous and sum(a*b for a,b in zip(previous,q))<0:
            q = [-value for value in q]
        rotation.time = translation.time = row['time']
        rotation.value.w,rotation.value.x,rotation.value.y,rotation.value.z = q
        translation.value.x,translation.value.y,translation.value.z = pose['p']
        previous = q
    first = rows[0]['horse'][name]
    interp.translation.x,interp.translation.y,interp.translation.z = first['p']
    interp.rotation.w,interp.rotation.x,interp.rotation.y,interp.rotation.z = first['q']
    interp.data = track
    block.interpolator = interp


def main():
    report = json.loads((WORK/'reins/report.json').read_text())
    assert len(report)==17 and all(row['grip_contact']<.01 for row in report.values())
    manifest = []
    for gait,entry in report.items():
        relative = Path('meshes/drivables/hap_horse')/entry['horse_clip']
        source = WORK/'staged'/relative if gait.startswith('Canter') else WORK/'shared-horse'/relative if gait.startswith('Sprint') else SOURCE/relative
        output = WORK/'full-staged'/relative
        data = load_nif(source)
        sequence = data.roots[0]
        original = sequence.num_controlled_blocks
        rows = json.loads((WORK/'reins'/(gait+'.json')).read_text())
        duration = rows[-1]['time']
        assert abs(sequence.stop_time-duration)<.0001
        for row in rows:
            row['time'] *= sequence.stop_time/duration
        for name in sorted(rows[0]['horse']):
            assert name.startswith('DrvHorseRein')
            add_track(sequence,name,rows,30)
        assert sequence.num_controlled_blocks==original+4
        output.parent.mkdir(parents=True,exist_ok=True)
        with output.open('wb') as stream:
            data.write(stream)
        manifest.append({'path':str(relative),'original_tracks':original,'rein_tracks':4,
                         'sha256':hashlib.sha256(output.read_bytes()).hexdigest()})
    data=load_nif(WORK/'staged/meshes/drivables/hap_horse/locomotion/mtdodgeforward.kf')
    sequence=data.roots[0]
    sequence.name=b'DrvHorseReins_Stowed'
    sequence.start_time=0
    sequence.stop_time=1
    sequence.num_controlled_blocks=0
    sequence.controlled_blocks.update_size()
    sequence.text_keys.num_text_keys=2
    sequence.text_keys.text_keys.update_size()
    for key,(time,value) in zip(sequence.text_keys.text_keys,((0,b'start'),(1,b'end'))):
        key.time,key.value=time,value
    rows=json.loads((WORK/'reins/Stowed.json').read_text())
    for name in sorted(rows[0]['horse']):add_track(sequence,name,rows,100)
    with (WORK/'full-staged/meshes/drivables/hap_horse/reins_stowed.kf').open('wb') as stream:data.write(stream)
    (WORK/'full-staged/reins-animation-manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
    print('exported paired grip and guide tracks for',len(manifest),'horse KFs')


if __name__=='__main__':
    main()
