"""Keep the current residual-curve proof compact and source-bound."""
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT/'assets/work/horse-moving-care-release/admission'
SCRATCH = ROOT/'build/horse-moving-care-curve-audit'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    result = {'scope': 'straight-care admission over at most .001 residual Canter curve weight',
              'native_playback_tested': False, 'curve_weight_cap_unchanged': .001,
              'pure_straight_authoring_gate_unchanged': .002,
              'residual_completed_wrist_budget': .01, 'release_wrist_budget_unchanged': .05,
              'left_hand_skin_budget_unchanged': .5, 'non_grip_support_budget_unchanged': .002,
              'checker': 'tools/check_horse_moving_care_curve.py',
              'checker_sha256': digest(ROOT/'tools/check_horse_moving_care_curve.py'), 'directions': {}}
    for direction in ('CanterLeft', 'CanterRight'):
        path = OUTPUT/f'curve-{direction}.json'
        if not path.exists():
            path = SCRATCH/f'curve-{direction}-final.json'
        source = json.loads(path.read_text())
        expected = {'scene_sha256': ROOT/'assets/work/horse-moving-care-production/Canter/MovingCare_Canter.blend',
                    'authoring_sha256': ROOT/'assets/work/horse-moving-care-production/Canter/authoring.json',
                    'tool_sha256': ROOT/'tools/check_horse_moving_care_curve.py',
                    'geometry_tool_sha256': ROOT/'tools/check_horse_moving_care.py',
                    'blend_helper_sha256': ROOT/'tools/study_horse_moving_care_release.py'}
        for key, file in expected.items():
            if source[key] != digest(file):
                raise ValueError(direction+': stale '+key)
        for pair in source['inputs']:
            if digest(ROOT/pair['native']) != pair['sha256'] or digest(ROOT/pair['private']) != pair['sha256']:
                raise ValueError(direction+': native/private source changed')
        if not source.get('passed') or source['curve_weight'] != .001 or set(source['completed']) != {'30', '60', '144'}:
            raise ValueError(direction+': incomplete or failed full-gesture proof')
        if len(source['releases']) != 72 or any(row['failures'] for row in source['releases']):
            raise ValueError(direction+': incomplete or failed release proof')
        completed = [row['summary'] for row in source['completed'].values()]
        releases = [row['summary'] for row in source['releases']]
        all_rows = completed+releases
        result['directions'][direction] = {
            'source_scene_sha256': source['scene_sha256'], 'authoring_sha256': source['authoring_sha256'],
            'input_identity': source['inputs'], 'method': source['method'],
            'completed_pose_samples': sum(row['samples'] for row in completed),
            'release_cases': len(releases), 'release_pose_samples': sum(row['samples'] for row in releases),
            'sample_rates': [30, 60, 144], 'release_frequencies': [.5, 1, 2],
            'release_cuts': [.25, .65, 1.1, 1.6, 2.2, 2.75, 1.113, 3.2],
            'max_completed_left_wrist': max(row['max_left_wrist_excursion'] for row in completed),
            'max_release_left_wrist': max(row['max_left_wrist_excursion'] for row in releases),
            'max_left_hand_skin': max(row['max_left_hand_skin_vertex_change'] for row in all_rows),
            'max_non_grip_matrix_error': max(row['max_non_grip_support_matrix_error'] for row in all_rows),
            'max_protected_skin_error': max(row['max_protected_skin_vertex_error'] for row in all_rows),
            'max_contact_palm_gap': max(row['intended_contact']['max_palm_surface_gap'] for row in completed),
            'max_hand_penetration': max(row['max_hand_penetration'] for row in all_rows),
            'max_hand_triangle_intersections': max(row['max_hand_triangle_intersections'] for row in all_rows),
            'max_arm_penetration': max(row['max_arm_penetration'] for row in all_rows),
            'max_arm_triangle_intersections': max(row['max_arm_triangle_intersections'] for row in all_rows),
            'max_new_rein_penetration': max(v['max_new_penetration'] for row in all_rows for v in row['rein_body'].values()),
            'max_new_rein_triangle_intersections': max(v['max_new_triangle_intersections'] for row in all_rows for v in row['rein_body'].values())}
        scratch = SCRATCH/f'curve-{direction}-final.json'
        if path != scratch:
            scratch.write_bytes(path.read_bytes())
            path.unlink()
    result['passed'] = True
    result['limitations'] = ['one actual male outfit and phase-matched straight/curve sources',
                             'constant signed curve extrema, not permission for larger curves or changed gait',
                             'native scheduling and combined phase-offset/residual effects are separate concerns',
                             'discrete samples do not exclude every between-sample collision']
    (OUTPUT/'curve-review.json').write_text(json.dumps(result, indent=2)+'\n')
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()
