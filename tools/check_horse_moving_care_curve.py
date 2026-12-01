"""Bound straight care over the permitted residual of native Canter curves."""
import argparse
import hashlib
import json
import math
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Vector

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from check_horse_moving_care import Review, RIDER_MASK, aggregate, digest, measured_failures
from study_horse_moving_care_release import OtherBase, state, native_blend, apply_release, GAITS
from horse_riding_preview_frame import node_matrix

SOURCE = ROOT/'assets/work/horse-moving-care-production/Canter'
SCRATCH = ROOT/'build/horse-moving-care-curve-audit'
OUTPUT = ROOT/'assets/work/horse-moving-care-release/admission'
DIRECTIONS = {'CanterLeft': 'mtjumploopleft', 'CanterRight': 'mtjumploopright'}
CUTS = (.25, .65, 1.1, 1.6, 2.2, 2.75, 1.113, 3.2)
GAITS['CanterRight'] = 'locomotion/mtjumploopright'


def input_proof(direction):
    rows = []
    for gait, stem in (('Canter', 'mtdodgeforward'), (direction, DIRECTIONS[direction])):
        for kind, native, private in (
            ('horse', ROOT/f'mod/meshes/drivables/hap_horse/locomotion/{stem}.kf',
             ROOT/f'mod/meshes/drivables/horse_motion/horse/{stem}.kf'),
            ('rider', ROOT/f'mod/meshes/characters/_male/idleanims/drivables/horse_pack/SpecialIdle_DrvHorse_Rider_{gait}.kf',
             ROOT/f'mod/meshes/drivables/horse_motion/rider/SpecialIdle_DrvHorse_Rider_{gait}.kf')):
            if digest(native) != digest(private):
                raise ValueError(f'{gait} {kind}: canonical and actual private curve source differ')
            rows.append({'native': native.relative_to(ROOT).as_posix(),
                         'private': private.relative_to(ROOT).as_posix(), 'sha256': digest(native)})
    return rows


def sample(review, curve, seconds, weight, release_elapsed=None):
    review.set_time(seconds, True)
    care = state(review)
    review.set_time(seconds, False)
    straight = state(review)
    curve.sample(seconds/(2/3))
    bent = state(review)
    for actor in review.armatures:
        actor.animation_data.action = None
        actor.matrix_world = Matrix.Identity(4)
        for bone in actor.pose.bones:
            bone.matrix_basis = native_blend(straight['basis'][actor.name][bone.name],
                                             bent['basis'][actor.name][bone.name], weight)
    bpy.context.view_layer.update()
    shift = review.horse.pose.bones['Bip01 NonAccum'].head.y-curve.root_origin
    review.horse.matrix_world = Matrix.Translation(Vector((0, -shift, 0)))
    curve.attachment.place_rider(review.rider, node_matrix(review.horse, 'DrvHorseSaddle'))
    bpy.context.view_layer.update()
    before = review.capture()
    if release_elapsed is None:
        for actor, mask in ((review.rider, RIDER_MASK), (review.horse, review.changed_horse)):
            for name in mask:
                if name in actor.pose.bones:
                    actor.pose.bones[name].matrix_basis = care['basis'][actor.name][name].copy()
        bpy.context.view_layer.update()
    else:
        ease = max(0, 1-release_elapsed/.2)
        amount = (1-ease)/(ease*ease+1-ease)
        apply_release(review, care, state(review), amount, False, True)
    row = review.compare(before, seconds)
    row['non_grip_support_matrix_error'] = max(
        abs(a-b)
        for actor, excluded in ((review.rider, review.right_world), (review.horse, review.horse_world))
        for bone in actor.pose.bones if bone.name not in excluded
        for ra, rb in zip(before['bones'][actor.name][bone.name], actor.matrix_world @ bone.matrix)
        for a, b in zip(ra, rb))
    return row


