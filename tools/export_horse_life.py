"""Export private native presentation clips; ordinary event-owning KFs stay intact."""
import hashlib
import json
from pathlib import Path

from pyffi.formats.nif import NifFormat
from validate_hap_rider_kf import load_nif
from export_horse_rein_animation import add_track

ROOT=Path(__file__).resolve().parents[1]


def main():
    work=ROOT/'build/horse-life';source=ROOT/'assets/game/horse-motion-native-candidate/meshes'
    output=work/'staged/meshes/drivables/hap_horse/life';output.mkdir(parents=True,exist_ok=True)
    report=json.loads((work/'authoring.json').read_text());manifest=[]
    assert len(report)==52
    for name,entry in report.items():
        rows=json.loads((work/(name+'.json')).read_text());gait=name.split('_')[0]
        for kind in ('horse','rider'):
            template=(source/'drivables/hap_horse'/entry['horse_source'] if kind=='horse' else
                      source/'characters/_male/idleanims/drivables/horse_pack'/('SpecialIdle_DrvHorse_Rider_'+gait+'.kf'))
            data=load_nif(template);sequence=data.roots[0]
            sequence.name=('DrvHorseLife_'+kind+'_'+name).encode()
            duration=30 if gait=='Idle' else load_nif(source/'characters/_male/idleanims/drivables/horse_pack'/('SpecialIdle_DrvHorse_Rider_'+gait+'.kf')).roots[0].stop_time
            sequence.start_time=0;sequence.stop_time=duration;sequence.frequency=sequence.weight=1
            sequence.cycle_type=0;sequence.num_controlled_blocks=0;sequence.controlled_blocks.update_size()
            sequence.text_keys.num_text_keys=4;sequence.text_keys.text_keys.update_size()
            for key,(time,value) in zip(sequence.text_keys.text_keys,[(0,b'start'),(0,b'm:stride'),
                      (duration/2,b'm:stride_half'),(duration,b'end')]):key.time,key.value=time,value
            adapted=[{'time':row['time']*duration/entry['duration'],'horse':row[kind]} for row in rows]
            #the rider armature carries engine-owned attachment nodes (Weapon, Camera3rd, HeadAnims), clips key bones only
            for bone in sorted(rows[0][kind]):
                if kind=='rider' and not bone.startswith('Bip01'):continue
                add_track(sequence,bone,adapted,97)
            path=output/(kind+'_'+name+'.kf')
            with path.open('wb') as stream:data.write(stream)
            manifest.append({'path':path.relative_to(work/'staged').as_posix(),
                             'sha256':hashlib.sha256(path.read_bytes()).hexdigest(),
                             'source_sha256':hashlib.sha256(template.read_bytes()).hexdigest(),
                             'tracks':sequence.num_controlled_blocks})
    (work/'manifest.json').write_text(json.dumps({'files':manifest},indent=2)+'\n')
    print('LIFE EXPORT',len(manifest),'clips')


if __name__=='__main__':main()
