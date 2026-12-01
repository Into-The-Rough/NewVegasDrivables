"""Check the hovercraft driver's centre, left and right poses against the hull's saddle, console, floor, the handlebar
turned as BoatRuntime turns it, and the runtime frame."""
import configparser
import json
import re
from pathlib import Path
import sys
import numpy as np
from scipy.spatial.transform import Rotation

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from fit_hovercraft_driver import (FORM_ID, SEAT, PELVIS, BAR, BAR_RADIUS, BAR_END, HANDS, SKELETON, MODEL, POSES,
                                   HELM_TURN, WRIST_BEND, Helm, clip_path, grip_gap, hull, lever_points, make_z_rotation)
from validate_motorcycle_rider_kf import load_nif, animation_pose
from add_hopper_records import find_record, subrecords
from build_vertibird_onebody import find, NifFormat as N
from view_audit_report import frame_depths, nearest
sys.path.insert(0, str(ROOT/'tests'))
import BoatDriverAssets as boat_driver

OWNED = {b'Bip01 NonAccum', b'Bip01 Pelvis', b'Bip01 Spine', b'Bip01 Spine1', b'Bip01 Spine2',
         b'Bip01 Neck', b'Bip01 Neck1', b'Bip01 Head', b'HeadAnims'}
SPINE = ['Pelvis', 'Spine', 'Spine1', 'Spine2', 'Neck']


def angle_between(a, b):
    return float(np.degrees(np.arccos(np.clip(np.dot(a, b)/np.linalg.norm(a)/np.linalg.norm(b), -1, 1))))


def skinned(path, pose, place=hull):
    """every skinned shape of a nif posed into the hull frame, as points, triangles and owning bones"""
    data = load_nif(path)
    out = []
    for shape in data.roots[0].tree():
        if not (isinstance(shape, N.NiTriBasedGeom) and shape.skin_instance):
            continue
        vertices = np.c_[np.array([v.as_list() for v in shape.data.vertices]), np.ones(shape.data.num_vertices)]
        total, weights = np.zeros((len(vertices), 3)), np.zeros(len(vertices))
        owner = np.zeros(len(vertices))
        names = [b.name for b in shape.skin_instance.bones]
        best = np.empty(len(vertices), object)
        for name, bind in zip(names, shape.skin_instance.data.bone_list):
            rotation, origin = pose(name)
            index = np.array([w.index for w in bind.vertex_weights], int)
            weight = np.array([w.weight for w in bind.vertex_weights])
            moved = (vertices[index]@np.array(bind.get_transform().as_list()))[:, :3]@np.array(rotation).T+origin
            np.add.at(total, index, weight[:, None]*moved)
            np.add.at(weights, index, weight)
            heavier = weight > owner[index]
            owner[index[heavier]] = weight[heavier]
            best[index[heavier]] = name
        out.append((place(total/weights[:, None]), np.array(list(shape.data.get_triangles())), best))
    return out


def crossings(points, triangles, solid):
    """body mesh edges that pass through a solid triangle, and solid edges that pass through the body"""
    def hits(start, end, tris):
        count = 0
        a, e1, e2 = tris[:, 0], tris[:, 1]-tris[:, 0], tris[:, 2]-tris[:, 0]
        for i in range(0, len(start), 256):
            p, d = start[i:i+256, None], (end-start)[i:i+256, None]
            h = np.cross(d, e2)
            det = np.einsum('ijk,jk->ij', h, e1)
            ok = np.abs(det) > 1e-9
            f = np.where(ok, 1/np.where(ok, det, 1), 0)
            s = p-a
            u = f*np.einsum('ijk,ijk->ij', s, h)
            q = np.cross(s, e1)
            v = f*np.einsum('ijk,ijk->ij', d, q)
            t = f*np.einsum('jk,ijk->ij', e2, q)
            count += int((ok & (u >= 0) & (v >= 0) & (u+v <= 1) & (t > 0) & (t < 1)).sum())
        return count
    edges = np.unique(np.sort(np.concatenate([triangles[:, [0, 1]], triangles[:, [1, 2]], triangles[:, [2, 0]]]), 1), axis=0)
    body = points[triangles]
    low, high = points.min(0)-1, points.max(0)+1
    near = solid[((solid.max(1) > low) & (solid.min(1) < high)).all(1)]
    solid_edges = np.concatenate([near[:, [0, 1]], near[:, [1, 2]], near[:, [2, 0]]])
    return hits(points[edges[:, 0]], points[edges[:, 1]], near)+hits(solid_edges[:, 0], solid_edges[:, 1], body)


