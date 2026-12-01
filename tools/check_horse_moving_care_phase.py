"""Measure contact when actual horse gait leads/lags the rider care cursor."""
import argparse
import json
import math
import sys
from pathlib import Path

import bpy

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from check_horse_moving_care import Review, RIDER_MASK, aggregate, digest, measured_failures
from study_horse_moving_care_release import state, apply_release


def pose(review, rider, horse, placement, care=None):
    for actor, source in ((review.horse, horse), (review.rider, rider)):
        actor.animation_data.action = None
        actor.matrix_world = (placement if actor == review.rider else horse['placement']['Horse']).copy()
        for bone in actor.pose.bones:
            bone.matrix_basis = source['basis'][actor.name][bone.name].copy()
        if care:
            for name in RIDER_MASK if actor == review.rider else review.changed_horse:
                if name in actor.pose.bones:
                    actor.pose.bones[name].matrix_basis = care['basis'][actor.name][name].copy()
    bpy.context.view_layer.update()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--gait', default='Canter', choices=('Canter', 'Trot'))
    parser.add_argument('--offsets', type=float, nargs='+', default=[-.025, -.002, 0, .002, .025])
    parser.add_argument('--hz', type=int, default=60)
    parser.add_argument('--release-cut', type=float)
    args = parser.parse_args(sys.argv[sys.argv.index('--')+1:] if '--' in sys.argv else [])
    source = ROOT/'assets/work/horse-moving-care-production'/args.gait
    scene, authoring = source/f'MovingCare_{args.gait}.blend', source/'authoring.json'
    scene_hash, authoring_hash = digest(scene), digest(authoring)
    review = Review(scene, args.gait, authoring)
    report = {'gait': args.gait, 'scene_sha256': scene_hash, 'authoring_sha256': authoring_hash,
              'tool_sha256': digest(Path(__file__)), 'geometry_tool_sha256': digest(ROOT/'tools/check_horse_moving_care.py'),
              'method': 'horse actual baseline is offset in time; rider baseline and both care layers retain reference time; accepted saddle placement follows the offset horse',
              'native_clock_epoch_interpretation_tested': False, 'offsets': {}}
    output = ROOT/'assets/work/horse-moving-care-release/production'/args.gait/'phase'
    output.mkdir(exist_ok=True)
    start, end = review.contact['interval'] if args.release_cut is None else (args.release_cut, args.release_cut+.2)
    for offset in args.offsets:
        rows = []
        for index in range(math.ceil((end-start)*args.hz)+1):
            seconds = min(end, start+index/args.hz)
            review.set_time(seconds, True)
            care = state(review)
            review.set_time(seconds, False)
            rider = state(review)
            wrapper = review.rider.pose.bones['Bip01 NonAccum'].matrix.copy()
            review.set_time(seconds+offset, False)
            horse = state(review)
            shifted_wrapper = review.rider.pose.bones['Bip01 NonAccum'].matrix.copy()
            placement = horse['placement']['Rider'] @ shifted_wrapper @ wrapper.inverted()
            pose(review, rider, horse, placement)
            before = review.capture()
            if args.release_cut is None:
                pose(review, rider, horse, placement, care)
            else:
                ease = max(0, 1-(seconds-start)/.2)
                weight = (1-ease)/(ease*ease+1-ease)
                apply_release(review, care, state(review), weight, False, True)
            rows.append(review.compare(before, seconds))
        summary = aggregate(rows)
        summary['intended_contact'] = aggregate(rows)
        failures = measured_failures(summary, 'phase '+str(offset), contact=args.release_cut is None)
        if args.release_cut is not None:
            failures = [f for f in failures if not f.endswith((': max_protected_world_matrix_error', ': left grip wrist drift'))]
            if summary['max_left_wrist_excursion'] > .05:
                failures.append('left wrist exceeds .05-unit release budget')
        result = {'offset_seconds': offset, 'hz': args.hz, 'summary': summary,
                  'failures': failures, 'release_cut': args.release_cut}
        report['offsets'][str(offset)] = result
        suffix = '' if args.release_cut is None else f'-release{args.release_cut:g}'
        (output/f'poses-offset{offset:g}-{args.hz}hz{suffix}.json').write_text(json.dumps(rows, separators=(',', ':'))+'\n')
        print('PHASE_REVIEW', args.gait, offset, json.dumps(result), flush=True)
    if digest(scene) != scene_hash or digest(authoring) != authoring_hash:
        raise ValueError('source changed during phase review')
    (output/f'phase-review-{args.hz}hz{suffix}.json').write_text(json.dumps(report, indent=2)+'\n')


if __name__ == '__main__':
    main()
