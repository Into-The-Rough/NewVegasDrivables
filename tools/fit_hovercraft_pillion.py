"""Fit the hovercraft pillion astride the rear saddle behind the driver, back against the backrest, feet on the floor
either side and hands closed on the backrest frame's uprights.

usage: python3 tools/fit_hovercraft_pillion.py [--install-idle]
"""
import argparse
from functools import lru_cache
from pathlib import Path
import numpy as np
from scipy.spatial import ConvexHull
from scipy.spatial.transform import Rotation
from build_small_plane_driver_kf import install_idle, DONOR as PILOT
from validate_motorcycle_rider_kf import load_nif, animation_pose, NifFormat as N
from build_hoverbike_rider_kf import SKELETON, set_rotation, fit_limb
from fit_boat_driver import bones, quaternion
from fit_hovercraft_driver import SEAT, MODEL, HANDS, hand_mesh, owned
from build_vertibird_onebody import find

ROOT = Path(__file__).resolve().parents[1]
ANIMS = ROOT/'mod/meshes/characters/_male/idleanims/drivables'
DONOR = ANIMS/'SpecialIdle_DrvHoverBikePillion.kf'
OUTPUT = ANIMS/'SpecialIdle_DrvHovercraftPillion.kf'
SEQUENCE = b'SpecialIdle_DrvHovercraftPillion'
FORM_ID = 0x0147B4A2
EDITOR_ID = 'DrvHovercraftPillionIdle'
#a passenger seat turns MakeZRotation(pi/2 + fPassengerYawOffset), clip +y to the bow, as the hoverbike pillion rides
TURN = np.array(((0., 1., 0.), (-1., 0., 0.), (0., 0., 1.)))
#[Vehicle62] fPassengerFwdOffset/SideOffset/ZOffset over the driver seat, the seat point on the floor under the pelvis and the
#clip root over it as vanilla ChairDynamicIdle's, so seat fire's occupant and shoulder stand on the floor
OFFSET = np.array((-41., 0., 46.85))
ROOT_HEIGHT = 36.85
PIVOT = SEAT+OFFSET
PELVIS = PIVOT+(0., 0., ROOT_HEIGHT)
TUBE_RADIUS = 1.25
#the hand closes this far along the upright from its lower bend
GRIP_AT = .65
#segment leans from vertical, forward positive: lumbar, mid and upper back, then the neck. the back reclines from
#here as one until it rests this far off the backrest cushion
LEAN = np.radians((0., -2., -2., 8.))
BACK_GAP = .5
#gaze pitch below level, degrees
GAZE = 4.
ANKLE = np.array((-4., 30., 112.4))
KNEE_POLE = (40., 14., 40.)
TOE_SPLAY = np.radians(10.)
ELBOW_POLE = (20., 10., 0.)
ROLL = np.arange(0., 360., 7.5)
WRIST_BEND = 25.
CLEARANCE = .06
#a fingertip stopped by the backrest cushion still holds while it lies in the slot this wide beside the tube
SLOT = 3.


def hull(points):
    return np.asarray(points)@TURN.T+PIVOT


def local(points):
    return (np.asarray(points)-PIVOT)@TURN


def turned(rotation):
    """a hull-frame rotation carried into the clip's frame"""
    return TURN.T@rotation


@lru_cache
def model():
    return load_nif(MODEL).roots[0]


@lru_cache
def cockpit():
    shape = find(model(), 'HovercraftCockpit')
    t = np.array(shape.get_transform(find(model(), 'RotControl')).as_list())
    return np.array([v.as_list() for v in shape.data.vertices])@t[:3, :3]+t[3, :3], np.array(list(shape.data.get_triangles()))


@lru_cache
def pad():
    """the backrest cushion's face planes, the cockpit part between the uprights above the saddle"""
    points, triangles = cockpit()
    inside = (points[:, 0] < -29) & (points[:, 0] > -44) & (np.abs(points[:, 1]) < 13.5) & (points[:, 2] > 133) & (points[:, 2] < 166)
    return ConvexHull(points[inside]).equations


def pad_gap(points):
    return (np.asarray(points)@pad()[:, :3].T+pad()[:, 3]).max(1)