def spine_leans(point):
    joints = [point(f'Bip01 {n}') for n in SPINE]
    return [float(np.degrees(np.arctan2(b[0]-a[0], b[2]-a[2]))) for a, b in zip(joints, joints[1:])]


def hull_shapes(angle=0.):
    """every shape's triangles in the hull frame with BoatHelm turned by the runtime's z rotation"""
    model = load_nif(MODEL).roots[0]
    make_z_rotation(find(model, 'BoatHelm'), angle)
    frame = find(model, 'RotControl')
    shapes = {}
    for shape in model.tree():
        if isinstance(shape, N.NiGeometry) and shape.data and not any(
                k in shape.name.decode() for k in ('Cone', 'Glow', 'Dead')):
            t = np.array(shape.get_transform(frame).as_list())
            vertices = np.array([v.as_list() for v in shape.data.vertices])@t[:3, :3]+t[3, :3]
            shapes[shape.name.decode()] = vertices[np.array(list(shape.data.get_triangles()))]
    return shapes


def check_grip_model(helm, cockpit):
    """the fit's bar and lever model matches the handlebar mesh it stands for, none of it is left in the cockpit"""
    points = np.unique(helm.reshape(-1, 3), axis=0)
    grip = points[(np.abs(points[:, 1]) > 18) & (np.abs(points[:, 1]) < BAR_END-.5) & (points[:, 0] < 64.6)
                  & (np.abs(points[:, 2]-BAR[2]) < 3) & (np.abs(points[:, 0]-BAR[0]) < 3)]
    radial = np.hypot(grip[:, 0]-BAR[0], grip[:, 2]-BAR[2])
    assert len(grip) > 100 and abs(np.median(radial)-BAR_RADIUS) < .15 and radial.max() < BAR_RADIUS+.02, (
        len(grip), np.median(radial), radial.max())
    bar = points[(np.abs(points[:, 0]-BAR[0]) < 2) & (np.abs(points[:, 2]-BAR[2]) < 2)]
    assert abs(np.abs(bar[:, 1]).max()-BAR_END) < .05
    blade = lever_points(points)
    assert len(blade) == 22 and (grip_gap(blade) < 1e-6).all(), grip_gap(blade)
    rest = cockpit.reshape(-1, 3)
    assert not ((np.abs(rest[:, 0]-BAR[0]) < 3) & (np.abs(rest[:, 2]-BAR[2]) < 3) & (np.abs(rest[:, 1]) < 27)).any()


def check_helm_clearance(rest, shapes, pivot, axis):
    """above the column's foot the bar crosses nothing at rest or turned and keeps clear of the dash, console and cowl"""
    gaps = []
    for state in (rest, shapes):
        helm = state['HovercraftHelm']
        #the stem stands in its mount plate and the cables run into their grommet, both at the foot
        helm = helm[((helm.mean(1)-pivot)@axis) > 4]
        others = np.concatenate([t for n, t in state.items() if n != 'HovercraftHelm'])
        points, index = np.unique(helm.reshape(-1, 3), axis=0, return_inverse=True)
        assert crossings(points, index.reshape(-1, 3), others) == 0
        near = others[np.linalg.norm(others.mean(1)-pivot, axis=1) < 60]
        gaps.append(min(nearest(v, near) for v in points[::2]))
    assert gaps[1] > 1.5, gaps
    return float(gaps[1])


