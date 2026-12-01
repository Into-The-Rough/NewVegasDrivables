"""Fit the hovercraft driver astride the saddle, knees round the console and hands closed on the handlebar grips,
with the bar centred and turned left and right for the steer poses.

usage: python3 tools/fit_hovercraft_driver.py [--side centre left right] [--install-idle]
"""
import argparse
from functools import lru_cache
from pathlib import Path
import numpy as np
from scipy.spatial.transform import Rotation
from build_small_plane_driver_kf import build, install_idle, DONOR as PILOT, OUTPUT as PLANE_CLIP
from validate_motorcycle_rider_kf import load_nif, animation_pose, NifFormat as N
from build_hoverbike_rider_kf import SKELETON, set_rotation, fit_limb
from fit_boat_driver import bones, quaternion
from build_vertibird_onebody import find
from build_alien_craft import set_rows
from scipy.spatial import ConvexHull

ROOT = Path(__file__).resolve().parents[1]
DONOR = PLANE_CLIP.with_name('SpecialIdle_DrvHoverBikeRider.kf')
OUTPUT = PLANE_CLIP.with_name('SpecialIdle_DrvHovercraftDriverFitted.kf')
SEQUENCE = b'SpecialIdle_DrvHovercraftDriverFitted'
FORM_ID = 0x0147B49F
EDITOR_ID = 'DrvHovercraftDriverFittedIdle'
#steer side as BoatRuntime reads it, positive turns right: clip stem, IDLE form and editor id
POSES = {0: ('Fitted', FORM_ID, EDITOR_ID), -1: ('Left', 0x0147B4A0, 'DrvHovercraftDriverLeftIdle'),
         1: ('Right', 0x0147B4A1, 'DrvHovercraftDriverRightIdle')}
MODEL = ROOT/'mod/meshes/drivables/hovercraft/hovercraft_onebody.nif'
#[Vehicle62] fHelmTurn, degrees BoatHelm turns for a side pose
HELM_TURN = 20.
#turn into the corner, degrees: the chest twists about its spine, both clavicles about the upper back on top of it so
#the far shoulder reaches for the grip that swings ahead, the head yaws about the vertical on top of the chest
SHOULDER_TURN = 8.
CLAVICLE_TURN = 10.
HEAD_TURN = 8.
#the lower back bends forward this much more to reach the grip that swings ahead, degrees
REACH_LEAN = 4.
#vanilla hand meshes, local and untracked
HANDS = ROOT/'assets/source/horse-affinity/samples/meshes/characters/_male'
#[Vehicle62] fDriverSeatFwd/Side/Z, hull units with the bow on +x
SEAT = np.array((20., 0., 57.8))
PELVIS = np.array((15., 0., 135.))
#handlebar centreline along y, rubber grips from 17 out to the bar ends
BAR = np.array((62.7, 0., 143.3))
BAR_RADIUS = 1.2
BAR_END = 25.84
GRIP_SPAN = 22.5
#the hand slides inboard until its outer edge stays this far inside the bar end
END_MARGIN = .3
#roll of the hand about the bar, degrees of its finger line below the bow direction
GRIP_ROLL = np.arange(0., 70., 2.5)
#the bar may lie diagonally across the palm, turned about the palm's normal, only as far as keeps the wrist under WRIST_BEND
GRIP_SKEW = (0., 3., -3., 6., -6., 9., -9., 12., -12.)
WRIST_BEND = 15.
ELBOW_POLE = (-10., 30., -25.)
ANKLE = np.array((45., 26., 112.))
KNEE_POLE = (30., 12., 30.)
TOE_SPLAY = np.radians(12.)
#segment leans from vertical in the donor frame, lumbar, mid and upper back rounding toward the bar, then the neck
LEAN = np.radians((8., 20., 32., 24.))
CLEARANCE = .06


