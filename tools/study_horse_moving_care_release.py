"""Compare advancing care fade-out with an offline grip-preserving release."""
import argparse
import configparser
import json
import math
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Quaternion, Vector

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from check_horse_moving_care import (Review, RIDER_MASK, aggregate, blend_basis,
                                   digest, geometry, maximum_distance,
                                   measured_failures)
import check_horse_moving_care as original_review
from build_pogo_rider_kf import solve_chain, set_global_rotation
from horse_motion_asset_fit import local_transforms
import render_hap_horse_rider_composite as composite
from horse_affinity_import import continuous_quaternions
from horse_motion_import import install
from horse_riding_preview_frame import SaddleFrame, node_matrix

SOURCE = ROOT / 'assets/work/horse-moving-care/moving-care-trot.blend'
OUTPUT = ROOT / 'assets/work/horse-moving-care-release'
CUTS = (.25, .65, 1.1, 1.6, 2.2, 2.75)
GAITS = {'Idle': 'mtidle', 'Walk': 'locomotion/mtforward', 'TrotLeft': 'locomotion/mtfastleft',
         'TrotRight': 'locomotion/mtfastright', 'Canter': 'locomotion/mtdodgeforward',
         'CanterLeft': 'locomotion/mtjumploopleft', 'Gallop': 'locomotion/mtjumploopforward'}


class OtherBase:
    def __init__(self, review, gait):
        install()
        self.review, self.gait = review, gait
        self.paths = [ROOT/'mod/meshes/drivables/hap_horse'/(GAITS[gait]+'.kf'),
                      ROOT/'mod/meshes/characters/_male/idleanims/drivables/horse_pack'/
                      ('SpecialIdle_DrvHorse_Rider_'+gait+'.kf')]
        idle = composite.import_kf(review.horse, str(ROOT/'mod/meshes/drivables/hap_horse/mtidle.kf'), sample_fps=960)
        continuous_quaternions(idle)
        composite.apply_basis(review.horse, composite.sample_basis(review.horse, idle, composite.frame_range(idle)[0]))
        config = configparser.ConfigParser(interpolation=None, strict=False)
        config.read(ROOT/'config/NewVegasDrivables.ini')
        self.attachment = SaddleFrame(node_matrix(review.horse, 'DrvHorseSaddle'), config['Vehicle21'])
        self.actions = [composite.import_kf(actor, str(path), sample_fps=960)
                        for actor, path in zip(review.armatures, self.paths)]
        for action in self.actions:
            continuous_quaternions(action)
        self.duration = (composite.frame_range(self.actions[0])[1]-composite.frame_range(self.actions[0])[0])/30
        self.sample(0)
        self.root_origin = review.horse.pose.bones['Bip01 NonAccum'].head.y
        review.scene.render.fps = int(review.fps)

    def sample(self, phase):
        poses = []
        for actor, action in zip(self.review.armatures, self.actions):
            actor.animation_data.action = None
            for bone in actor.pose.bones:
                bone.matrix_basis = Matrix.Identity(4)
            start, end = composite.frame_range(action)
            poses.append(composite.sample_basis(actor, action, start+(phase%1)*(end-start)))
        for actor, pose in zip(self.review.armatures, poses):
            composite.apply_basis(actor, pose)
        shift = self.review.horse.pose.bones['Bip01 NonAccum'].head.y-getattr(self, 'root_origin', 0)
        self.review.horse.matrix_world = Matrix.Translation(Vector((0, -shift, 0)))
        self.attachment.place_rider(self.review.rider, node_matrix(self.review.horse, 'DrvHorseSaddle'))
        bpy.context.view_layer.update()


def state(review):
    return {'basis': {o.name: {b.name: b.matrix_basis.copy() for b in o.pose.bones}
                      for o in review.armatures},
            'placement': {o.name: o.matrix_world.copy() for o in review.armatures},
            'left': review.rider.pose.bones['Bip01 Hand.L'].matrix.copy(),
            'elbow': review.rider.pose.bones['Bip01 Forearm.L'].head.copy(),
            'left_skin': geometry(review.meshes['LeftHand:0'])[0]}


def native_blend(a, b, amount):
    pa, qa, sa = a.decompose()
    pb, qb, sb = b.decompose()
    if qa.dot(qb) < 0:
        qb.negate()
    q = Quaternion(tuple(x * (1 - amount) + y * amount for x, y in zip(qa, qb)))
    q.normalize()
    return Matrix.LocRotScale(pa.lerp(pb, amount), q, sa.lerp(sb, amount))


