"""Fit the light plane's pilot to its seat, yoke and footwell."""
import argparse
import math
import json
import struct
from pathlib import Path
import numpy as np
from scipy.spatial.transform import Rotation
from build_hoverbike_rider_kf import SKELETON, set_rotation, fit_limb
from validate_motorcycle_rider_kf import load_nif, animation_pose

ROOT = Path(__file__).resolve().parents[1]
DONOR = ROOT/'mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvVertibirdPilot.kf'
OUTPUT = DONOR.with_name('SpecialIdle_DrvSmallPlanePilot.kf')
SEQUENCE = b'SpecialIdle_DrvSmallPlanePilot'
FORM_ID = 0x0124BA6D
SEAT = (136, 18, 55.8)


def build(output=OUTPUT, sequence_name=SEQUENCE, grip=(54,14,27), foot=(35,12,-23), prepare=None, donor=DONOR):
    data, skeleton = load_nif(donor), load_nif(SKELETON)
    sequence = data.roots[0]
    sequence.name = sequence_name
    links = {b.get_node_name(): b for b in sequence.controlled_blocks}
    if prepare:
        prepare(sequence, skeleton)
    original = animation_pose(skeleton, sequence)
    pelvis = np.array(original(b'Bip01 Pelvis')[1])
    for side, sign in [('L',1),('R',-1)]:
        upper, forearm, hand, finger = [f'Bip01 {side} {p}'.encode()
            for p in ('UpperArm','Forearm','Hand','Finger1')]
        rotation = np.array(original(hand)[0])
        target = pelvis + (-sign*grip[1],grip[0],grip[2])
        for _ in range(40):
            pose = animation_pose(skeleton,sequence)
            set_rotation(links[hand],np.array(pose(forearm)[0]).T@rotation)
            pose = animation_pose(skeleton,sequence)
            offset = np.array(pose(finger)[1])-pose(hand)[1]
            fit_limb(sequence,skeleton,(upper,forearm,hand),f'Bip01 {side} Clavicle'.encode(),
                     target-offset,pelvis+(-sign*16,25,10))
            pose = animation_pose(skeleton,sequence)
            set_rotation(links[hand],np.array(pose(forearm)[0]).T@rotation)
            pose = animation_pose(skeleton,sequence)
            wrist = np.array(pose(hand)[1])
            axis = np.mean([pose(f'Bip01 {side} Finger{i}'.encode())[1] for i in range(1,5)],axis=0)-wrist
            forward = wrist-pose(forearm)[1]
            axis /= np.linalg.norm(axis)
            forward /= np.linalg.norm(forward)
            bend = math.acos(float(np.clip(np.dot(axis,forward),-1,1)))
            if bend <= math.radians(23):
                break
            cross = np.cross(axis,forward)
            rotation = Rotation.from_rotvec(cross/np.linalg.norm(cross)*.8*(bend-math.radians(22.5))).as_matrix()@rotation
        else:
            raise RuntimeError('wrist fit did not converge')
        thigh, calf, foot_bone = [f'Bip01 {side} {p}'.encode() for p in ('Thigh','Calf','Foot')]
        foot_rotation = np.array(original(foot_bone)[0])
        fit_limb(sequence,skeleton,(thigh,calf,foot_bone),b'Bip01 Pelvis',
                 pelvis+(-sign*foot[1],foot[0],foot[2]),pelvis+(-sign*16,36,0))
        pose = animation_pose(skeleton,sequence)
        set_rotation(links[foot_bone],np.array(pose(calf)[0]).T@foot_rotation)
    pose = animation_pose(skeleton,sequence)
    #fixed-wing riders use the golf-cart 180-degree root frame
    set_rotation(links[b'Bip01 NonAccum'],Rotation.from_euler('z',90,degrees=True).as_matrix()
                 @pose(b'Bip01 NonAccum')[0])
    with output.open('wb') as stream:
        data.write(stream)


def install_idle(form_id=FORM_ID, editor_id='DrvSmallPlanePilotIdle', filename=OUTPUT.name):
    from add_hopper_records import (build_record,find_record,header_fields,record_count,
        replace_values,rewrite_record,subrecords)
    from make_esp import write_atomic
    path = ROOT/'dist/New Vegas Drivables.esm'
    source = path.read_bytes()
    editor = editor_id.encode()+b'\0'
    try:
        existing = find_record(source,b'IDLE',form_id)
    except ValueError as error:
        if 'is missing' not in str(error):
            raise
    else:
        assert dict(subrecords(existing))[b'EDID'] == editor
    donor = find_record(source,b'IDLE',0x01000B48)
    model = ('Characters\\_male\\IdleAnims\\Drivables\\'+filename).encode()+b'\0'
    values = replace_values(subrecords(donor),{b'EDID':editor,b'MODL':model})
    result, inserted = rewrite_record(source,b'IDLE',form_id,build_record(b'IDLE',form_id,values))
    result = bytearray(result)
    count_offset,next_offset = header_fields(result)
    assert record_count(result) == record_count(source)+int(inserted)
    struct.pack_into('<I',result,count_offset,record_count(result))
    next_id = struct.unpack_from('<I',result,next_offset)[0]
    struct.pack_into('<I',result,next_offset,max(next_id,(form_id&0xFFFFFF)+1))
    assert path.read_bytes() == source
    write_atomic(path,bytes(result))
    from export_esp_manifest import record
    from make_esp import build_esp,update_metadata
    manifest_path = ROOT/'tools/esp_manifest.json'
    manifest = json.loads(manifest_path.read_text())
    value,_ = record(build_record(b'IDLE',form_id,values),0)
    group = next(g for g in manifest['groups'] if g.get('signature')=='IDLE')
    existing = next((r for r in group['records'] if r['form_id']==value['form_id']),None)
    if existing is None:
        group['records'].append(value)
    else:
        assert existing['editor_id']==value['editor_id']
        existing.clear()
        existing.update(value)
    update_metadata(manifest)
    assert build_esp(manifest)==bytes(result)
    manifest_path.write_text(json.dumps(manifest,indent='\t')+'\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--install-idle',action='store_true')
    args = parser.parse_args()
    build()
    if args.install_idle:
        install_idle()