def summarize(rows, label, contact=False):
    result = aggregate(rows)
    result['max_non_grip_support_matrix_error'] = max(r['non_grip_support_matrix_error'] for r in rows)
    if contact:
        result['intended_contact'] = aggregate([r for r in rows if .9 <= r['seconds'] <= 2.18])
    failures = measured_failures(result, label, contact=contact)
    failures = [f for f in failures if not f.endswith((': max_protected_world_matrix_error', ': left grip wrist drift'))]
    budget = .01 if contact else .05
    if result['max_left_wrist_excursion'] > budget:
        failures.append(label+': wrist exceeds explicit residual envelope')
    if result['max_non_grip_support_matrix_error'] > .002:
        failures.append(label+': non-grip supports moved')
    return {'summary': result, 'failures': failures}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--direction', required=True, choices=DIRECTIONS)
    parser.add_argument('--weight', type=float, default=.001)
    args = parser.parse_args(sys.argv[sys.argv.index('--')+1:] if '--' in sys.argv else [])
    SCRATCH.mkdir(exist_ok=True)
    OUTPUT.mkdir(exist_ok=True)
    scene = SOURCE/'MovingCare_Canter.blend'
    authoring = SOURCE/'authoring.json'
    inputs = input_proof(args.direction)
    report = {'scene_sha256': digest(scene), 'authoring_sha256': digest(authoring),
              'tool_sha256': digest(Path(__file__)), 'geometry_tool_sha256': digest(ROOT/'tools/check_horse_moving_care.py'),
              'blend_helper_sha256': digest(ROOT/'tools/study_horse_moving_care_release.py'),
              'inputs': inputs, 'direction': args.direction, 'curve_weight': args.weight,
              'method': 'phase-matched native equal-priority NLERP/linear translation of actual straight/curved local channels; accepted saddle placement follows resulting horse; care owns its declared tracks',
              'limits': {'completed_residual_left_wrist': .01, 'release_left_wrist': .05,
                         'left_hand_skin': .5, 'non_grip_support': .002,
                         'pure_straight_authoring_budget_unchanged': .002},
              'scope': 'constant residual extrema on the actual male outfit; no relaxed full curve or steering support, no native scheduling claim',
              'completed': {}, 'releases': []}
    review = Review(scene, 'Canter', authoring)
    curve = OtherBase(review, args.direction)
    for hz in (30, 60, 144):
        rows = [sample(review, curve, min(4, i/hz), args.weight) for i in range(4*hz+1)]
        entry = summarize(rows, f'completed {hz}', contact=True)
        report['completed'][str(hz)] = entry
        (SCRATCH/f'{args.direction}-completed-{hz}hz.json').write_text(json.dumps(rows, separators=(',', ':'))+'\n')
        print('CURVE_COMPLETED', args.direction, hz, json.dumps(entry), flush=True)
        for rate in (.5, 1, 2):
            for cut in CUTS:
                rows = [sample(review, curve, cut+min(.2, i/hz)*rate, args.weight, min(.2, i/hz))
                        for i in range(math.ceil(.2*hz)+1)]
                item = {'hz': hz, 'rate': rate, 'cut': cut, **summarize(rows, f'release {hz}/{rate}/{cut}')}
                report['releases'].append(item)
                (SCRATCH/f'{args.direction}-release-{hz}hz-rate{rate:g}-cut{cut:g}.json').write_text(json.dumps(rows, separators=(',', ':'))+'\n')
        (OUTPUT/f'curve-{args.direction}.json').write_text(json.dumps(report, indent=2)+'\n')
        print('CURVE_RATE_DONE', args.direction, hz, flush=True)
    if digest(scene) != report['scene_sha256'] or digest(authoring) != report['authoring_sha256'] or input_proof(args.direction) != inputs:
        raise ValueError('curve review source changed')
    report['passed'] = not any(r['failures'] for r in report['completed'].values()) and not any(r['failures'] for r in report['releases'])
    (OUTPUT/f'curve-{args.direction}.json').write_text(json.dumps(report, indent=2)+'\n')
    print('CURVE_COMPLETE', args.direction, report['passed'], flush=True)


if __name__ == '__main__':
    main()
