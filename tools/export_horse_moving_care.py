"""Export the isolated moving-care study as private, unregistered KF candidates."""
import hashlib
import io
import json
import math
from pathlib import Path

from pyffi.formats.nif import NifFormat as N
from validate_hap_rider_kf import load_nif
from finalize_pogo_rider_kf import copy_link
from build_horse_mounted_pat import translation_at

ROOT=Path(__file__).resolve().parents[1]
WORK=ROOT/'assets/work/horse-moving-care'
TEMPLATES={
    'horse':ROOT/'mod/meshes/drivables/hap_horse/locomotion/mtfastforward.kf',
    'rider':ROOT/'mod/meshes/characters/_male/idleanims/drivables/horse_pack/SpecialIdle_DrvHorse_Rider_Trot.kf'}
RIDER_SKELETON=ROOT/'assets/work/wheelchair/rider_sources/vanilla_skeleton.nif'
INVALID=-3.4028234663852886e38


def build(kind,document):
    data=load_nif(TEMPLATES[kind]);seq=data.roots[0]
    mask=document[kind+'_mask']
    template=load_nif(TEMPLATES[kind]).roots[0]
    links={block.node_name.decode():block for block in template.controlled_blocks}
    rest={block.name.decode():block for block in load_nif(RIDER_SKELETON).get_global_iterator()
          if isinstance(block,N.NiNode)} if kind=='rider' else {}
    missing=set(mask)-set(links)
    if missing-{'Bip01 R ForeTwist'}:raise ValueError(f'{kind}: missing template bones {missing}')
    selected=[links.get(name,links.get('Bip01 R Hand')) for name in mask]
    seq.num_controlled_blocks=len(selected);seq.controlled_blocks.update_size()
    rows=document['samples'];maximum_translation_error=0
    for name,block,source in zip(mask,seq.controlled_blocks,selected):
        copy_link(block,source);block.node_name=name.encode()
        original=source.interpolator
        for row in rows:
            pose=row[kind][name]
            if kind=='rider':
                expected=rest[name].translation.as_list() if name in missing else translation_at(original,row['time']%document['gait_seconds'])
                error=math.dist(pose['p'],expected)
                maximum_translation_error=max(maximum_translation_error,error)
                if error>.002: raise ValueError(f'{name}: changes limb translation by {error}')
            if max(abs(v-1) for v in pose['s'])>.0001:
                raise ValueError(name+': scales a bone')
        block.priority=98
        ip=N.NiTransformInterpolator();track=N.NiTransformData()
        ip.data=track;ip.scale=INVALID
        ip.translation.x=ip.translation.y=ip.translation.z=INVALID
        track.rotation_type=N.KeyType.LINEARKEY
        track.num_rotation_keys=len(rows);track.quaternion_keys.update_size()
        if kind=='horse':
            track.translations.interpolation=N.KeyType.LINEARKEY
            track.translations.num_keys=len(rows);track.translations.keys.update_size()
        previous=None
        for index,(row,key) in enumerate(zip(rows,track.quaternion_keys)):
            q=row[kind][name]['q']
            length=math.sqrt(sum(v*v for v in q))
            if not all(math.isfinite(v) for v in q) or abs(length-1)>.001:
                raise ValueError(name+': invalid quaternion')
            q=[v/length for v in q]
            if previous and sum(a*b for a,b in zip(q,previous))<0:q=[-v for v in q]
            key.time=row['time'];key.value.w,key.value.x,key.value.y,key.value.z=q
            previous=q
            if kind=='horse':
                position=track.translations.keys[index];position.time=row['time']
                position.value.x,position.value.y,position.value.z=row[kind][name]['p']
        block.interpolator=ip
    seq.name=('DrvHorseMovingCare_'+('Reins' if kind=='horse' else 'Rider')+'_Trot_R').encode()
    seq.start_time=0;seq.stop_time=document['duration'];seq.frequency=seq.weight=1
    seq.cycle_type=N.CycleType.CYCLECLAMP
    seq.text_keys=N.NiTextKeyExtraData();seq.text_keys.num_text_keys=0
    seq.text_keys.text_keys.update_size()
    buffer=io.BytesIO();data.write(buffer);blob=buffer.getvalue()
    decoded=N.Data();decoded.read(io.BytesIO(blob));readback=decoded.roots[0]
    if readback.num_controlled_blocks!=len(mask) or readback.text_keys.num_text_keys:
        raise ValueError('private ownership changed on export')
    if [block.node_name.decode() for block in readback.controlled_blocks]!=mask:
        raise ValueError('private track order changed on export')
    if any(block.priority!=98 for block in readback.controlled_blocks):
        raise ValueError('private priority changed on export')
    maximum_rotation_error=0
    for block in readback.controlled_blocks:
        name=block.node_name.decode()
        track=block.interpolator.data
        if track.translations.num_keys!=(len(rows) if kind=='horse' else 0):
            raise ValueError('private translation ownership changed on export')
        if track.num_rotation_keys!=len(rows) or abs(track.quaternion_keys[0].time)>1e-7 or abs(track.quaternion_keys[-1].time-document['duration'])>1e-6:
            raise ValueError('private time coverage changed on export')
        for row,key in zip(rows,block.interpolator.data.quaternion_keys):
            q=[key.value.w,key.value.x,key.value.y,key.value.z]
            dot=abs(sum(a*b for a,b in zip(q,row[kind][name]['q'])))
            norm=math.sqrt(sum(v*v for v in q)*sum(v*v for v in row[kind][name]['q']))
            maximum_rotation_error=max(maximum_rotation_error,math.degrees(2*math.acos(min(1,dot/norm))))
    return blob,{'tracks':mask,'duration':seq.stop_time,'samples':len(rows),
        'max_native_limb_translation_difference':maximum_translation_error,
        'max_serialized_rotation_error_degrees':maximum_rotation_error,
        'source':TEMPLATES[kind].relative_to(ROOT).as_posix(),
        'source_sha256':hashlib.sha256(TEMPLATES[kind].read_bytes()).hexdigest()}


def main():
    document=json.loads((WORK/'authoring.json').read_text())
    output=WORK/'exports';output.mkdir(exist_ok=True)
    report={'scope':'offline unregistered KF candidates; native blend, phase admission and cancellation remain unproven',
        'rider_skeleton':{'path':RIDER_SKELETON.relative_to(ROOT).as_posix(),'sha256':hashlib.sha256(RIDER_SKELETON.read_bytes()).hexdigest()},
        'extra_track':'Bip01 R ForeTwist is absent from accepted Trot KF; its translation is verified against the original vanilla skeleton and only rotation is exported.',
        'authoring_sha256':hashlib.sha256((WORK/'authoring.json').read_bytes()).hexdigest(),
        'source_blend_sha256':hashlib.sha256((WORK/'moving-care-trot.blend').read_bytes()).hexdigest(),'clips':{}}
    for kind in TEMPLATES:
        blob,entry=build(kind,document)
        path=output/('MovingCare_'+kind.title()+'_Trot_R.kf');path.write_bytes(blob)
        entry.update(path=path.relative_to(ROOT).as_posix(),sha256=hashlib.sha256(blob).hexdigest())
        report['clips'][kind]=entry
    (output/'export-report.json').write_text(json.dumps(report,indent=2)+'\n')
    print('EXPORTED',json.dumps(report['clips']))


if __name__=='__main__':main()
