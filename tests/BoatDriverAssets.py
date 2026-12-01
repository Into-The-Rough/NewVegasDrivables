"""Check the exported boat helm poses, centred and turned, against the boat's seat, wheel, deck and runtime frame."""
import argparse
import configparser
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import numpy as np
from scipy.spatial.transform import Rotation

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from fit_boat_driver import OUTPUT, FORM_ID, SEAT, WHEEL, SKELETON, POSES, HELM_TURN, GRIP_PLACE, clip_path
from validate_motorcycle_rider_kf import load_nif, animation_pose
from build_small_plane_driver_kf import DONOR
from add_hopper_records import find_record, subrecords, top_groups, records
from build_vertibird_onebody import find, NifFormat as N
from view_audit_report import frame_depths, nearest

#vanilla hand meshes, local and untracked
HANDS = ROOT/'assets/source/horse-affinity/samples/meshes/characters/_male'
SPINE = [(b'Bip01 Pelvis', b'Bip01 NonAccum'), (b'Bip01 Spine', b'Bip01 Pelvis'),
         (b'Bip01 Spine1', b'Bip01 Spine'), (b'Bip01 Spine2', b'Bip01 Spine1')]
RIM_RADIUS, RIM_TUBE = 16., 1.8
BLEND_LIMIT = 60.
#the profile key naming each steer side's idle
KEYS = {0: 'sDriverIdleID', -1: 'sDriverIdleLeftID', 1: 'sDriverIdleRightID'}
OWNED = {b'Bip01 NonAccum', b'Bip01 Pelvis', b'Bip01 Spine', b'Bip01 Spine1', b'Bip01 Spine2',
         b'Bip01 Neck', b'Bip01 Neck1', b'Bip01 Head', b'HeadAnims'}


def angle(a, b):
    return float(np.degrees(np.arccos(np.clip(np.dot(a,b)/np.linalg.norm(a)/np.linalg.norm(b),-1,1))))


def local_rotations(clip):
    out = {}
    for b in clip.controlled_blocks:
        keys = b.interpolator.data.quaternion_keys
        q = keys[0].value if keys else b.interpolator.rotation
        out[b.get_node_name()] = Rotation.from_quat((q.x,q.y,q.z,q.w))
    return out


def spine_bends(clip, skeleton):
    #bend of each lower body joint over the donor, about the donor's lateral axis
    donor = load_nif(DONOR).roots[0]
    poses = [animation_pose(skeleton, c) for c in (clip, donor)]
    frames = [{n: np.array(p(n)[0]) for n in {b for pair in SPINE for b in pair}} for p in poses]
    bends = []
    for joint, parent in SPINE:
        rel = [f[parent].T@f[joint] for f in frames]
        change = Rotation.from_matrix(rel[1].T@rel[0]).as_rotvec()
        axis = frames[1][joint]@change
        bends.append(float(np.degrees(np.linalg.norm(change))*np.sign(axis[0])))
    return bends


def skin_hand(path, pose):
    data = load_nif(path)
    shape = next(s for s in data.roots[0].tree() if isinstance(s, N.NiTriBasedGeom) and s.skin_instance)
    vertices = np.array([v.as_list() for v in shape.data.vertices])
    total, weights = np.zeros_like(vertices), np.zeros(len(vertices))
    for bone, bind in zip(shape.skin_instance.bones, shape.skin_instance.data.bone_list):
        rotation, origin = pose(bone.name.decode())
        world = np.eye(4)
        world[:3,:3], world[3,:3] = rotation.T, origin
        index = np.array([w.index for w in bind.vertex_weights], int)
        weight = np.array([w.weight for w in bind.vertex_weights])
        moved = np.c_[vertices[index], np.ones(len(index))]@np.array(bind.get_transform().as_list())@world
        np.add.at(total, index, weight[:,None]*moved[:,:3])
        np.add.at(weights, index, weight)
    skinned = total/weights[:,None]
    triangles = np.array(list(shape.data.get_triangles()))
    a, b, c = (skinned[triangles[:,i]] for i in range(3))
    return np.concatenate([skinned, (a+b+c)/3, (a+b)/2, (b+c)/2, (c+a)/2])


