"""Place motorcycle wrist targets from the handle geometry and curled-finger grasp centres."""
import argparse
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat as N
from author_motorcycle_mudguard import ROOT, TARGET, load, find, parent, points
from validate_motorcycle_rider_kf import animation_pose

SKELETON = ROOT/'assets/work/wheelchair/rider_sources/vanilla_skeleton.nif'
POSE = ROOT/'mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvMotorcycleRider.kf'
#NiMatrix3::MakeZRotation(+pi/2), matching StartBicycleRider's axis correction
AXIS = np.array([[0, 1, 0], [-1, 0, 0], [0, 0, 1]])
SEAT = np.array([0, -11, 8.5])


def matrix(node, root):
    return np.array(node.get_transform(root).as_list()).T


def rider_pose(root):
    pose = animation_pose(load(SKELETON).roots[0], load(POSE).roots[0])
    frame = matrix(find(root, b'RotControl'), root)
    def bone(name):
        rotation, position = pose(name.encode())
        world = np.eye(4)
        world[:3, :3] = frame[:3, :3] @ AXIS @ np.array(rotation)
        world[:3, 3] = (frame @ np.r_[AXIS @ (np.array(position) + SEAT), 1])[:3]
        return world
    return bone


#the 18-vertex outer rings of the two rubber grips in Anims_Steer_base_
GRIP_RINGS = {'L': (914, 932), 'R': (676, 694)}
GRASP_FROM_END = 5.0


def handle_grasp(root, side):
    shape = find(root, b'Anims_Steer_base_')
    a, b = GRIP_RINGS[side]
    if shape.skin_instance:
        vertices, _ = shape.get_skin_deformation()
        ring = np.array([v.as_list()+[1] for v in vertices[a:b]]) @ matrix(shape, root).T
        ring = ring[:, :3]
    else:
        ring = points(shape, root)[a:b]
    end = ring.mean(axis=0)
    _, singular, axes = np.linalg.svd(ring - end)
    assert singular[-1] < .01 and abs(singular[0] - singular[1]) < .01
    radius = np.linalg.norm(ring - end, axis=1)
    assert np.all((radius > 1.8) & (radius < 1.9))
    outward = axes[-1]
    rider_right = (matrix(find(root, b'RotControl'), root)[:3, :3] @ AXIS)[:, 0]
    if outward @ rider_right * (-1 if side == 'L' else 1) < 0:
        outward = -outward
    return end - outward * GRASP_FROM_END, outward


def palm_offset(pose, side):
    inverse = np.linalg.inv(pose('Bip01 '+side+' Hand'))
    centres = []
    for digit in ('Finger2', 'Finger3'):
        p, q, r = [(inverse @ pose('Bip01 '+side+' '+digit+suffix))[:3, 3]
                   for suffix in ('', '1', '2')]
        u, v = q-p, r-p
        normal = np.cross(u, v)
        normal /= np.linalg.norm(normal)
        #the curled phalanges surround the bar; their circle centre is the grasp
        centres.append(p + np.linalg.solve(np.array([2*u, 2*v, normal]),
                                           [u@u, v@v, 0]))
    return np.mean(centres, axis=0)


def wrist_target(root, side):
    pose = rider_pose(root)
    hand = pose('Bip01 '+side+' Hand')
    centre, axis = handle_grasp(root, side)
    across = hand[:3, 2] * (1 if side == 'L' else -1)
    v = np.cross(across, axis)
    cross = np.array([[0, -v[2], v[1]], [v[2], 0, -v[0]], [-v[1], v[0], 0]])
    rotate = np.eye(3) + cross + cross @ cross / (1 + across @ axis)
    target = np.eye(4)
    target[:3, :3] = rotate @ hand[:3, :3]
    target[:3, 3] = centre - target[:3, :3] @ palm_offset(pose, side)
    return target


def author(data):
    root = data.roots[0]
    steer = find(root, b'SteerFL')
    inverse = np.linalg.inv(matrix(steer, root))
    for side in ('L', 'R'):
        name = ('BicycleGrip'+side).encode()
        grip = next((n for n in root.get_global_iterator()
                     if isinstance(n, N.NiNode) and n.name == name), None)
        if grip is None:
            grip = N.NiNode()
            grip.name = name
            grip.flags = 14
            steer.add_child(grip)
        assert parent(root, grip) is steer
        local = inverse @ wrist_target(root, side)
        scale = np.linalg.norm(local[:3, 0])
        grip.scale = float(scale)
        for row in range(3):
            for col in range(3):
                setattr(grip.rotation, f'm_{row+1}{col+1}', float(local[col, row]/scale))
        grip.translation.x, grip.translation.y, grip.translation.z = local[:3, 3]


def check(data):
    root = data.roots[0]
    steer = find(root, b'SteerFL')
    pose = rider_pose(root)
    for side in ('L', 'R'):
        grip = find(root, ('BicycleGrip'+side).encode())
        assert grip is not None and parent(root, grip) is steer
        assert grip.num_children == 0 and grip.collision_object is None
        target = matrix(grip, root)
        centre, axis = handle_grasp(root, side)
        palm = target @ np.r_[palm_offset(pose, side), 1]
        assert np.allclose(palm[:3], centre, atol=2e-4), (side, palm[:3], centre)
        across = target[:3, 2] * (1 if side == 'L' else -1)
        assert np.allclose(across, axis, atol=2e-4)
        assert np.isclose(np.linalg.det(target[:3, :3]), 1, atol=2e-4)
    #the wheel spins and compresses independently of the steering branch
    wheel = find(root, b'WheelFL')
    saved = wheel.get_transform()
    before = [matrix(find(root, ('BicycleGrip'+s).encode()), root) for s in ('L','R')]
    wheel.translation.z += 10
    wheel.scale *= .82
    for s, expected in zip(('L','R'), before):
        assert np.allclose(matrix(find(root, ('BicycleGrip'+s).encode()), root), expected)
    wheel.set_transform(saved)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    for path in (TARGET, TARGET.with_name('motorcycle.nif')):
        data = load(path)
        if not args.check:
            author(data)
            with path.open('wb') as stream:
                data.write(stream)
        check(load(path))
    print('motorcycle grips: palm centres on mesh grips, wrist axes along bars, steered parent and wheel isolation PASS')


if __name__ == '__main__':
    main()