def pose_report(side, centre=None):
    output, sequence = clip_path(side)
    form, editor = POSES[side][1:]
    angle = side*np.radians(HELM_TURN)
    helm = Helm(angle)
    clip = load_nif(output).roots[0]
    assert clip.name == sequence and clip.cycle_type == N.CycleType.CYCLELOOP
    assert clip.start_time == 0 and clip.stop_time == 600
    links = {b.get_node_name(): b for b in clip.controlled_blocks}
    assert len(links) == len(clip.controlled_blocks)
    assert OWNED <= links.keys()
    digits = {name for name in links if b'Thumb' in name or b'Finger' in name}
    #every block, the root included, must outrank the standing pose
    for name, b in links.items():
        assert b.priority == 90, name
        keys = b.interpolator.data
        rotations = [k.value for k in keys.quaternion_keys] or [b.interpolator.rotation]
        values = np.array([(q.x, q.y, q.z, q.w) for q in rotations])
        assert np.isfinite(values).all()
        assert np.allclose(np.linalg.norm(values, axis=1), 1, atol=1e-6)
        matrices = Rotation.from_quat(values).as_matrix()
        assert np.allclose(matrices, matrices[0], atol=1e-6), name
        for k in keys.translations.keys:
            assert np.allclose(k.value.as_list(), b.interpolator.translation.as_list(), atol=1e-5)
    assert len(digits) == 30 and digits <= links.keys()
    pose = animation_pose(load_nif(SKELETON), clip)
    point = lambda n: hull([pose(n.encode())[1]])[0]
    shapes = hull_shapes(angle)
    solid = np.concatenate(list(shapes.values()))
    pelvis = point('Bip01 Pelvis')
    assert np.allclose(pelvis, PELVIS, atol=.001)
    cushion = frame_depths(pelvis, np.array([[0., 0., -1.]]), shapes['HovercraftCockpit'])[0]
    assert 6 < cushion < 9, cushion
    report = {'clip': output.name, 'form': f'{form & 0xFFFFFF:06X}', 'editor_id': editor,
              'helm_turn': float(np.degrees(angle)), 'pelvis': pelvis.tolist(), 'cushion_clearance': float(cushion), 'limbs': {}}
    #a slight forward lean, the back rounding a little more toward the bar at each joint, never arched or folded
    leans = spine_leans(point)
    neck = point('Bip01 Neck')-pelvis
    lean = float(np.degrees(np.arctan2(neck[0], neck[2])))
    head = np.diag((-1, -1, 1))@np.array(pose(b'Bip01 Head')[0])
    gaze = head[:, 1]
    yaw = float(np.degrees(np.arctan2(gaze[1], gaze[0])))
    pitch = float(np.degrees(np.arcsin(gaze[2])))
    if not side:
        assert 15 < lean < 28, lean
        assert all(-1 < b-a < 14 for a, b in zip(leans[1:], leans[2:])) and leans[-1]-leans[1] > 15, leans
        assert all(abs(point(f'Bip01 {n}')[1]) < .01 for n in SPINE+['Head'])
        assert gaze[0] > .99 and abs(gaze[1]) < .01 and -.1 < gaze[2] < 0, gaze
        assert head[2, 0] > .99
    else:
        #the reach lean and the turn into the corner, the hips and legs exactly the centre pose's
        assert 1 < lean-centre['lean'] < 7, (lean, centre['lean'])
        assert 8 < -side*yaw < 22 and -12 < pitch < 0, (yaw, pitch)
        for name in ['Pelvis', 'Spine']+[f'{s} {b}' for s in 'LR' for b in ('Thigh', 'Calf', 'Foot', 'Toe0')]:
            assert np.allclose(point(f'Bip01 {name}'), centre['joints'][name], atol=.002), name
    eye = point('Bip01 Head')+(14, 0, 6)
    assert frame_depths(eye, np.array([[1., 0, 0]]), solid)[0] > 100
    report.update(lean=lean, spine_leans=leans, eye=eye.tolist(), gaze_yaw=yaw, gaze_pitch=pitch,
                  joints={n: point(f'Bip01 {n}').tolist() for n in ['Pelvis', 'Spine']
                          + [f'{s} {b}' for s in 'LR' for b in ('Thigh', 'Calf', 'Foot', 'Toe0', 'Hand')]})
    for hand, sign in (('L', 1), ('R', -1)):
        p = lambda n: point(f'Bip01 {hand} {n}')
        elbow = angle_between(p('UpperArm')-p('Forearm'), p('Hand')-p('Forearm'))
        knee = angle_between(p('Thigh')-p('Calf'), p('Foot')-p('Calf'))
        wrist = angle_between(p('Hand')-p('Forearm'), np.mean([p(f'Finger{i}') for i in range(1, 5)], axis=0)-p('Hand'))
        #the arm pulling its grip back bends more than the centre pose's, the reaching arm never locks straight
        low, high = (120, 165) if not side else (100, 160)
        assert low < elbow < high and 70 < knee < 120 and wrist <= WRIST_BEND, (side, hand, elbow, knee, wrist)
        points, triangles, owner = skinned(HANDS/('lefthand.nif' if hand == 'L' else 'righthand.nif'), pose)[0]
        gap = grip_gap(points, helm)
        #closed on the turned grip, nothing of the hand inside the bar or the brake lever
        assert 0 < gap.min() < .15, (side, hand, gap.min())
        digit = lambda name: gap[owner == f'Bip01 {hand} {name}'.encode()].min()
        for finger in [f'Finger{i}2' for i in range(1, 5)]:
            assert digit(finger) < .15, (side, hand, finger)
        #round the turned grip the thumb can lie along the bar or the lever root on its middle joint or between vertices,
        #the tip barely off it
        assert digit('Thumb12') < .15 if not side else min(digit('Thumb11'), digit('Thumb12')) < .2 and digit('Thumb12') < .5, (
            side, hand, digit('Thumb11'), digit('Thumb12'))
        along = sign*helm.rest(points)[:, 1]
        assert (along < BAR_END).all() and (along > 16).all(), (side, hand, along.min(), along.max())
        assert crossings(points, triangles, solid) == 0, (side, hand, 'hand')
        assert all(nearest(v, np.concatenate([t for n, t in shapes.items() if n not in ('HovercraftCockpit', 'HovercraftHelm')])) > 3
                   for v in points[::7])
        foot, toe = p('Foot'), p('Toe0')
        floor = frame_depths(foot, np.array([[0., 0., -1.]]), solid)[0]
        assert 6.5 < floor < 8, floor
        assert abs(foot[2]-toe[2]) < .001
        splay = float(np.degrees(np.arctan2(sign*(toe-foot)[1], (toe-foot)[0])))
        assert 0 < splay < 20, splay
        #knees either side of the console, above its lid and clear of the saddle's flanks
        calf = p('Calf')
        assert sign*calf[1] > 18 and calf[2] > 130 and calf[0] < BAR[0]-10, calf
        report['limbs'][hand] = dict(elbow=elbow, knee=knee, wrist=wrist, floor=float(floor), splay=splay,
                                     grip_clearance=float(gap.min()), thumb_tip=float(digit('Thumb12')), hand=p('Hand').tolist(), knee_point=calf.tolist())
    parts = skinned(HANDS/'upperbody.nif', pose)
    offsets = np.cumsum([0]+[len(p) for p, _, _ in parts])
    points = np.concatenate([p for p, _, _ in parts])
    triangles = np.concatenate([t+o for (_, t, _), o in zip(parts, offsets)])
    owner = np.concatenate([o for _, _, o in parts])
    assert crossings(points, triangles, solid) == 0, (side, 'body passes through the hull')
    #forearms ride over the knees, never through them
    limbs = {'arm': (b'UpperArm', b'Forearm', b'ForeTwist', b'UpArmTwist'), 'leg': (b'Thigh', b'Calf')}
    kind = np.array([next((k for k, tags in limbs.items() if any(t in (o or b'') for t in tags)), '') for o in owner])
    arm, leg = (triangles[(kind[triangles] == k).all(1)] for k in limbs)
    assert len(arm) and len(leg) and crossings(points, arm, points[leg]) == 0, (side, 'arm through leg')
    knees = points[np.unique(leg)]
    report['knee_to_helm'] = float(min(nearest(v, shapes['HovercraftHelm']) for v in knees[knees[:, 2] > 125][::3]))
    assert report['knee_to_helm'] > 2, report['knee_to_helm']
    sole = points[:, 2].min()
    assert sole > 104, sole
    report['sole'] = float(sole)
    return report, shapes