def rim_distance(points):
    offset = points-WHEEL
    return np.hypot(offset[:,0], np.linalg.norm(offset[:,1:], axis=1)-RIM_RADIUS)


def runtime_axis():
    car = (ROOT/'drivables/CarAnim.cpp').read_text()
    rider = (ROOT/'drivables/RiderAnim.cpp').read_text()
    constants = '\n'.join(re.findall(r'constexpr UInt32 k\w*BaseLow = [^;]+;', car+rider))
    axis = rider.split('&s_seatedRiderAxisCorrection,', 1)[1].split(');', 1)[0]
    source = '''#include <cmath>
#include "dynamics/VehiclePresentation.h"
using UInt32 = unsigned int;
struct Config { unsigned driverIdleLow; bool boat; bool fixedWing; };
'''+constants+'''
float Axis(UInt32 s_seatedRiderBaseLow, Config s_cfg, UInt32 s_seatedRiderIdleFormID = 0) { return '''+axis+'''; }
int main() { return fabs(Axis(0, {0x'''+f'{FORM_ID & 0xFFFFFF:06X}'+''', true, false})-3.1415926536f) < 1e-6 ? 0 : 1; }
'''
    with tempfile.TemporaryDirectory(prefix='boat-driver-') as temp:
        path = Path(temp)/'axis.cpp'
        path.write_text(source)
        binary = Path(temp)/'axis'
        subprocess.run(['g++', '-std=c++17', '-I', str(ROOT), str(path), '-o', str(binary)], check=True)
        #the clip's root frame assumes the boat's 180-degree seated axis
        assert subprocess.run([str(binary)]).returncode == 0


def boat_shapes():
    model = load_nif(ROOT/'mod/meshes/drivables/boat02/boat02_onebody.nif').roots[0]
    frame = find(model,'RotControl')
    shapes = {}
    for shape in model.tree():
        if isinstance(shape,N.NiGeometry) and shape.data and not any(
                k in shape.name.decode() for k in ('Cone','Glow','Dead')):
            t = np.array(shape.get_transform(frame).as_list())
            vertices = np.array([v.as_list() for v in shape.data.vertices])@t[:3,:3]+t[3,:3]
            shapes[shape.name.decode()] = vertices[np.array(list(shape.data.get_triangles()))]
    return shapes