class Tube:
    """one upright of the backrest frame, sign 1 on the rider's left, the straight run between its two bends"""

    def __init__(self, sign):
        points, triangles = cockpit()
        tris = points[triangles]
        #the run's long faces, beside the backrest and climbing from the saddle to the top rail
        long = np.linalg.norm(tris-np.roll(tris, 1, 1), axis=2).max(1) > 20
        mask = long & (sign*tris[:, :, 1].mean(1) > 8) & (tris[:, :, 0].mean(1) < -28) & (tris[:, :, 2].min(1) < 135) & (
            tris[:, :, 2].max(1) > 160)
        ring = np.unique(tris[mask].reshape(-1, 3), axis=0)
        top = ring[:, 2] > ring[:, 2].mean()
        self.low, self.high = ring[~top].mean(0), ring[top].mean(0)
        self.length = np.linalg.norm(self.high-self.low)
        self.axis = (self.high-self.low)/self.length
        self.faces = ConvexHull(ring).equations

    def at(self, along):
        return self.low+self.axis*along*self.length

    def surface(self, points):
        """surface distance from the tube, negative inside"""
        offset = np.asarray(points)-self.low
        along = offset@self.axis
        radial = np.linalg.norm(offset-along[:, None]*self.axis, axis=1)-TUBE_RADIUS
        beyond = np.maximum(-along, along-self.length)
        tube = np.where(beyond > 0, np.hypot(np.maximum(radial, 0), beyond), radial)
        #the hexagonal run itself where it stands proud of the round model
        return np.minimum(tube, (np.asarray(points)@self.faces[:, :3].T+self.faces[:, 3]).max(1))

    def gap(self, points):
        """surface distance from the tube and the backrest cushion beside it, negative inside"""
        return np.minimum(self.surface(points), pad_gap(points))


def skin(mesh, pose):
    names, binds, weights, _ = mesh
    total = 0
    for i, (name, bound) in enumerate(zip(names, binds)):
        rotation, origin = pose(name)
        total = total+weights[:, i, None]*(bound@np.array(rotation).T+origin)
    return hull(total)


@lru_cache
def body_mesh():
    data = load_nif(HANDS/'upperbody.nif')
    shape = next(s for s in data.roots[0].tree() if isinstance(s, N.NiTriBasedGeom) and s.skin_instance)
    vertices = np.c_[np.array([v.as_list() for v in shape.data.vertices]), np.ones(shape.data.num_vertices)]
    weights = np.zeros((len(vertices), shape.skin_instance.num_bones))
    for i, bind in enumerate(shape.skin_instance.data.bone_list):
        for w in bind.vertex_weights:
            weights[w.index, i] = w.weight
    weights /= weights.sum(1)[:, None]
    binds = np.array([(vertices@np.array(b.get_transform().as_list()))[:, :3] for b in shape.skin_instance.data.bone_list])
    return [b.name for b in shape.skin_instance.bones], binds, weights, None


def settle(clip, skeleton):
    """the back reclines onto the backrest cushion, the head comes up level with the bow"""

    def gap(recline):
        lean(clip, skeleton, LEAN-recline*np.array((1., 1., 1., 0.)))
        return pad_gap(skin(body_mesh(), animation_pose(skeleton, clip))).min()-BACK_GAP
    low, high = 0., np.radians(30.)
    assert gap(low) > 0 > gap(high)
    for _ in range(24):
        middle = (low+high)/2
        low, high = (middle, high) if gap(middle) > 0 else (low, middle)
    gap(low)
    return float(np.degrees(low))


def lean(clip, skeleton, leans):
    links = {b.get_node_name(): b for b in clip.controlled_blocks}
    chain = [b'Bip01 Spine', b'Bip01 Spine1', b'Bip01 Spine2', b'Bip01 Neck', b'Bip01 Head']
    parents = [b'Bip01 NonAccum']+chain[:3]
    for joint, child, parent, angle in zip(chain, chain[1:], parents, leans):
        pose = animation_pose(skeleton, clip)
        rotation, origin = pose(joint)
        segment = np.array(pose(child)[1])-origin
        #clip +y is the bow, the segment stands upright in the plane of the clip's y and z
        straight = Rotation.align_vectors([(0., np.sin(angle), np.cos(angle))], [segment/np.linalg.norm(segment)])[0]
        set_rotation(links[joint], np.array(pose(parent)[0]).T@straight.as_matrix()@rotation)
    pitch = np.radians(GAZE)
    gaze = np.array((np.cos(pitch), 0., -np.sin(pitch)))
    up = np.array((np.sin(pitch), 0., np.cos(pitch)))
    head = np.column_stack((up, gaze, np.cross(up, gaze)))
    pose = animation_pose(skeleton, clip)
    set_rotation(links[b'Bip01 Head'], np.array(pose(b'Bip01 Neck1')[0]).T@turned(head))


