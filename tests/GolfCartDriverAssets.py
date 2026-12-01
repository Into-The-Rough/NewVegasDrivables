"""Check exported pose against the cart's native wheel, cushion and floor."""
import argparse
import configparser
import hashlib
import json
from pathlib import Path
import sys
import numpy as np
from scipy.spatial.transform import Rotation

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from fit_golf_cart_driver import OUTPUT, SEQUENCE, FORM_ID, SEAT, SKELETON
from validate_motorcycle_rider_kf import load_nif, animation_pose
from build_small_plane_driver_kf import DONOR
from add_hopper_records import find_record, subrecords, top_groups, records
from build_vertibird_onebody import find, NifFormat as N
from view_audit_report import frame_depths, nearest


def angle(a, b):
    return float(np.degrees(np.arccos(np.clip(np.dot(a,b)/np.linalg.norm(a)/np.linalg.norm(b),-1,1))))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--before', type=Path, required=True)
    args = parser.parse_args()
    clip = load_nif(OUTPUT).roots[0]
    assert clip.name == SEQUENCE and clip.cycle_type == N.CycleType.CYCLELOOP
    assert clip.start_time == 0 and clip.stop_time == 600
    links = {b.get_node_name(): b for b in clip.controlled_blocks}
    assert len(links) == len(clip.controlled_blocks)
    assert {b'Bip01 NonAccum',b'Bip01 Neck',b'Bip01 Neck1'} <= links.keys()
    donor = {b.get_node_name():b for b in load_nif(DONOR).roots[0].controlled_blocks}
    digits = {name for name in donor if b'Thumb' in name or b'Finger' in name}
    for name, b in links.items():
        assert b.priority == 90
        keys = b.interpolator.data
        rotations = [k.value for k in keys.quaternion_keys] or [b.interpolator.rotation]
        values = np.array([(q.x,q.y,q.z,q.w) for q in rotations])
        assert np.isfinite(values).all()
        assert np.allclose(np.linalg.norm(values,axis=1),1,atol=1e-6)
        matrices = Rotation.from_quat(values).as_matrix()
        assert np.allclose(matrices,matrices[0],atol=1e-6)
        if name in digits:
            assert b.interpolator.get_hash() == donor[name].interpolator.get_hash()
        for k in keys.translations.keys:
            assert np.allclose(k.value.as_list(),b.interpolator.translation.as_list(),atol=1e-5)
    assert len(digits) == 30 and digits <= links.keys()
    pose = animation_pose(load_nif(SKELETON),clip)
    point = lambda n: np.array(pose(n.encode())[1])*(-1,-1,1)+SEAT
    pelvis = point('Bip01 Pelvis')
    model = load_nif(ROOT/'mod/meshes/drivables/golf_cart/golf_cart_onebody.nif').roots[0]
    frame = find(model,'RotControl')
    body = find(model,'GolfCartBody')
    t = np.array(body.get_transform(frame).as_list())
    vertices = np.array([v.as_list() for v in body.data.vertices])@t[:3,:3]+t[3,:3]
    triangles = vertices[np.array(list(body.data.get_triangles()))]
    cushion = frame_depths(pelvis,np.array([[0.,0.,-1.]]),triangles)[0]
    assert 4 < cushion < 10, cushion
    centre = np.array((-18.049015,15.696444,82.822174))
    normal = np.array((.819152,0,-.573576))
    centres = triangles.mean(axis=1)
    wheel = triangles[(centres[:,0]>-26)&(centres[:,0]<-10)
                      &(centres[:,2]>73)&(centres[:,2]<93)]
    report = {'cushion_clearance':float(cushion),'limbs':{}}
    for side in 'LR':
        p = lambda n: point(f'Bip01 {side} {n}')
        elbow = angle(p('UpperArm')-p('Forearm'),p('Hand')-p('Forearm'))
        knee = angle(p('Thigh')-p('Calf'),p('Foot')-p('Calf'))
        wrist = angle(p('Hand')-p('Forearm'),
            np.mean([p(f'Finger{i}') for i in range(1,5)],axis=0)-p('Hand'))
        assert 60 < elbow < 160 and 80 < knee < 155 and wrist <= 25
        contact = p('Finger1')
        assert nearest(contact,wheel) < 2
        radial = contact-centre
        assert abs(np.dot(radial,normal)) < 1
        assert 10 < np.linalg.norm(radial) < 12
        floor = frame_depths(p('Foot'),np.array([[0.,0.,-1.]]),triangles)[0]
        assert 6 < floor < 8, floor
        assert abs(p('Foot')[2]-p('Toe0')[2]) < .001
        report['limbs'][side] = dict(elbow=elbow,knee=knee,wrist=wrist,floor=float(floor))
    assert abs(point('Bip01 L Finger1')[2]-point('Bip01 R Finger1')[2]) < .001
    eye = point('Bip01 Head')+(14,0,6)
    assert frame_depths(eye,np.array([[1.,0,0]]),triangles)[0] > 100
    old_ini, ini = configparser.ConfigParser(), configparser.ConfigParser()
    old_ini.read(args.before/'NewVegasDrivables.ini');ini.read(ROOT/'config/NewVegasDrivables.ini')
    for section in old_ini.sections():
        for key,value in old_ini[section].items():
            expected = '24BA6F' if section == 'Vehicle15' and key=='sdriveridleid' else value
            assert ini[section][key] == expected,(section,key)
    payload = (ROOT/'dist/New Vegas Drivables.esm').read_bytes()
    idle = dict(subrecords(find_record(payload,b'IDLE',FORM_ID)))
    assert idle[b'EDID'] == b'DrvGolfCartFittedIdle\0'
    assert idle[b'MODL'].decode().rstrip('\0').endswith(OUTPUT.name)
    current = {form:payload[a:b] for offset,size,_ in top_groups(payload)
               for a,b,signature,form in records(payload,offset,size)}
    before = (args.before/'New Vegas Drivables.esm').read_bytes()
    for offset,size,_ in top_groups(before):
        for a,b,signature,form in records(before,offset,size):
            assert current[form] == before[a:b],hex(form)
    protected = json.loads((args.before.parent/'protected.json').read_text())
    for path,digest in protected.items():
        assert hashlib.sha256(Path(path).read_bytes()).hexdigest()==digest,path
    report['protected_assets'] = len(protected)
    report['eye'] = eye.tolist()
    print(json.dumps(report,indent=2))


if __name__ == '__main__':
    main()