def check_pose(side, shapes, ini, payload):
    path, sequence = clip_path(side)
    clip = load_nif(path).roots[0]
    assert clip.name == sequence and clip.cycle_type == N.CycleType.CYCLELOOP
    assert clip.start_time == 0 and clip.stop_time == 600
    links = {b.get_node_name(): b for b in clip.controlled_blocks}
    assert len(links) == len(clip.controlled_blocks)
    assert OWNED <= links.keys()
    digits = {name for name in links if b'Thumb' in name or b'Finger' in name}
    for name, b in links.items():
        assert b.priority == 90, name
        keys = b.interpolator.data
        rotations = [k.value for k in keys.quaternion_keys] or [b.interpolator.rotation]
        values = np.array([(q.x,q.y,q.z,q.w) for q in rotations])
        assert np.isfinite(values).all()
        assert np.allclose(np.linalg.norm(values,axis=1),1,atol=1e-6)
        matrices = Rotation.from_quat(values).as_matrix()
        assert np.allclose(matrices,matrices[0],atol=1e-6), name
        for k in keys.translations.keys:
            assert np.allclose(k.value.as_list(),b.interpolator.translation.as_list(),atol=1e-5)
    assert len(digits) == 30 and digits <= links.keys()
    skeleton = load_nif(SKELETON)
    pose = animation_pose(skeleton,clip)
    point = lambda n: np.array(pose(n.encode())[1])*(-1,-1,1)+SEAT
    #pelvis and lumbar tilt plus a spine straightening that eases up the back, no joint past 12 degrees, no opposing bends
    bends = spine_bends(clip, skeleton)
    assert all(0 < b <= 12.05 for b in bends), bends
    triangles = np.concatenate(list(shapes.values()))
    pelvis = point('Bip01 Pelvis')
    cushion = frame_depths(pelvis,np.array([[0.,0.,-1.]]),shapes['BoatSeat'])[0]
    assert 6 < cushion < 9, cushion
    back = shapes['BoatSeatBack'].reshape(-1,3)[:,0].max()
    assert 10 < pelvis[0]-back < 16
    neck = point('Bip01 Neck')-pelvis
    recline = float(np.degrees(np.arctan2(-neck[0], neck[2])))
    #a relaxed round toward the helm, never reclined or hunched over it
    assert -15 < recline < 5, recline
    stand = shapes['BoatHelmStand'].reshape(-1,3)[:,0].min()
    report = {'pelvis':pelvis.tolist(),'cushion_clearance':float(cushion),'recline':recline,
              'spine_bends':bends,'limbs':{}}
    flip = np.diag((-1.,-1.,1.))
    world = lambda n: (flip@np.array(pose(n.encode())[0]), point(n))
    for hand_side in 'LR':
        p = lambda n: point(f'Bip01 {hand_side} {n}')
        elbow = angle(p('UpperArm')-p('Forearm'),p('Hand')-p('Forearm'))
        knee = angle(p('Thigh')-p('Calf'),p('Foot')-p('Calf'))
        wrist = angle(p('Hand')-p('Forearm'),
            np.mean([p(f'Finger{i}') for i in range(1,5)],axis=0)-p('Hand'))
        assert 110 < elbow < 150 and 70 < knee < 155 and wrist <= 30, (hand_side,elbow,knee,wrist)
        hand = skin_hand(HANDS/('lefthand.nif' if hand_side == 'L' else 'righthand.nif'), world)
        rim = rim_distance(hand)
        #closed on the rim, nothing of the hand inside it
        assert RIM_TUBE-.05 < rim.min() < RIM_TUBE+.3, rim.min()
        touching = hand[rim < RIM_TUBE+.4]-WHEEL
        #a right turn rolls the left hand up over the top of the rim and the right hand down its side
        sign = 1 if hand_side == 'L' else -1
        place = GRIP_PLACE[hand_side][0]-sign*side*HELM_TURN
        contact = angle(touching.mean(axis=0)[1:],(0,1))
        report.setdefault('contact', {})[hand_side] = contact
        assert abs(contact-place) < 10, (hand_side,place,contact)
        assert np.sign(touching.mean(axis=0)[1]) == sign
        floor = frame_depths(p('Foot'),np.array([[0.,0.,-1.]]),triangles)[0]
        assert 6 < floor < 8, floor
        assert abs(p('Foot')[2]-p('Toe0')[2]) < .001
        assert p('Toe0')[0] < stand-4
        report['limbs'][hand_side] = dict(elbow=elbow,knee=knee,wrist=wrist,floor=float(floor),
                                     rim_clearance=float(rim.min()-RIM_TUBE))
    head = np.diag((-1,-1,1))@np.array(pose(b'Bip01 Head')[0])
    gaze = head[:,1]
    #a turned pose looks into the corner, the centre pose straight down the bow
    assert gaze[0] > .9 and -.1 < gaze[2] < 0
    assert abs(gaze[1]) < .01 if not side else -side*gaze[1] > .1
    assert head[2,0] > .9
    eye = point('Bip01 Head')+(14,0,6)
    assert frame_depths(eye,np.array([[1.,0,0]]),triangles)[0] > 100
    assert nearest(eye,shapes['BoatHelmWheel']) > 15
    _, form, editor = POSES[side]
    assert ini['Vehicle35'][KEYS[side]] == f'{form & 0xFFFFFF:06X}'
    idle = subrecords(find_record(payload,b'IDLE',form))
    shared = subrecords(find_record(payload,b'IDLE',0x01000B48))
    assert dict(idle)[b'EDID'] == editor.encode()+b'\0'
    assert dict(idle)[b'MODL'] == b'Characters\\_male\\IdleAnims\\Drivables\\'+path.name.encode()+b'\0'
    assert [s for s in idle if s[0] not in (b'EDID',b'MODL')] == [s for s in shared if s[0] not in (b'EDID',b'MODL')]
    manifest = json.loads((ROOT/'tools/esp_manifest.json').read_text())
    group = next(g for g in manifest['groups'] if g.get('signature') == 'IDLE')
    assert any(r['form_id'] == f'{form:08X}' and r['editor_id'] == editor for r in group['records'])
    report['eye'] = eye.tolist()
    report['gaze_pitch'] = float(np.degrees(np.arcsin(gaze[2])))
    report['gaze_yaw'] = float(np.degrees(np.arctan2(gaze[1], gaze[0])))
    return report


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--before', type=Path)
    args = parser.parse_args()
    shapes = boat_shapes()
    rim = shapes['BoatHelmWheel'].reshape(-1,3)
    assert np.allclose(rim.mean(axis=0),WHEEL,atol=.01)
    runtime_axis()
    ini = configparser.ConfigParser()
    ini.optionxform = str
    ini.read(ROOT/'config/NewVegasDrivables.ini')
    boat = ini['Vehicle35']
    assert boat['bBoat'] == '1' and boat['sForm'] == 'New Vegas Drivables.esm|000C14'
    assert boat['sDriverIdleID'] == f'{FORM_ID & 0xFFFFFF:06X}'
    assert float(boat['fHelmTurn']) == HELM_TURN
    assert [float(boat[k]) for k in ('fDriverSeatFwd','fDriverSeatSide','fDriverSeatZ')] == SEAT.tolist()
    payload = (ROOT/'dist/New Vegas Drivables.esm').read_bytes()
    report = {POSES[side][0].lower(): check_pose(side, shapes, ini, payload) for side in POSES}
    #the engine crossfades steer idles bone by bone, a big local turn swings the wrist round mid blend
    centre = local_rotations(load_nif(clip_path(0)[0]).roots[0])
    for side in (-1, 1):
        steer = local_rotations(load_nif(clip_path(side)[0]).roots[0])
        turns = {name: np.degrees((centre[name].inv()*steer[name]).magnitude()) for name in centre}
        worst = max(turns, key=turns.get)
        assert turns[worst] < BLEND_LIMIT, (side, worst, turns[worst])
        report[POSES[side][0].lower()]['largest_blend_turn'] = [worst.decode(), round(float(turns[worst]),1)]
    if args.before:
        old_ini = configparser.ConfigParser()
        old_ini.optionxform = str
        old_ini.read(args.before/'NewVegasDrivables.ini')
        for section in old_ini.sections():
            for key, value in old_ini[section].items():
                expected = boat['sDriverIdleID'] if (section,key) == ('Vehicle35','sDriverIdleID') else value
                assert ini[section][key] == expected, (section,key)
        assert set(old_ini.sections()) == set(ini.sections())
        current = {form:payload[a:b] for offset,size,_ in top_groups(payload)
                   for a,b,signature,form in records(payload,offset,size)}
        before = (args.before/'New Vegas Drivables.esm').read_bytes()
        count = 0
        for offset,size,_ in top_groups(before):
            for a,b,signature,form in records(before,offset,size):
                assert current[form] == before[a:b],hex(form)
                count += 1
        assert len(current) == count+1
        report['prior_records_identical'] = count
    print(json.dumps(report,indent=2))


if __name__ == '__main__':
    main()