def relax(sequence, skeleton):
    #the donor hoverbike rider hunches 35 degrees over wide bars, the hovercraft bars sit close and low
    links = {b.get_node_name(): b for b in sequence.controlled_blocks}
    gaze = np.array(animation_pose(skeleton, sequence)(b'Bip01 Head')[0])
    chain = [b'Bip01 Spine', b'Bip01 Spine1', b'Bip01 Spine2', b'Bip01 Neck', b'Bip01 Head']
    parents = [b'Bip01 NonAccum'] + chain[:3]
    for joint, child, parent, lean in zip(chain, chain[1:], parents, LEAN):
        pose = animation_pose(skeleton, sequence)
        rotation, origin = pose(joint)
        segment = np.array(pose(child)[1])-origin
        delta = np.arctan2(segment[1], segment[2])-lean
        set_rotation(links[joint], np.array(pose(parent)[0]).T@Rotation.from_euler('x', delta).as_matrix()@rotation)
    pose = animation_pose(skeleton, sequence)
    set_rotation(links[b'Bip01 Head'], np.array(pose(b'Bip01 Neck1')[0]).T@gaze)


def hand_mesh(side):
    data = load_nif(HANDS/('lefthand.nif' if side == 'L' else 'righthand.nif'))
    shape = next(s for s in data.roots[0].tree() if isinstance(s, N.NiTriBasedGeom) and s.skin_instance)
    vertices = np.c_[np.array([v.as_list() for v in shape.data.vertices]), np.ones(shape.data.num_vertices)]
    weights = np.zeros((len(vertices), shape.skin_instance.num_bones))
    for i, bind in enumerate(shape.skin_instance.data.bone_list):
        for w in bind.vertex_weights:
            weights[w.index, i] = w.weight
    weights /= weights.sum(1)[:, None]
    binds = np.array([(vertices@np.array(b.get_transform().as_list()))[:, :3] for b in shape.skin_instance.data.bone_list])
    names = [b.name for b in shape.skin_instance.bones]
    owner = np.array(names)[weights.argmax(1)]
    triangles = np.array(list(shape.data.get_triangles()))
    edges = np.unique(np.sort(np.concatenate([triangles[:, [0, 1]], triangles[:, [1, 2]], triangles[:, [2, 0]]]), 1), axis=0)
    #points along every edge, so a thin blade cannot slip between two clear vertices
    a, b = edges[:, 0], edges[:, 1]
    for t in np.arange(1, 6)/6:
        w = (1-t)*weights[a]+t*weights[b]
        bound = ((1-t)*weights[a].T[:, :, None]*binds[:, a]+t*weights[b].T[:, :, None]*binds[:, b])/np.maximum(w.T, 1e-12)[:, :, None]
        weights, binds = np.concatenate([weights, w]), np.concatenate([binds, bound], 1)
    first = np.concatenate([owner]+[owner[a]]*5)
    second = np.concatenate([owner]+[owner[b]]*5)
    return names, binds, weights, (first, second)


def owned(mesh, names):
    return np.isin(mesh[3][0], names) | np.isin(mesh[3][1], names)


def skin(mesh, pose):
    """skinned hand vertices in the hull frame"""
    names, binds, weights, _ = mesh
    total = 0
    for i, (name, bound) in enumerate(zip(names, binds)):
        rotation, origin = pose(name)
        total = total+weights[:, i, None]*(bound@np.array(rotation).T+origin)
    return hull(total)


def hull(points):
    return np.asarray(points)*(-1, -1, 1)+SEAT


def clip_path(side):
    name = 'SpecialIdle_DrvHovercraftDriver'+POSES[side][0]
    return PLANE_CLIP.with_name(name+'.kf'), name.encode()


@lru_cache
def model():
    return load_nif(MODEL).roots[0]


def make_z_rotation(node, angle):
    #NiMatrix3::MakeZRotation 0x4A0C90 stores cos, sin, 0 / -sin, cos, 0 / 0, 0, 1, pyffi rows are its transpose
    c, s = np.cos(angle), np.sin(angle)
    set_rows(node, ((c, -s, 0), (s, c, 0), (0, 0, 1)))


