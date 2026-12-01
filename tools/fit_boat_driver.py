"""Fit the Old Rusty Boat helm idles, the wheel centred and turned left and right for the steer poses, without changing the
shared seated idle.

usage: python3 tools/fit_boat_driver.py [--side centre left right] [--install-idle]
"""
import argparse
import numpy as np
from scipy.spatial.transform import Rotation
from build_small_plane_driver_kf import build, install_idle, OUTPUT as PLANE_CLIP
from validate_motorcycle_rider_kf import load_nif, animation_pose, NifFormat
from build_hoverbike_rider_kf import SKELETON, set_rotation, fit_limb

OUTPUT = PLANE_CLIP.with_name('SpecialIdle_DrvBoatDriverFitted.kf')
SEQUENCE = b'SpecialIdle_DrvBoatDriverFitted'
FORM_ID = 0x0147B49E
EDITOR_ID = 'DrvBoatDriverFittedIdle'
#steer side as BoatRuntime reads it, positive turns right: clip stem, IDLE form and editor id
POSES = {0: ('Fitted', FORM_ID, EDITOR_ID), -1: ('Left', 0x0147B4A3, 'DrvBoatDriverLeftIdle'),
         1: ('Right', 0x0147B4A4, 'DrvBoatDriverRightIdle')}
#[Vehicle35] fHelmTurn, degrees BoatHelm turns the wheel about its axle for a side pose
HELM_TURN = 25.
#a turned hand may roll about the rim's tangent, fingers still closed round the tube, and the elbow swing about the
#shoulder to wrist line, by the least that keeps the wrist within the centre pose's bend
WRIST_BEND = 28.
ROLL_SEARCH = np.radians(np.arange(-30., 31., 2.5))
SWIVEL_SEARCH = np.radians(np.arange(-45., 46., 7.5))
#a wheel turns the hands about the axle and leaves the shoulders square, only the head looks into the turn, degrees
HEAD_TURN = 10.
#skin gap a rolled hand keeps from the rim tube
CLEARANCE = .03
#[Vehicle35] fDriverSeatFwd/Side/Z, passenger seats are offsets from it
SEAT = np.array((-102., 40., 80.))
PELVIS = np.array((-101.5, 40., 143.3))
#rim centreline radius 16, tube radius 1.8
WHEEL = np.array((-55., 40., 168.))
RIM_RADIUS = 16.
RIM_TUBE = 1.8
ANKLE = np.array((-69.5, 58., 119.3))
#spine straightening over the donor pilot's hunch eases up the back, leaving a relaxed round, pelvis and lumbar tilt back together
TILT = np.radians(10)
SPINE_BEND = np.radians((11., 8., 4.))
NECK_BEND = np.radians((-6., -6.))
#hand frame point the rim centreline passes through, under the finger roots and clear of the palm
GRIP_CENTRE = {'L': (7.4, 3.55, -.16), 'R': (7.4, 3.57, .16)}
#degrees from the top of the rim, roll about its tangent, knuckle line along or against it
GRIP_PLACE = {'L': (48., 355., -1), 'R': (48., 0., 1)}
#index to little finger flexion at the root, middle and tip joints, degrees about each donor curl axis
FINGER_FLEX = {
    'L': ((29.4, 45.9, 21.), (32.1, 50.5, 24.3), (29.1, 39.8, 28.), (24.6, 28.7, 22.4)),
    'R': ((29.9, 45.4, 21.2), (32.4, 49.4, 23.9), (30.2, 39.8, 27.9), (25.6, 28.8, 22.8)),
}
#thumb root, middle and tip turns over the donor, degrees about local axes
THUMB_TURN = {
    'L': ((2.27, 14.27, -15.22), (2.49, 2.33, -.26), (.06, 1.57, .2)),
    'R': ((-1.17, 15.4, -8.32), (.1, 4.33, -2.1), (0., -.1, .05)),
}


def grip():
    contact = WHEEL+(0, RIM_RADIUS*np.sin(np.radians(GRIP_PLACE['L'][0])),
                     RIM_RADIUS*np.cos(np.radians(GRIP_PLACE['L'][0])))
    return tuple(contact-PELVIS)


def foot():
    return tuple(ANKLE-PELVIS)