def check_runtime_sign():
    """positive steer takes the right idle, BoatRuntime writes MakeZRotation(side * fHelmTurn) to BoatHelm"""
    flat = lambda path: re.sub(r'\s+', '', (ROOT/path).read_text())
    rider, boat = flat('drivables/RiderAnim.cpp'), flat('drivables/BoatRuntime.cpp')
    assert 'UInt32pose=side>0?poses.right:side<0?poses.left:poses.centre;' in rider
    assert 'elseif(steer>kEnter)side=1;' in rider
    assert 'NiFixedString::Intern("BoatHelm")' in boat
    assert 'turn*BoatRuntimeAccess::HelmSide(veh->refID)' in boat
    assert 'ThisCall(kAddr_MakeZRotation,&helmNode->m_transformLocal.rotate,state.helmAngle);' in boat


def check_records(craft):
    assert craft['bBoat'] == '1' and craft['sForm'] == 'New Vegas Drivables.esm|000E48'
    assert float(craft['fHelmTurn']) == HELM_TURN
    for key, side in (('sDriverIdleID', 0), ('sDriverIdleLeftID', -1), ('sDriverIdleRightID', 1)):
        assert craft[key] == f'{POSES[side][1] & 0xFFFFFF:06X}', key
    payload = (ROOT/'dist/New Vegas Drivables.esm').read_bytes()
    shared = subrecords(find_record(payload, b'IDLE', 0x01000B48))
    manifest = json.loads((ROOT/'tools/esp_manifest.json').read_text())
    group = next(g for g in manifest['groups'] if g.get('signature') == 'IDLE')
    for side, (_, form, editor) in POSES.items():
        idle = subrecords(find_record(payload, b'IDLE', form))
        assert dict(idle)[b'EDID'] == editor.encode()+b'\0'
        assert dict(idle)[b'MODL'] == b'Characters\\_male\\IdleAnims\\Drivables\\'+clip_path(side)[0].name.encode()+b'\0'
        assert [s for s in idle if s[0] not in (b'EDID', b'MODL')] == [s for s in shared if s[0] not in (b'EDID', b'MODL')]
        assert any(r['form_id'] == f'{form:08X}' and r['editor_id'] == editor for r in group['records'])