def plant_feet(clip, skeleton):
    links = {b.get_node_name(): b for b in clip.controlled_blocks}
    pilot = animation_pose(skeleton, load_nif(PILOT).roots[0])
    for side, sign in (('L', 1), ('R', -1)):
        names = [f'Bip01 {side} {b}'.encode() for b in ('Thigh', 'Calf', 'Foot')]
        pose = animation_pose(skeleton, clip)
        hip = hull([pose(names[0])[1]])[0]
        fit_limb(clip, skeleton, names, b'Bip01 Pelvis', local([ANKLE*(1, sign, 1)])[0],
                 local([hip+np.array(KNEE_POLE)*(1, sign, 1)])[0])
        #the seated pilot's flat foot, in the same clip frame, turned to splay its toes out
        flat = np.array(pilot(names[2])[0])
        toe = TURN@flat@np.array(bones(skeleton)[f'Bip01 {side} Toe0'.encode()].translation.as_list())
        flat = Rotation.from_euler('z', sign*TOE_SPLAY-np.arctan2(toe[1], toe[0])).as_matrix()@flat
        pose = animation_pose(skeleton, clip)
        set_rotation(links[names[2]], np.array(pose(names[1])[0]).T@flat)


def grip_point(clip, skeleton, mesh, side):
    """the point of the open hand the tube's axis passes through, under the finger roots and clear of the palm"""
    pose = animation_pose(skeleton, clip)
    rotation, origin = (np.array(v) for v in pose(f'Bip01 {side} Hand'.encode()))
    at = lambda n: rotation.T@(np.array(pose(f'Bip01 {side} {n}'.encode())[1])-origin)
    palm = owned(mesh, [f'Bip01 {side} Hand'.encode()])
    palm_local = (local(skin(mesh, pose)[palm])-origin)@rotation
    roots = np.array([at(f'Finger{i}') for i in range(1, 5)])
    x = roots[:, 0].mean()-.3
    near = palm_local[np.abs(palm_local[:, 0]-x) < 1.]
    return np.array((x, near[:, 1].max()+TUBE_RADIUS+CLEARANCE, roots[:, 2].mean())), at('Finger4')-at('Finger1')


def place_hand(clip, skeleton, side, sign, centre, knuckles, grasp, tube, along=GRIP_AT):
    """close the hand round the tube, index to pinky along it by grasp's sign and the fingers pointing grasp's roll
    degrees round it from inboard, return the wrist bend"""
    links = {b.get_node_name(): b for b in clip.controlled_blocks}
    roll, down = grasp
    inboard = np.cross((0., 0., 1.), tube.axis)*sign
    inboard /= np.linalg.norm(inboard)
    ahead = Rotation.from_rotvec(tube.axis*np.radians(roll)).apply(inboard)
    turn = Rotation.align_vectors([tube.axis*down, ahead], [knuckles/np.linalg.norm(knuckles), (1., 0., 0.)], weights=[100, 1])[0]
    wrist = tube.at(along)-turn.apply(centre)
    names = [f'Bip01 {side} {b}'.encode() for b in ('UpperArm', 'Forearm', 'Hand')]
    pose = animation_pose(skeleton, clip)
    shoulder = hull([pose(names[0])[1]])[0]
    upper, lower = (np.linalg.norm(np.subtract(pose(a)[1], pose(b)[1])) for a, b in zip(names, names[1:]))
    if not abs(upper-lower)+.01 < np.linalg.norm(wrist-shoulder) < upper+lower-.01:
        return np.inf
    fit_limb(clip, skeleton, names, f'Bip01 {side} Clavicle'.encode(), local([wrist])[0],
             local([shoulder+np.array(ELBOW_POLE)*(1, sign, 1)])[0])
    pose = animation_pose(skeleton, clip)
    set_rotation(links[names[2]], np.array(pose(names[1])[0]).T@turned(turn.as_matrix()))
    pose = animation_pose(skeleton, clip)
    p = lambda n: hull([pose(f'Bip01 {side} {n}'.encode())[1]])[0]
    fingers = np.mean([p(f'Finger{i}') for i in range(1, 5)], axis=0)
    a, b = p('Hand')-p('Forearm'), fingers-p('Hand')
    return np.degrees(np.arccos(np.clip(a@b/np.linalg.norm(a)/np.linalg.norm(b), -1, 1)))