def helm_frame(angle):
    """BoatHelm's row-vector transform in the hull frame with BoatRuntime's turn written to it"""
    root = model()
    node = find(root, 'BoatHelm')
    make_z_rotation(node, angle)
    try:
        return np.array(node.get_transform(find(root, 'RotControl')).as_list())
    finally:
        set_rows(node, np.eye(3))


class Helm:
    """hull points and directions to and from the bar's rest frame at a helm turn"""

    def __init__(self, angle=0.):
        rest, turned = helm_frame(0.), helm_frame(angle)
        self.back = np.linalg.inv(turned)@rest
        self.ahead = np.linalg.inv(rest)@turned

    def rest(self, points):
        points = np.asarray(points, float)
        return (np.c_[points, np.ones(len(points))]@self.back)[:, :3]

    def turned(self, points):
        points = np.asarray(points, float)
        return (np.c_[points, np.ones(len(points))]@self.ahead)[:, :3]

    def direction(self, vector):
        return np.asarray(vector, float)@self.ahead[:3, :3]


def helm_points():
    """the handlebar assembly at rest in the hull frame"""
    shape = find(model(), 'HovercraftHelm')
    t = np.array(shape.get_transform(find(model(), 'RotControl')).as_list())
    return np.array([v.as_list() for v in shape.data.vertices])@t[:3, :3]+t[3, :3]


def lever_points(points):
    """the brake lever blades ahead of the grips"""
    return points[(points[:, 0] > 64.6) & (points[:, 0] < 70) & (np.abs(points[:, 1]) > 16)
                  & (np.abs(points[:, 1]) < 26) & (np.abs(points[:, 2]-BAR[2]) < 3)]


LEVERS = {sign: ConvexHull(p[sign*p[:, 1] > 0]).equations for p in [lever_points(helm_points())] for sign in (1, -1)}


def grip_gap(points, helm=None):
    """surface distance from the bar with its end caps and from the brake levers, negative inside"""
    if helm:
        points = helm.rest(points)
    radial = np.hypot(points[:, 0]-BAR[0], points[:, 2]-BAR[2])-BAR_RADIUS
    beyond = np.abs(points[:, 1])-BAR_END
    bar = np.where(beyond > 0, np.hypot(np.maximum(radial, 0), beyond), radial)
    #the furthest face plane, exact inside the blade and never more than the true distance outside it
    lever = np.where(points[:, 1] > 0, *((points@LEVERS[s][:, :3].T+LEVERS[s][:, 3]).max(1) for s in (1, -1)))
    return np.minimum(bar, lever)


def grip_point(clip, skeleton, mesh, side):
    """the point of the open hand the bar centreline passes through, under the finger roots and clear of the palm"""
    pose = animation_pose(skeleton, clip)
    rotation, origin = (np.array(v) for v in pose(f'Bip01 {side} Hand'.encode()))
    local = lambda n: rotation.T@(np.array(pose(f'Bip01 {side} {n}'.encode())[1])-origin)
    palm = owned(mesh, [f'Bip01 {side} Hand'.encode()])
    palm_local = ((skin(mesh, pose)[palm]-SEAT)*(-1, -1, 1)-origin)@rotation
    roots = np.array([local(f'Finger{i}') for i in range(1, 5)])
    x = roots[:, 0].mean()-.3
    near = palm_local[np.abs(palm_local[:, 0]-x) < 1.]
    return np.array((x, near[:, 1].max()+BAR_RADIUS+CLEARANCE, roots[:, 2].mean())), local('Finger4')-local('Finger1')


