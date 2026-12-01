"""Replace only the six arm tracks in the paired riding candidate."""
import json
from pathlib import Path

from pyffi.formats.nif import NifFormat
from validate_hap_rider_kf import load_nif

ROOT=Path(__file__).resolve().parents[1]


def main():
    work=ROOT/'build/horse-motion-implementation'
    relative=Path('meshes/characters/_male/idleanims/drivables/horse_pack')
    for path in sorted((work/'arm-fit').glob('*.json')):
        rows=json.loads(path.read_text());name='SpecialIdle_DrvHorse_Rider_'+path.stem+'.kf'
        data=load_nif(work/'full-staged'/relative/name);sequence=data.roots[0];changed=0
        for block in sequence.controlled_blocks:
            bone=block.get_node_name().decode()
            if bone not in rows[0]['rider']:continue
            track=NifFormat.NiTransformData();track.rotation_type=1
            track.num_rotation_keys=track.translations.num_keys=len(rows)
            track.quaternion_keys.update_size();track.translations.interpolation=1;track.translations.keys.update_size()
            previous=None
            for row,rotation,translation in zip(rows,track.quaternion_keys,track.translations.keys):
                pose=row['rider'][bone];q=pose['q']
                assert max(abs(v-1) for v in pose['s'])<.001
                if previous and sum(a*b for a,b in zip(previous,q))<0:q=[-v for v in q]
                rotation.time=translation.time=row['time']*sequence.stop_time/rows[-1]['time']
                rotation.value.w,rotation.value.x,rotation.value.y,rotation.value.z=q
                translation.value.x,translation.value.y,translation.value.z=pose['p'];previous=q
            block.interpolator.data=track;changed+=1
        assert changed==6,(path,changed)
        output=work/'arm-staged'/relative/name;output.parent.mkdir(parents=True,exist_ok=True)
        with output.open('wb') as stream:data.write(stream)
    print('exported 17 rider clips with six corrected arm tracks each')


if __name__=='__main__':main()