def relax(sequence, skeleton):
    #the donor pilot hunches over a yoke, the helm sits ahead of an upright seat
    links = {b.get_node_name(): b for b in sequence.controlled_blocks}

    def turn(name, parent, angle):
        pose = animation_pose(skeleton, sequence)
        delta = Rotation.from_euler('x', angle).as_matrix()
        set_rotation(links[name], np.array(pose(parent)[0]).T@delta@np.array(pose(name)[0]))

    gaze = np.array(animation_pose(skeleton, sequence)(b'Bip01 Head')[0])
    turn(b'Bip01 Pelvis', b'Bip01 NonAccum', TILT)
    for thigh in (b'Bip01 L Thigh', b'Bip01 R Thigh'):
        turn(thigh, b'Bip01 Pelvis', -TILT)
    turn(b'Bip01 Spine', b'Bip01 NonAccum', TILT+SPINE_BEND[0])
    turn(b'Bip01 Spine1', b'Bip01 Spine', SPINE_BEND[1])
    turn(b'Bip01 Spine2', b'Bip01 Spine1', SPINE_BEND[2])
    turn(b'Bip01 Neck', b'Bip01 Spine2', NECK_BEND[0])
    turn(b'Bip01 Neck1', b'Bip01 Neck', NECK_BEND[1])
    pose = animation_pose(skeleton, sequence)
    set_rotation(links[b'Bip01 Head'], np.array(pose(b'Bip01 Neck1')[0]).T@gaze)


def bones(skeleton):
    return {b.name: b for b in skeleton.get_global_iterator() if isinstance(b, NifFormat.NiAVObject) and b.name}


def flex_hands(sequence, skeleton):
    links = {b.get_node_name(): b for b in sequence.controlled_blocks}
    nodes = bones(skeleton)
    for side in 'LR':
        for finger in range(1, 5):
            names = [f'Bip01 {side} Finger{finger}{j}'.encode() for j in ('', '1', '2')]
            rests = [np.array(nodes[n].rotation.as_list()).T for n in names]
            donors = [quaternion(links[n]) for n in names]
            curls = [Rotation.from_matrix(r.T@d).as_rotvec() for r, d in zip(rests, donors)]
            #the donor tip joints sit at rest, they bend about the middle joint's axis
            axes = [c/np.linalg.norm(c) for c in (curls[0], curls[1], curls[1])]
            for name, rest, axis, angle in zip(names, rests, axes, FINGER_FLEX[side][finger-1]):
                set_rotation(links[name], rest@Rotation.from_rotvec(axis*np.radians(angle)).as_matrix())
        for joint, turn in zip(('Thumb1', 'Thumb11', 'Thumb12'), THUMB_TURN[side]):
            link = links[f'Bip01 {side} {joint}'.encode()]
            set_rotation(link, quaternion(link)@Rotation.from_rotvec(np.radians(turn)).as_matrix())


def quaternion(link):
    data = link.interpolator.data
    q = data.quaternion_keys[0].value if data and data.num_rotation_keys else link.interpolator.rotation
    return Rotation.from_quat([q.x, q.y, q.z, q.w]).as_matrix()


def look_into_turn(sequence, skeleton, side):
    links = {b.get_node_name(): b for b in sequence.controlled_blocks}
    pose = animation_pose(skeleton, sequence)
    #positive steer turns right, a negative yaw about the vertical
    twist = Rotation.from_rotvec((0., 0., -side*np.radians(HEAD_TURN))).as_matrix()
    set_rotation(links[b'Bip01 Head'], np.array(pose(b'Bip01 Neck1')[0]).T@twist@np.array(pose(b'Bip01 Head')[0]))


def rim_gap(sequence, skeleton, mesh):
    """the skinned hand's closest approach to the rim tube's surface"""
    names, binds, weights, _ = mesh
    pose = animation_pose(skeleton, sequence)
    total = 0
    for i, (name, bound) in enumerate(zip(names, binds)):
        rotation, origin = pose(name)
        total = total+weights[:, i, None]*(bound@np.array(rotation).T+origin)
    offset = total*(-1, -1, 1)+SEAT-WHEEL
    return (np.hypot(offset[:, 0], np.linalg.norm(offset[:, 1:], axis=1)-RIM_RADIUS)-RIM_TUBE).min()