def place_hand(clip, skeleton, side, sign, centre, knuckles, grasp, helm, span=GRIP_SPAN):
    links = {b.get_node_name(): b for b in clip.controlled_blocks}
    flip = np.diag((-1., -1., 1.))
    roll, skew = grasp
    outward = helm.direction((0., sign, 0.))
    ahead = helm.direction((np.cos(np.radians(roll)), 0., -np.sin(np.radians(roll))))
    palm = Rotation.from_rotvec(np.cross(outward, ahead)*np.radians(skew))
    outward, ahead = palm.apply(outward), palm.apply(ahead)
    turn = Rotation.align_vectors([outward, ahead], [knuckles/np.linalg.norm(knuckles), (1., 0., 0.)], weights=[100, 1])[0]
    point = helm.turned([(BAR[0], sign*span, BAR[2])])[0]
    wrist = point-turn.apply(centre)
    names = [f'Bip01 {side} {b}'.encode() for b in ('UpperArm', 'Forearm', 'Hand')]
    pose = animation_pose(skeleton, clip)
    shoulder = hull([pose(names[0])[1]])[0]
    upper, lower = (np.linalg.norm(np.subtract(pose(a)[1], pose(b)[1])) for a, b in zip(names, names[1:]))
    if np.linalg.norm(wrist-shoulder) >= upper+lower-.01:
        return np.inf
    fit_limb(clip, skeleton, names, f'Bip01 {side} Clavicle'.encode(), flip@(wrist-SEAT),
             flip@(shoulder+helm.direction(np.array(ELBOW_POLE)*(1, sign, 1))-SEAT))
    pose = animation_pose(skeleton, clip)
    set_rotation(links[names[2]], np.array(pose(names[1])[0]).T@flip@turn.as_matrix())
    pose = animation_pose(skeleton, clip)
    p = lambda n: hull([pose(f'Bip01 {side} {n}'.encode())[1]])[0]
    fingers = np.mean([p(f'Finger{i}') for i in range(1, 5)], axis=0)
    a, b = p('Hand')-p('Forearm'), fingers-p('Hand')
    return np.degrees(np.arccos(np.clip(a@b/np.linalg.norm(a)/np.linalg.norm(b), -1, 1)))


def close_fingers(clip, skeleton, mesh, side, sign, helm):
    """curl each finger, then the thumb, until it closes on the grip without entering it"""
    links = {b.get_node_name(): b for b in clip.controlled_blocks}
    nodes = bones(skeleton)
    for finger in '1234':
        names = [f'Bip01 {side} Finger{finger}{j}'.encode() for j in ('', '1', '2')]
        rests = [np.array(nodes[n].rotation.as_list()).T for n in names]
        for name, rest in zip(names, rests):
            set_rotation(links[name], rest)
        #each phalanx in turn wraps until it meets the grip, root first, every donor finger joint curls about its own z
        for j, (name, rest) in enumerate(zip(names, rests)):
            def curl(delta, name=name, rest=rest):
                set_rotation(links[name], rest@Rotation.from_euler('z', delta).as_matrix())

            def distal(pose, points, name=name, names=names[j:]):
                rotation, origin = pose(name)
                along = (points-hull([origin])[0])@(np.diag((-1., -1., 1.))@np.array(rotation)[:, 0])
                return owned(mesh, names) & (along > .5)
            close(clip, skeleton, mesh, helm, distal, curl, 1., (np.radians(-30.), np.radians(110.)))
    names = [f'Bip01 {side} Thumb{j}'.encode() for j in ('1', '11', '12')]
    pose = animation_pose(skeleton, clip)
    parent = np.array(pose(b'Bip01 %s Hand' % side.encode())[0])
    rest = quaternion(links[names[0]])
    #the thumb root swings round the bar's axis, in the hand's own frame
    axis = parent.T@np.diag((-1., -1., 1.))@helm.direction((0., sign, 0.))
    close(clip, skeleton, mesh, helm, lambda pose, points: owned(mesh, names), lambda delta: set_rotation(
        links[names[0]], Rotation.from_rotvec(axis*delta).as_matrix()@rest), span=(np.radians(-60.), np.radians(45.)))
    #then the middle joint and the tip joint turn their segment straight at the nearest point of the bar, stopping
    #on the skin past the joint as the fingers do
    for j, name in ((1, names[1]), (2, names[2])):
        pose = animation_pose(skeleton, clip)
        points = skin(mesh, pose)[owned(mesh, names[j:])]
        joint, tip = hull([pose(name)[1]])[0], points.mean(0)
        along = helm.rest([tip])[0][1]
        bar = helm.turned([(BAR[0], np.clip(along, -BAR_END, BAR_END), BAR[2])])[0]
        aim = np.cross(tip-joint, bar-joint)
        axis = np.array(pose(names[j-1])[0]).T@np.diag((-1., -1., 1.))@(aim/np.linalg.norm(aim))
        rest = quaternion(links[name])
        def distal(pose, points, name=name, tip=names[j:]):
            rotation, origin = pose(name)
            along = (points-hull([origin])[0])@(np.diag((-1., -1., 1.))@np.array(rotation)[:, 0])
            return owned(mesh, tip) & (along > .5)
        close(clip, skeleton, mesh, helm, distal,
              lambda delta, name=name, rest=rest, axis=axis: set_rotation(links[name], Rotation.from_rotvec(axis*delta).as_matrix()@rest),
              1., (0., np.radians(60.)))