def close(clip, skeleton, mesh, tube, select, curl, toward=None, span=(np.radians(-60.), np.radians(80.))):
    """the largest turn toward the tube that keeps the selected skin clear of it and of the backrest"""

    def gap(delta):
        curl(delta)
        pose = animation_pose(skeleton, clip)
        points = skin(mesh, pose)
        return tube.gap(points[select(pose, points)]).min()-CLEARANCE
    if toward is None:
        toward = 1. if gap(np.radians(25.)) < gap(np.radians(-25.)) else -1.
    low, high = span
    if gap(low*toward) < 0:
        raise RuntimeError('cannot open off the tube')
    if gap(high*toward) > 0:
        return
    for _ in range(20):
        middle = (low+high)/2
        if gap(middle*toward) > 0:
            low = middle
        else:
            high = middle
    gap(low*toward)


def distal(mesh, names, name):
    """the skin of a digit past its joint"""
    def select(pose, points):
        rotation, origin = pose(name)
        along = local(points)-origin
        return owned(mesh, names) & (along@np.array(rotation)[:, 0] > .5)
    return select


def close_fingers(clip, skeleton, mesh, side, tube):
    """curl each finger, then the thumb, until it closes on the tube without entering it or the backrest"""
    links = {b.get_node_name(): b for b in clip.controlled_blocks}
    nodes = bones(skeleton)
    for finger in '1234':
        names = [f'Bip01 {side} Finger{finger}{j}'.encode() for j in ('', '1', '2')]
        rests = [np.array(nodes[n].rotation.as_list()).T for n in names]
        for name, rest in zip(names, rests):
            set_rotation(links[name], rest)
        #every donor finger joint curls about its own z
        for j, (name, rest) in enumerate(zip(names, rests)):
            close(clip, skeleton, mesh, tube, distal(mesh, names[j:], name),
                  lambda delta, name=name, rest=rest: set_rotation(links[name], rest@Rotation.from_euler('z', delta).as_matrix()),
                  1., (np.radians(-30.), np.radians(110.)))
    names = [f'Bip01 {side} Thumb{j}'.encode() for j in ('1', '11', '12')]
    pose = animation_pose(skeleton, clip)
    rest = quaternion(links[names[0]])
    #the thumb root swings round the tube's axis, in the hand's own frame
    axis = np.array(pose(f'Bip01 {side} Hand'.encode())[0]).T@TURN.T@tube.axis
    close(clip, skeleton, mesh, tube, lambda pose, points: owned(mesh, names), lambda delta: set_rotation(
        links[names[0]], Rotation.from_rotvec(axis*delta).as_matrix()@rest), span=(np.radians(-60.), np.radians(45.)))
    #then the middle joint and the tip turn their segment straight at the nearest point of the axis
    for j in (1, 2):
        name = names[j]
        pose = animation_pose(skeleton, clip)
        points = skin(mesh, pose)[owned(mesh, names[j:])]
        joint, tip = hull([pose(name)[1]])[0], points.mean(0)
        along = np.clip((tip-tube.low)@tube.axis, 0, tube.length)
        aim = np.cross(tip-joint, tube.low+tube.axis*along-joint)
        axis = np.array(pose(names[j-1])[0]).T@TURN.T@(aim/np.linalg.norm(aim))
        rest = quaternion(links[name])
        close(clip, skeleton, mesh, tube, distal(mesh, names[j:], name),
              lambda delta, name=name, rest=rest, axis=axis: set_rotation(links[name], Rotation.from_rotvec(axis*delta).as_matrix()@rest),
              1., (0., np.radians(60.)))