def main():
    built = json.loads((ROOT/'mod/meshes/drivables/hovercraft/build_report.json').read_text())['helm']
    pivot, axis = np.array(built['pivot']), np.array(built['axis'])
    rest = hull_shapes()
    check_grip_model(rest['HovercraftHelm'], rest['HovercraftCockpit'])
    centre, _ = pose_report(0)
    report = {'centre': centre}
    for side, name in ((-1, 'left'), (1, 'right')):
        report[name], shapes = pose_report(side, centre)
        report[name]['helm_clearance'] = check_helm_clearance(rest, shapes, pivot, axis)
    #the right pose turns the bar clockwise from above, its right grip comes back toward the rider and the left goes out
    hand = lambda pose, side: np.array(report[pose]['limbs'][side]['hand'])
    assert hand('right', 'R')[0] < hand('centre', 'R')[0]-5 and hand('right', 'L')[0] > hand('centre', 'L')[0]+5
    assert hand('left', 'L')[0] < hand('centre', 'L')[0]-5 and hand('left', 'R')[0] > hand('centre', 'R')[0]+5
    check_runtime_sign()
    ini = configparser.ConfigParser(interpolation=None)
    ini.optionxform = str
    ini.read(ROOT/'config/NewVegasDrivables.ini')
    craft = ini['Vehicle62']
    check_records(craft)
    assert [float(craft[k]) for k in ('fDriverSeatFwd', 'fDriverSeatSide', 'fDriverSeatZ')] == SEAT.tolist()
    assert np.allclose([float(craft['fSeat1stFwd']), float(craft['fSeat1stZ'])], np.array(centre['eye'])[[0, 2]], atol=.01)
    boat_driver.FORM_ID = FORM_ID
    boat_driver.runtime_axis()
    for pose in report.values():
        pose.pop('joints')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