def hold_rim(sequence, skeleton, side=0):
    #pivot space is the boat frame turned 180 degrees about z around the seat
    flip = np.diag((-1., -1., 1.))
    #a right turn rolls the top of the rim to starboard, the hands ride round with it
    wheel = Rotation.from_rotvec((side*np.radians(HELM_TURN), 0., 0.))
    links = {b.get_node_name(): b for b in sequence.controlled_blocks}
    for hand, sign in (('L', 1), ('R', -1)):
        pose = animation_pose(skeleton, sequence)
        origin = np.array(pose(f'Bip01 {hand} Hand'.encode())[1])
        local = lambda n: np.array(pose(f'Bip01 {hand} Hand'.encode())[0]).T@(np.array(pose(n.encode())[1])-origin)
        knuckles = local(f'Bip01 {hand} Finger4')-local(f'Bip01 {hand} Finger1')
        angle, roll, along = GRIP_PLACE[hand]
        angle = np.radians(angle)
        point = WHEEL+(0, sign*RIM_RADIUS*np.sin(angle), RIM_RADIUS*np.cos(angle))
        tangent = np.array((0., -(point-WHEEL)[2], (point-WHEEL)[1]))
        tangent /= np.linalg.norm(tangent)
        turn = Rotation.from_rotvec(tangent*np.radians(roll))*Rotation.align_vectors(
            [tangent], [knuckles/np.linalg.norm(knuckles)*along])[0]
        point, turn, tangent = WHEEL+wheel.apply(point-WHEEL), wheel*turn, wheel.apply(tangent)
        pole = PELVIS+(25, sign*16, 10)
        names = [f'Bip01 {hand} {b}'.encode() for b in ('UpperArm', 'Forearm', 'Hand')]
        start = [quaternion(links[n]) for n in names]

        def place(roll, swivel=0.):
            #fit_limb swings from the current pose, every trial starts where the centre fit does so the twist matches
            for n, rotation in zip(names, start):
                set_rotation(links[n], rotation)
            grasp = Rotation.from_rotvec(tangent*roll)*turn
            wrist = point-grasp.apply(GRIP_CENTRE[hand])
            pose = animation_pose(skeleton, sequence)
            shoulder, elbow, palm = (np.array(pose(n)[1]) for n in names)
            if np.linalg.norm(flip@(wrist-SEAT)-shoulder) >= np.linalg.norm(elbow-shoulder)+np.linalg.norm(palm-elbow)-.01:
                return np.inf
            base = flip@shoulder+SEAT
            reach = (wrist-base)/np.linalg.norm(wrist-base)
            elbow_pole = base+Rotation.from_rotvec(reach*swivel).apply(pole-base)
            fit_limb(sequence, skeleton, names, f'Bip01 {hand} Clavicle'.encode(),
                     flip@(wrist-SEAT), flip@(elbow_pole-SEAT))
            pose = animation_pose(skeleton, sequence)
            set_rotation(links[names[2]], np.array(pose(names[1])[0]).T@flip@grasp.as_matrix())
            pose = animation_pose(skeleton, sequence)
            p = lambda n: np.array(pose(f'Bip01 {hand} {n}'.encode())[1])
            fingers = np.mean([p(f'Finger{i}') for i in range(1, 5)], axis=0)
            a, b = p('Hand')-p('Forearm'), fingers-p('Hand')
            return np.degrees(np.arccos(np.clip(a@b/np.linalg.norm(a)/np.linalg.norm(b), -1, 1)))
        if not side:
            place(0.)
            continue
        from fit_hovercraft_driver import hand_mesh
        mesh = hand_mesh(hand)
        fits = [(bend, rim_gap(sequence, skeleton, mesh), roll, swivel) for roll in ROLL_SEARCH for swivel in SWIVEL_SEARCH
                for bend in [place(roll, swivel)] if np.isfinite(bend)]
        clear = [fit for fit in fits if fit[1] >= CLEARANCE]
        easy = [fit for fit in clear if fit[0] <= WRIST_BEND]
        best = (min(easy, key=lambda fit: abs(fit[2])+abs(fit[3])) if easy else min(clear) if clear
                else max(fits, key=lambda fit: fit[1]))
        place(*best[2:])
        print(hand, 'wrist bend %.1f rim gap %.3f roll %.1f swivel %.1f' % (best[0], best[1], *np.degrees(best[2:])))


def clip_path(side):
    name = 'SpecialIdle_DrvBoatDriver'+POSES[side][0]
    return OUTPUT.with_name(name+'.kf'), name.encode()


def fit(side=0):
    output, sequence = clip_path(side)
    build(output, sequence, grip(), foot(), relax)
    data, skeleton = load_nif(output), load_nif(SKELETON)
    clip = data.roots[0]
    pose = animation_pose(skeleton, clip)
    target = (PELVIS-SEAT)*(-1,-1,1)
    shift = target-np.array(pose(b'Bip01 Pelvis')[1])
    root = next(b.interpolator for b in clip.controlled_blocks
                if b.get_node_name() == b'Bip01 NonAccum')
    for point in [root.translation]+[k.value for k in root.data.translations.keys]:
        point.x += shift[0]
        point.y += shift[1]
        point.z += shift[2]
    flex_hands(clip, skeleton)
    look_into_turn(clip, skeleton, side)
    hold_rim(clip, skeleton, side)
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