def grasp(clip, skeleton, mesh, side, sign, tube, centre, knuckles, hold):
    """close the hand on the tube in one grasp, return how many digits close round it and the wrist bend"""
    links = {b.get_node_name(): b for b in clip.controlled_blocks}
    nodes = bones(skeleton)
    digits = [f'Finger{f}{j}' for f in '1234' for j in ('', '1', '2')]+['Thumb1', 'Thumb11', 'Thumb12']
    for name in (f'Bip01 {side} {d}'.encode() for d in digits):
        set_rotation(links[name], np.array(nodes[name].rotation.as_list()).T)
    palm = owned(mesh, [f'Bip01 {side} Hand'.encode()])
    centre = centre.copy()
    for _ in range(3):
        if not np.isfinite(place_hand(clip, skeleton, side, sign, centre, knuckles, hold, tube)):
            return -1, np.inf, centre
        #seat the palm on the tube
        points = skin(mesh, animation_pose(skeleton, clip))
        centre[1] -= tube.gap(points[palm]).min()-CLEARANCE
    bend = place_hand(clip, skeleton, side, sign, centre, knuckles, hold, tube)
    try:
        close_fingers(clip, skeleton, mesh, side, tube)
    except RuntimeError:
        #the open hand already lies in the cushion
        return -1, np.inf, centre
    return len(closed(skin(mesh, animation_pose(skeleton, clip)), mesh[3][0], side, tube)), bend, centre


def closed(points, owner, side, tube):
    """the digits whose last two joints rest on the tube, or on the backrest cushion within the slot beside it"""
    surface, gap = tube.surface(points), tube.gap(points)
    digits = {f'Finger{f}': (f'Finger{f}1', f'Finger{f}2') for f in '1234'}
    digits['Thumb'] = ('Thumb11', 'Thumb12')
    found = []
    for digit, joints in digits.items():
        tip = np.isin(owner, [f'Bip01 {side} {j}'.encode() for j in joints])
        if gap[tip].min() < .15 and surface[tip].min() < SLOT:
            found.append(digit)
    return found


def hold_uprights(clip, skeleton):
    """each hand takes the grasp of least wrist bend among those that close the most digits round the tube"""
    fits = {}
    for side, sign in (('L', 1), ('R', -1)):
        tube = Tube(sign)
        mesh = hand_mesh(side)
        links = {b.get_node_name(): b for b in clip.controlled_blocks}
        nodes = bones(skeleton)
        for name in (f'Bip01 {side} Finger{f}{j}'.encode() for f in '1234' for j in ('', '1', '2')):
            set_rotation(links[name], np.array(nodes[name].rotation.as_list()).T)
        centre, knuckles = grip_point(clip, skeleton, mesh, side)
        bends = sorted((place_hand(clip, skeleton, side, sign, centre, knuckles, (roll, down), tube), (roll, down))
                       for roll in ROLL for down in (1., -1.))
        tried = []
        for bend, hold in bends:
            if bend > WRIST_BEND:
                break
            touching, bend, _ = grasp(clip, skeleton, mesh, side, sign, tube, centre, knuckles, hold)
            tried.append((-touching, bend, hold))
            if touching == 5:
                break
        touching, bend, hold = min(tried)
        touching, bend, seated = grasp(clip, skeleton, mesh, side, sign, tube, centre, knuckles, hold)
        fits[side] = dict(roll=hold[0], down=hold[1], wrist_bend=bend, digits_closed=touching, tried=len(tried),
                          centre=seated.round(2).tolist())
        print(side, fits[side])
    return fits


def fit():
    data, skeleton = load_nif(DONOR), load_nif(SKELETON)
    clip = data.roots[0]
    clip.name = SEQUENCE
    for block in clip.controlled_blocks:
        block.priority = 90
    root = next(b.interpolator for b in clip.controlled_blocks if b.get_node_name() == b'Bip01 NonAccum')
    for point in [root.translation]+[k.value for k in root.data.translations.keys]:
        point.x, point.y, point.z = 0., 0., ROOT_HEIGHT
    print('recline %.2f' % settle(clip, skeleton))
    plant_feet(clip, skeleton)
    hold_uprights(clip, skeleton)
    with OUTPUT.open('wb') as stream:
        data.write(stream)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--install-idle', action='store_true')
    args = parser.parse_args()
    fit()
    if args.install_idle:
        install_idle(FORM_ID, EDITOR_ID, OUTPUT.name)