def close(clip, skeleton, mesh, helm, select, curl, toward=None, span=(np.radians(-60.), np.radians(80.))):
    """the largest turn toward the grip that keeps the selected skin clear of it"""

    def gap(delta):
        curl(delta)
        pose = animation_pose(skeleton, clip)
        points = skin(mesh, pose)
        return grip_gap(points[select(pose, points)], helm).min()-CLEARANCE
    if toward is None:
        toward = 1. if gap(np.radians(25.)) < gap(np.radians(-25.)) else -1.
    low, high = span
    if gap(low*toward) < 0:
        raise RuntimeError('cannot open off the bar')
    if gap(high*toward) > 0:
        return
    for _ in range(20):
        middle = (low+high)/2
        if gap(middle*toward) > 0:
            low = middle
        else:
            high = middle
    gap(low*toward)


def hold_bar(clip, skeleton, helm):
    links = {b.get_node_name(): b for b in clip.controlled_blocks}
    nodes = bones(skeleton)
    for side, sign in (('L', 1), ('R', -1)):
        mesh = hand_mesh(side)
        centre, knuckles = grip_point(clip, skeleton, mesh, side)
        palm = owned(mesh, [f'Bip01 {side} Hand'.encode()])
        for name in (f'Bip01 {side} Finger{f}{j}'.encode() for f in '1234' for j in ('', '1', '2')):
            set_rotation(links[name], np.array(nodes[name].rotation.as_list()).T)
        span = GRIP_SPAN
        for _ in range(3):
            fits = []
            for skew in GRIP_SKEW:
                fits.append(min((place_hand(clip, skeleton, side, sign, centre, knuckles, (roll, skew), helm, span), (roll, skew))
                                for roll in GRIP_ROLL))
                if fits[-1][0] <= WRIST_BEND:
                    break
            bend, grasp = fits[-1] if fits[-1][0] <= WRIST_BEND else min(fits)
            for _ in range(3):
                place_hand(clip, skeleton, side, sign, centre, knuckles, grasp, helm, span)
                #seat the palm on the grip and keep the hand's edge off the bar end
                points = skin(mesh, animation_pose(skeleton, clip))
                centre[1] -= grip_gap(points[palm], helm).min()-CLEARANCE
                span = min(GRIP_SPAN, span-(sign*helm.rest(points)[:, 1]).max()+BAR_END-END_MARGIN)
            place_hand(clip, skeleton, side, sign, centre, knuckles, grasp, helm, span)
            close_fingers(clip, skeleton, mesh, side, sign, helm)
        print(side, 'roll', grasp[0], 'skew', grasp[1], 'span %.2f' % span, 'wrist bend %.1f' % bend, 'grip centre', centre.round(2))