def apply_release(review, source, base, amount, corrected, native=False):
    for actor, allowed in ((review.rider, RIDER_MASK), (review.horse, review.changed_horse)):
        actor.animation_data.action = None
        actor.matrix_world = base['placement'][actor.name].copy()
        for bone in actor.pose.bones:
            bone.matrix_basis = base['basis'][actor.name][bone.name].copy()
        for name in allowed:
            if name in actor.pose.bones:
                actor.pose.bones[name].matrix_basis = (native_blend if native else blend_basis)(
                    source['basis'][actor.name][name], base['basis'][actor.name][name], amount)
    bpy.context.view_layer.update()
    if corrected:
        solve_chain(review.rider, 'Bip01 UpperArm.L', 'Bip01 Forearm.L', 'Bip01 Hand.L',
                    base['left'].translation, base['elbow'])
        set_global_rotation(review.rider.pose.bones['Bip01 Hand.L'], base['left'].to_3x3())
        bpy.context.view_layer.update()


def release(review, cut, duration, hz, mode, full, easing, frequency=1, target=None, target_phase=0):
    review.set_time(cut, True)
    captured = state(review)
    rows, samples = [], []
    for index in range(math.ceil(duration * hz) + 1):
        elapsed = min(duration, index / hz)
        seconds = cut + elapsed * frequency
        if mode.startswith('advancing'):
            review.set_time(seconds, True)
            source = state(review)
        else:
            source = captured
        if target:
            target.sample(target_phase+elapsed*frequency/target.duration)
        else:
            review.set_time(seconds, False)
        base = state(review)
        before = review.capture() if full else None
        amount = elapsed / duration
        if easing == 'smooth':
            amount = amount * amount * (3 - 2 * amount)
        elif easing == 'native':
            ease = 1 - amount
            amount = (1 - ease) / (ease * ease + 1 - ease)
        apply_release(review, source, base, amount, mode.endswith('ik'), easing == 'native')
        if full:
            row = review.compare(before, seconds)
            row['non_grip_support_matrix_error'] = max(
                abs(a-b)
                for actor, excluded in ((review.rider, review.right_world), (review.horse, review.horse_world))
                for bone in actor.pose.bones if bone.name not in excluded
                for ra, rb in zip(before['bones'][actor.name][bone.name], actor.matrix_world @ bone.matrix)
                for a, b in zip(ra, rb))
            rows.append(row)
        else:
            left = review.rider.matrix_world @ review.rider.pose.bones['Bip01 Hand.L'].matrix
            expected = base['placement']['Rider'] @ base['left']
            rows.append({'seconds': seconds,
                         'left_wrist': (left.translation - expected.translation).length,
                         'left_matrix': max(abs(a-b) for ra, rb in zip(left, expected) for a, b in zip(ra, rb)),
                         'left_skin': maximum_distance(base['left_skin'], geometry(review.meshes['LeftHand:0'])[0])})
        if mode.endswith('ik'):
            samples.append({'time': elapsed, 'source_time': seconds,
                            'horse': local_transforms(review.horse),
                            'rider': local_transforms(review.rider)})
    summary = aggregate(rows) if full else {
        'max_left_wrist_excursion': max(r['left_wrist'] for r in rows),
        'max_left_hand_matrix_component_error': max(r['left_matrix'] for r in rows),
        'max_left_hand_skin_vertex_change': max(r['left_skin'] for r in rows)}
    if full:
        summary['max_non_grip_support_matrix_error'] = max(r['non_grip_support_matrix_error'] for r in rows)
        failures = measured_failures(summary, str(cut))
        failures = [f for f in failures if not f.endswith((': max_protected_world_matrix_error', ': left grip wrist drift'))]
        if summary['max_non_grip_support_matrix_error'] > .002:
            failures.append(str(cut)+': non-grip support drift')
        if summary['max_left_wrist_excursion'] > .05:
            failures.append(str(cut)+': left grip exceeds explicit .05-unit release budget')
    else:
        failures = []
    return {'cut': cut, 'duration': duration, 'hz': hz, 'mode': mode, 'weight': easing, 'frequency': frequency,
            'target_gait': target.gait if target else 'matching '+getattr(review, 'gait', 'Trot'), 'target_phase': target_phase,
            'summary': summary,
            'failures': failures,
            'samples': samples, 'rows': rows}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--full', action='store_true')
    parser.add_argument('--scene', type=Path, default=SOURCE)
    parser.add_argument('--gait', default='Trot')
    parser.add_argument('--authoring', type=Path)
    parser.add_argument('--output', type=Path, default=OUTPUT)
    parser.add_argument('--completed', action='store_true')
    parser.add_argument('--export-rider', type=Path)
    parser.add_argument('--export-horse', type=Path)
    parser.add_argument('--hz', type=int, default=60)
    parser.add_argument('--cuts', type=float, nargs='+', default=CUTS)
    parser.add_argument('--modes', nargs='+', default=['captured', 'advancing', 'advancing-ik'])
    parser.add_argument('--weight', choices=['linear', 'smooth', 'native'], default='linear')
    parser.add_argument('--duration', type=float, default=.2)
    parser.add_argument('--frequency', type=float, default=1)
    parser.add_argument('--targets', nargs='+', choices=list(GAITS))
    parser.add_argument('--target-phases', type=float, nargs='+', default=[0, .25, .5, .75])
    args = parser.parse_args(sys.argv[sys.argv.index('--')+1:] if '--' in sys.argv else [])
    output = args.output
    output.mkdir(parents=True, exist_ok=True)
    source_hash = digest(args.scene)
    authoring = args.authoring or original_review.WORK/'authoring.json'
    authoring_hash = digest(authoring)
    review = Review(args.scene, args.gait, args.authoring)
    review.gait = args.gait
    result = {'source_scene_sha256': source_hash, 'tool_sha256': digest(Path(__file__)),
              'geometry_tool_sha256': digest(Path(original_review.__file__)),
              'authoring_sha256': authoring_hash,
              'scope': 'offline pose-blend experiments; no native playback assertion',
              'native_integration': 'corrected variants require baked phase-matched release tracks; IK is authoring only',
              'native_fade_contract': 'advancing care/base; hemisphere-corrected normalized quaternion sum; care=e^2/(e^2+1-e), e=1-elapsed/duration; exactly two active priority tiers, both weight1',
              'release_limits': {'left_wrist': .05, 'left_hand_skin': .5, 'non_grip_support': .002,
                                 'reason': 'explicit release budget; completed gesture grip remains at .002, same as protected supports'},
              'full_geometry_checks': args.full, 'results': []}
    if args.completed:
        rows = [review.at(min(review.duration, i/args.hz)) for i in range(math.ceil(review.duration*args.hz)+1)]
        summary = aggregate(rows)
        summary['intended_contact'] = aggregate([r for r in rows if review.contact['interval'][0] <= r['seconds'] <= review.contact['interval'][1]])
        result['completed'] = {'hz': args.hz, 'summary': summary,
                               'failures': measured_failures(summary, 'completed', contact=True)}
        (output/f'completed-{args.hz}hz.json').write_text(json.dumps(rows, separators=(',', ':'))+'\n')
        print('COMPLETED_STUDY', args.gait, args.hz, json.dumps(result['completed']), flush=True)
    if bool(args.export_rider) != bool(args.export_horse):
        raise ValueError('both rider and horse exports are required for skin roundtrip')
    if args.export_rider:
        result['exported_skinned_roundtrip'] = review.exported_roundtrip(
            {'rider': args.export_rider, 'horse': args.export_horse}, authoring,
            (0, .45, .9, 1.6, 2.2, 2.75, 3.2, 3.8, 4.0))
    for target_name in args.targets or [None]:
        target = OtherBase(review, target_name) if target_name else None
        for target_phase in args.target_phases if target else [0]:
            for mode in args.modes:
                for cut in args.cuts:
                    item = release(review, cut, args.duration, args.hz, mode, args.full, args.weight, args.frequency, target, target_phase)
                    suffix = f'-{target.gait}-phase{target_phase:g}' if target else ''
                    path = output / f'{mode}-{args.weight}-{cut:g}-{args.hz}hz-rate{args.frequency:g}{suffix}.json'
                    path.write_text(json.dumps(item, separators=(',', ':')) + '\n')
                    result['results'].append({k: v for k, v in item.items() if k not in ('samples', 'rows')})
                    print('RELEASE_STUDY', mode, cut, target_name, target_phase, json.dumps(item['summary']), flush=True)
    suffix = '-cross-gait' if args.targets else ''
    if digest(args.scene) != source_hash or digest(authoring) != authoring_hash:
        raise ValueError('source changed during review; discard measurements and rerun on frozen input')
    path = output / (('full' if args.full else 'grip') + f'-review-{args.weight}-{args.hz}hz-rate{args.frequency:g}{suffix}.json')
    path.write_text(json.dumps(result, indent=2) + '\n')


if __name__ == '__main__':
    main()
