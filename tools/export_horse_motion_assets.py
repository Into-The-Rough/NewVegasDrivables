"""Write fitted local transforms into copies of the existing native KF tracks."""
import argparse
import hashlib
import json
import shutil
from pathlib import Path
from horse_motion_sources import SOURCE

from pyffi.formats.nif import NifFormat
from validate_hap_rider_kf import load_nif

ROOT = Path(__file__).resolve().parents[1]
CANTER = ROOT / 'build/horse-motion-implementation/canter'
HORSE = SOURCE / 'meshes/drivables/hap_horse'
RIDER = SOURCE / 'meshes/characters/_male/idleanims/drivables/horse_pack'
CLIPS = {'Canter':'mtdodgeforward.kf', 'CanterLeft':'mtjumploopleft.kf', 'CanterRight':'mtjumploopright.kf'}


def write_clip(template, output, rows, actor, source_phase=0):
    data = load_nif(template)
    sequence = data.roots[0]
    assert abs(sequence.stop_time-rows[-1]['time']) < 1e-6
    for block in sequence.controlled_blocks:
        name = block.get_node_name().decode()
        poses = [row[actor][name] for row in rows]
        if name in ('Bip01', 'Bip01 NonAccum'):
            continue
        assert max(abs(s-1) for pose in poses for s in pose['s']) < .001, name
        track = NifFormat.NiTransformData()
        track.rotation_type = 1
        track.num_rotation_keys = len(rows)
        track.quaternion_keys.update_size()
        track.translations.interpolation = 1
        track.translations.num_keys = len(rows)
        track.translations.keys.update_size()
        previous = None
        for row, pose, rotation, translation in zip(rows, poses, track.quaternion_keys, track.translations.keys):
            q = pose['q']
            if previous and sum(a*b for a,b in zip(previous,q)) < 0:
                q = [-v for v in q]
            rotation.time = translation.time = row['time']
            rotation.value.w, rotation.value.x, rotation.value.y, rotation.value.z = q
            translation.value.x, translation.value.y, translation.value.z = pose['p']
            previous = q
        block.interpolator.data = track
    keys = [(key.time, key.value) for key in sequence.text_keys.text_keys]
    keys += [(0,b'm:stride'), (sequence.stop_time/2,b'm:stride_half')]
    if source_phase:
        keys.append((sequence.stop_time*source_phase,b'drv:source_phase'))
    keys.sort(key=lambda key:key[0])
    sequence.text_keys.num_text_keys = len(keys)
    sequence.text_keys.text_keys.update_size()
    for key,(time,value) in zip(sequence.text_keys.text_keys,keys):
        key.time, key.value = time,value
    output.parent.mkdir(parents=True,exist_ok=True)
    with output.open('wb') as stream:
        data.write(stream)
    return {'path':str(output),
            'template_sha256':hashlib.sha256(template.read_bytes()).hexdigest(),
            'sha256':hashlib.sha256(output.read_bytes()).hexdigest(),
            'tracks':sequence.num_controlled_blocks,'samples':len(rows)}


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--output',type=Path,default=ROOT/'build/horse-motion-implementation/staged')
    parser.add_argument('--shared-tack',action='store_true')
    args=parser.parse_args()
    manifest=[]
    if args.shared_tack:
        assert args.output.resolve() != (ROOT/'build/horse-motion-implementation/staged').resolve(), 'keep the checked canter checkpoint separate'
        shutil.copytree(ROOT/'build/horse-motion-implementation/staged',args.output,dirs_exist_ok=True)
        source=ROOT/'build/horse-motion-implementation/shared-tack'
        report=json.loads((source/'report.json').read_text())
        assert len(report)==14 and all(row.get('wrist_target_error',0)<.01 and row['minimum_clearance']>0 and row['maximum_sole_tread_error']<1 and row['maximum_lateral']<.5 for row in report.values())
        sprint_files={'Sprint':'mtfastbackward.kf','SprintLeft':'mtdodgeleft.kf','SprintRight':'mtdodgeright.kf'}
        for gait in report:
            rows=json.loads((source/(gait+'.json')).read_text())
            template=RIDER/('SpecialIdle_DrvHorse_Rider_'+gait+'.kf')
            manifest.append(write_clip(template,args.output/template.relative_to(SOURCE),rows,'rider'))
            if gait in sprint_files:
                template=HORSE/'locomotion'/sprint_files[gait]
                relative=template.relative_to(SOURCE)
                intermediate=ROOT/'build/horse-motion-implementation/shared-horse'/relative
                write_clip(template,intermediate,rows,'horse',report[gait]['source_phase_offset'])
                manifest.append(write_clip(template,args.output/relative,rows,'horse',report[gait]['source_phase_offset']))
        (args.output/'shared-tack-manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
        print('exported',len(manifest),'paired shared-tack KFs')
        return
    for gait,file in CLIPS.items():
        rows=json.loads((CANTER/(gait+'.json')).read_text())
        for actor,template in [('horse',HORSE/'locomotion'/file),('rider',RIDER/('SpecialIdle_DrvHorse_Rider_'+gait+'.kf'))]:
            output=args.output/template.relative_to(SOURCE)
            manifest.append(write_clip(template,output,rows,actor))
    (args.output/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
    print('exported',len(manifest),'candidate KFs')


if __name__=='__main__':
    main()
