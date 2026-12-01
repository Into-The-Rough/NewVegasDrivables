"""Fit pivot boots to the accepted idle contacts on the imported native stirrups."""
import argparse
import configparser
import hashlib
import json
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Vector
from mathutils.kdtree import KDTree
from mathutils.bvhtree import BVHTree

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import render_hap_horse_rider_composite as composite
from horse_motion_import import install
from horse_riding_preview_frame import SaddleFrame, node_matrix
from horse_riding_posture_study import evaluated_points, connected_parts, _apply_chain_ik_targets
from horse_motion_asset_fit import local_transforms
from horse_canter_curves import blend
from validate_horse_motion_tack import import_tack
from render_horse_motion_studies import clearance, camera_at
from validate_horse_boot_fit import signed_distance

WORK = ROOT / 'build/horse-pivot-return'
LEGS = {'Bip01 ' + side + ' ' + part for side in ('L', 'R') for part in ('Thigh', 'Calf', 'Foot')}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--readback', action='store_true')
    args = parser.parse_args(sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else [])
    install()
    bpy.ops.wm.open_mainfile(filepath=str(ROOT / 'build/horse-motion-implementation/reins/fitted.blend'))
    horse, rider = bpy.data.objects['Horse'], bpy.data.objects['Rider']
    horse.matrix_world = rider.matrix_world = Matrix.Identity(4)
    expected = json.loads((ROOT / 'build/horse-motion-implementation/canter/saddle-base.json').read_text())
    original = import_tack(horse, ROOT / 'build/horse-motion-implementation/baseline/source/meshes/drivables/hap_horse/horse_creature.nif')
    tack = import_tack(horse, WORK / 'source/meshes/drivables/hap_horse/horse_creature.nif')
    assert len(original.data.vertices) == len(tack.data.vertices)
    assert [list(p.vertices) for p in original.data.polygons] == [list(p.vertices) for p in tack.data.polygons]
    tree = KDTree(len(expected))
    for i, point in enumerate(expected): tree.insert(Vector(point), i)
    tree.balance()
    mapping = [tree.find(vertex.co)[1:] for vertex in original.data.vertices]
    assert max(distance for _, distance in mapping) < .002
    ids = json.loads((ROOT / 'build/horse-motion-implementation/stirrup-fit.json').read_text())['tread_vertices']
    treads = {side: [i for i, (old, _) in enumerate(mapping) if old in vertices] for side, vertices in ids.items()}
    assert all(len(row) == 6 for row in treads.values()), treads
    parts = connected_parts(tack.data, [v.co for v in tack.data.vertices])
    ring_samples = []
    for indices in treads.values():
        ring = next(part for part in parts if indices[0] in part)
        faces = [list(p.vertices) for p in tack.data.polygons if all(i in ring for i in p.vertices)]
        edges = {tuple(sorted((face[i], face[(i+1) % len(face)]))) for face in faces for i in range(len(face))}
        ring_samples += [[i] for i in ring] + faces + list(edges)
    bpy.data.objects.remove(original, do_unlink=True)
    body = bpy.data.objects['UpperBody']
    actions, identities = {}, {}
    for gait, file in [('Idle', 'mtidle'), ('TurnLeft', 'actions/turn_left'), ('TurnRight', 'actions/turn_right')]:
        hp = WORK / 'source/meshes/drivables/hap_horse' / (file + '.kf')
        base = WORK / ('staged' if args.readback else 'source')
        rp = base / 'meshes/characters/_male/idleanims/drivables/horse_pack' / ('SpecialIdle_DrvHorse_Rider_' + gait + '.kf')
        identities[rp.relative_to(base).as_posix()] = hashlib.sha256(rp.read_bytes()).hexdigest()
        actions[gait] = [composite.import_kf(actor, str(path), sample_fps=960) for actor, path in ((horse, hp), (rider, rp))]

    def sample(gait, phase):
        return [composite.sample_basis(actor, action, start + (end - start) * phase)
                for actor, action in zip((horse, rider), actions[gait])
                for start, end in [composite.frame_range(action)]]

    idle = sample('Idle', .5)
    composite.apply_basis(horse, idle[0])
    config = configparser.ConfigParser(interpolation=None, strict=False)
    config.read(ROOT / 'config/NewVegasDrivables.ini')
    attachment = SaddleFrame(node_matrix(horse, 'DrvHorseSaddle'), config['Vehicle21'])

    def apply(poses):
        for actor, pose in zip((horse, rider), poses): composite.apply_basis(actor, pose)
        saddle = node_matrix(horse, 'DrvHorseSaddle')
        attachment.place_rider(rider, saddle)
        return saddle

    def centres():
        points = evaluated_points(tack)
        return {s: sum((points[i] for i in ix), Vector()) / len(ix) for s, ix in treads.items()}

    saddle = apply(idle)
    targets = centres()
    offsets, rotations, knees = {}, {}, {}
    for side in ('L', 'R'):
        foot = rider.matrix_world @ rider.pose.bones['Bip01 Foot.' + side].matrix
        offsets[side] = saddle.to_3x3().inverted() @ (foot.translation - targets[side])
        rotations[side] = saddle.to_3x3().inverted() @ foot.to_3x3()
        knees[side] = saddle.inverted() @ composite.bone_point(rider, 'Bip01 Calf.' + side)
        knees[side].z += 10 if side == 'L' else -10

    def fit(saddle):
        inverse = rider.matrix_world.inverted()
        targets = centres()
        ankles, poles, chains = {}, {}, {}
        for side in ('L', 'R'):
            foot = rider.pose.bones['Bip01 Foot.' + side]
            matrix = (inverse.to_3x3() @ saddle.to_3x3() @ rotations[side]).to_4x4()
            matrix.translation = foot.matrix.translation
            foot.matrix = matrix
            ankles[side] = inverse @ (targets[side] + saddle.to_3x3() @ offsets[side])
            poles[side] = inverse @ (saddle @ knees[side])
            chains[side] = tuple('Bip01 ' + part + '.' + side for part in ('Thigh', 'Calf', 'Foot'))
        bpy.context.view_layer.update()
        _apply_chain_ik_targets(rider, set(rider.pose.bones.keys()), chains, ankles, poles)

    def measure(saddle):
        targets = centres()
        error = max((composite.bone_point(rider, 'Bip01 Foot.' + side) - targets[side]
                     - saddle.to_3x3() @ offsets[side]).length for side in ('L', 'R'))
        bvh = BVHTree.FromObject(body, bpy.context.evaluated_depsgraph_get())
        inverse = body.matrix_world.inverted()
        points = evaluated_points(tack)
        gap = max(min(bvh.find_nearest(inverse @ points[i])[3] for i in ids) for ids in treads.values())
        ring = min(signed_distance(bvh, inverse @ (sum((points[i] for i in row), Vector()) / len(row))) for row in ring_samples)
        inside = clearance(rider, body, bpy.data.objects['Horse Body'])
        return dict(ankle_target_error=error, tread_surface_gap=gap, body_clearance=min(inside.values()), clearance_by_bone=inside, minimum_ring_distance=ring)

    report, poses = {}, {}
    report['Idle'] = measure(saddle)
    for gait in ('TurnLeft', 'TurnRight'):
        rows, samples = [], []
        for i in range(129):
            pose = sample(gait, (i % 128) / 128)
            saddle = apply(pose)
            if not args.readback: fit(saddle)
            if i % 8 == 0: samples.append(measure(saddle))
            if args.readback and i == 64:
                bpy.data.objects['Saddle'].hide_render = True
                scene = bpy.context.scene
                scene.render.engine = 'BLENDER_WORKBENCH'
                scene.render.resolution_x = scene.render.resolution_y = 800
                scene.render.resolution_percentage = 100
                for view in ('side', 'rear'):
                    camera_at(scene.camera, view)
                    scene.render.filepath = str(WORK / (gait + '-' + view + '.png'))
                    bpy.ops.render.render(write_still=True)
            rows.append({'time': i / 120, 'rider': {n: p for n, p in local_transforms(rider).items() if n in LEGS}})
            poses[gait, i] = [pose[0], {b.name: b.matrix_basis.copy() for b in rider.pose.bones}]
        report[gait] = {'maximum_ankle_error': max(s['ankle_target_error'] for s in samples),
                        'maximum_tread_gap': max(s['tread_surface_gap'] for s in samples),
                        'minimum_ring_distance': min(s['minimum_ring_distance'] for s in samples),
                        'minimum_clearance': min(s['body_clearance'] for s in samples),
                        'clearance_by_bone': {n: min(s['clearance_by_bone'][n] for s in samples) for n in samples[0]['clearance_by_bone']}}
        if not args.readback: (WORK / (gait + '.json')).write_text(json.dumps(rows, separators=(',', ':')) + '\n')
        print('PIVOT CONTACT', gait, report[gait], flush=True)
    if args.readback:
        for gait in ('TurnLeft', 'TurnRight'):
            samples, matched = [], []
            for phase in (0, 32, 64, 96):
                for h in (0, .25, .5, .75, 1):
                    for r in (0, .25, .5, .75, 1):
                        pose = [blend([poses[gait, phase][k], idle[k]], [1 - w, w]) for k, w in enumerate((h, r))]
                        saddle = apply(pose)
                        row = measure(saddle)
                        samples.append(row)
                        if h == r: matched.append(row)
            report[gait + '_return'] = {'samples': len(samples),
                'maximum_ankle_error': max(s['ankle_target_error'] for s in samples),
                'maximum_tread_gap': max(s['tread_surface_gap'] for s in samples),
                'minimum_ring_distance': min(s['minimum_ring_distance'] for s in samples),
                        'minimum_clearance': min(s['body_clearance'] for s in samples),
                        'clearance_by_bone': {n: min(s['clearance_by_bone'][n] for s in samples) for n in samples[0]['clearance_by_bone']}}
            report[gait + '_matched_return'] = {
                'maximum_tread_gap': max(s['tread_surface_gap'] for s in matched),
                'minimum_ring_distance': min(s['minimum_ring_distance'] for s in matched),
                'clearance_by_bone': {n: min(s['clearance_by_bone'][n] for s in matched) for n in matched[0]['clearance_by_bone']}}
            print('PIVOT MATCHED RETURN', gait, report[gait + '_matched_return'], flush=True)
            print('PIVOT RETURN', gait, report[gait + '_return'], flush=True)
    if args.readback:
        for gait in ('TurnLeft', 'TurnRight'):
            for name in (gait, gait + '_matched_return'):
                row = report[name]
                assert row['maximum_tread_gap'] < 1.25, (name, row)
                assert row['minimum_ring_distance'] > -.05, (name, row)
                assert min(v for n, v in row['clearance_by_bone'].items() if n != 'Bip01 Pelvis') > 0, (name, row)
    report['rider_files'] = identities
    (WORK / ('readback.json' if args.readback else 'fit.json')).write_text(json.dumps(report, indent=2) + '\n')


if __name__ == '__main__': main()