def plant_feet(clip, skeleton):
    links = {b.get_node_name(): b for b in clip.controlled_blocks}
    flip = np.diag((-1., -1., 1.))
    pilot = animation_pose(skeleton, load_nif(PILOT).roots[0])
    for side, sign in (('L', 1), ('R', -1)):
        names = [f'Bip01 {side} {b}'.encode() for b in ('Thigh', 'Calf', 'Foot')]
        pose = animation_pose(skeleton, clip)
        hip = hull([pose(names[0])[1]])[0]
        fit_limb(clip, skeleton, names, b'Bip01 Pelvis', flip@(ANKLE*(1, sign, 1)-SEAT),
                 flip@(hip+np.array(KNEE_POLE)*(1, sign, 1)-SEAT))
        #the seated pilot's flat foot, carried into the boat frame and turned to splay its toes out
        flat = Rotation.from_euler('z', 90, degrees=True).as_matrix()@np.array(pilot(names[2])[0])
        toe = flat@np.array(bones(skeleton)[f'Bip01 {side} Toe0'.encode()].translation.as_list())*(-1, -1, 1)
        flat = Rotation.from_euler('z', sign*TOE_SPLAY-np.arctan2(toe[1], toe[0])).as_matrix()@flat
        pose = animation_pose(skeleton, clip)
        set_rotation(links[names[2]], np.array(pose(names[1])[0]).T@flat)


def turn_body(clip, skeleton, side):
    """the chest, the shoulders and then the head turn into the corner, the pelvis and legs stay"""
    links = {b.get_node_name(): b for b in clip.controlled_blocks}
    pose = animation_pose(skeleton, clip)
    #about the hull's +y the top of the back goes toward the bow, the clip faces the other way
    lean = Rotation.from_rotvec(np.array((0., -1., 0.))*np.radians(abs(side)*REACH_LEAN)).as_matrix()
    set_rotation(links[b'Bip01 Spine'], np.array(pose(b'Bip01 NonAccum')[0]).T@lean@np.array(pose(b'Bip01 Spine')[0]))
    for joint, parent, axis, turn in ((b'Bip01 Spine1', b'Bip01 Spine', b'Bip01 Spine2', SHOULDER_TURN/2),
                                      (b'Bip01 Spine2', b'Bip01 Spine1', b'Bip01 Neck', SHOULDER_TURN/2),
                                      (b'Bip01 L Clavicle', b'Bip01 Neck', b'Bip01 Neck1', CLAVICLE_TURN),
                                      (b'Bip01 R Clavicle', b'Bip01 Neck', b'Bip01 Neck1', CLAVICLE_TURN),
                                      (b'Bip01 Head', b'Bip01 Neck1', None, HEAD_TURN)):
        pose = animation_pose(skeleton, clip)
        up = np.subtract(pose(axis)[1], pose(parent if b'Clavicle' in joint else joint)[1]) if axis else np.array((0., 0., 1.))
        twist = Rotation.from_rotvec(up/np.linalg.norm(up)*np.radians(-side*turn)).as_matrix()
        set_rotation(links[joint], np.array(pose(parent)[0]).T@twist@np.array(pose(joint)[0]))


def fit(side=0):
    output, sequence = clip_path(side)
    build(output, sequence, grip=(42., 24., 10.), foot=(27., 28., -21.), prepare=relax, donor=DONOR)
    data, skeleton = load_nif(output), load_nif(SKELETON)
    clip = data.roots[0]
    for block in clip.controlled_blocks:
        block.priority = 90
    pose = animation_pose(skeleton, clip)
    shift = (PELVIS-SEAT)*(-1, -1, 1)-np.array(pose(b'Bip01 Pelvis')[1])
    root = next(b.interpolator for b in clip.controlled_blocks if b.get_node_name() == b'Bip01 NonAccum')
    for point in [root.translation]+[k.value for k in root.data.translations.keys]:
        point.x += shift[0]
        point.y += shift[1]
        point.z += shift[2]
    plant_feet(clip, skeleton)
    turn_body(clip, skeleton, side)
    hold_bar(clip, skeleton, Helm(side*np.radians(HELM_TURN)))
    with output.open('wb') as stream:
        data.write(stream)


if __name__ == '__main__':
    sides = {'centre': 0, 'left': -1, 'right': 1}
    parser = argparse.ArgumentParser()
    parser.add_argument('--side', nargs='+', choices=sides, default=list(sides))
    parser.add_argument('--install-idle', action='store_true')
    args = parser.parse_args()
    for name in args.side:
        side = sides[name]
        fit(side)
        if args.install_idle:
            install_idle(POSES[side][1], POSES[side][2], clip_path(side)[0].name)
