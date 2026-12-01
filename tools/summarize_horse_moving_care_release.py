"""Require the complete, current-input moving-care geometry/release matrix."""
import hashlib
import gzip
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT/'assets/work/horse-moving-care-release'
PRODUCTION = ROOT/'assets/work/horse-moving-care-production'
RATES = (30, 60, 144)
FREQUENCIES = (.5, 1, 2)
CUTS = {.25, .65, 1.1, 1.6, 2.2, 2.75, 1.113, 3.2}


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    result = {'scope': 'independent offline geometry, same-gait native fade model and serialized skin readback',
              'native_playback_tested': False, 'gaits': {},
              'incompatible_base_policy': 'immediate pair detach; the failed cross-gait endpoint bounds do not support a fade',
              'limits': ['one male body/outfit, level ground, phase-aligned straight starts',
                         'no guarantee for unsampled times, other bodies, slopes or native scheduling',
                         'care/base must remain phase- and rate-matched throughout release; competing layers must be absent']}
    for gait in ('Trot', 'Canter'):
        source = PRODUCTION/gait
        expected = {'source_scene_sha256': digest(source/f'MovingCare_{gait}.blend'),
                    'authoring_sha256': digest(source/'authoring.json'),
                    'tool_sha256': digest(ROOT/'tools/study_horse_moving_care_release.py'),
                    'geometry_tool_sha256': digest(ROOT/'tools/check_horse_moving_care.py')}
        reports, completed, releases, readback = [], [], [], None
        for hz in RATES:
            for frequency in FREQUENCIES:
                path = WORK/'production'/gait/f'full-review-native-{hz}hz-rate{frequency:g}.json'
                data = json.loads(path.read_text())
                for key, value in expected.items():
                    if data[key] != value:
                        raise ValueError(f'{path.name}: stale {key}')
                if {row['cut'] for row in data['results']} != CUTS:
                    raise ValueError(f'{path.name}: incomplete cancellation cuts')
                for row in data['results']:
                    if row['hz'] != hz or row['frequency'] != frequency or row['weight'] != 'native' or row['mode'] != 'advancing':
                        raise ValueError(f'{path.name}: unexpected release model')
                    if row['failures']:
                        raise ValueError(f'{gait} {path.name}: {row["failures"]}')
                    releases.append(row['summary'])
                if frequency == 1:
                    item = data['completed']
                    if item['hz'] != hz or item['failures']:
                        raise ValueError(f'{gait} completed {hz}: {item["failures"]}')
                    completed.append(item['summary'])
                if 'exported_skinned_roundtrip' in data:
                    readback = data['exported_skinned_roundtrip']
                    if not readback['passed'] or len(readback['samples']) != 9:
                        raise ValueError(gait+': serialized skin readback failed or incomplete')
                    for kind, stem in (('rider', 'Rider'), ('horse', 'Reins')):
                        if readback['sources'][kind]['sha256'] != digest(source/'exports'/f'{stem}_{gait}.kf'):
                            raise ValueError(gait+': stale serialized export')
                reports.append({'path': path.relative_to(ROOT).as_posix(), 'sha256': digest(path)})
        if readback is None:
            raise ValueError(gait+': missing serialized skin readback')
        phase_path = WORK/'production'/gait/'phase/phase-review-144hz.json'
        phase = json.loads(phase_path.read_text())
        if phase['scene_sha256'] != expected['source_scene_sha256'] or phase['authoring_sha256'] != expected['authoring_sha256']:
            raise ValueError(gait+': stale phase proof')
        if phase['tool_sha256'] != digest(ROOT/'tools/check_horse_moving_care_phase.py'):
            raise ValueError(gait+': stale phase tool')
        if set(phase['offsets']) != {'-0.002', '0.002'} or any(row['failures'] for row in phase['offsets'].values()):
            raise ValueError(gait+': phase proof failed or incomplete')
        result['gaits'][gait] = {
            **expected, 'completed_pose_samples': sum(row['samples'] for row in completed),
            'release_cases': len(releases), 'release_pose_samples': sum(row['samples'] for row in releases),
            'max_completed_left_wrist_excursion': max(row['max_left_wrist_excursion'] for row in completed),
            'max_release_left_wrist_excursion': max(row['max_left_wrist_excursion'] for row in releases),
            'max_release_left_hand_skin_change': max(row['max_left_hand_skin_vertex_change'] for row in releases),
            'max_release_non_grip_matrix_error': max(row['max_non_grip_support_matrix_error'] for row in releases),
            'max_protected_skin_error': max(row['max_protected_skin_vertex_error'] for row in completed+releases),
            'max_hand_penetration': max(row['max_hand_penetration'] for row in completed+releases),
            'max_hand_triangle_intersections': max(row['max_hand_triangle_intersections'] for row in completed+releases),
            'max_arm_penetration': max(row['max_arm_penetration'] for row in completed+releases),
            'max_arm_triangle_intersections': max(row['max_arm_triangle_intersections'] for row in completed+releases),
            'serialized_skin_max_error': readback['max_skin_vertex_error'],
            'phase_proof': {'max_absolute_offset_seconds': .002,
                            'max_contact_gap': max(row['summary']['max_palm_surface_gap'] for row in phase['offsets'].values()),
                            'path': phase_path.relative_to(ROOT).as_posix(), 'sha256': digest(phase_path)},
            'reports': reports}
    archives = []
    for folder in (WORK/'production/Trot', WORK/'production/Canter'):
        for path in folder.rglob('*.json'):
            if not path.name.startswith(('completed-', 'advancing-', 'poses-')):
                continue
            data = path.read_bytes()
            packed = gzip.compress(data, compresslevel=9, mtime=0)
            archive = path.with_suffix('.json.gz')
            archive.write_bytes(packed)
            path.unlink()
        for archive in folder.rglob('*.json.gz'):
            data = gzip.decompress(archive.read_bytes())
            archives.append({'path': archive.relative_to(ROOT).as_posix(),
                             'sha256': digest(archive), 'json_sha256': hashlib.sha256(data).hexdigest(),
                             'json_bytes': len(data), 'archive_bytes': archive.stat().st_size})
    archive_manifest = WORK/'sample-archives.json'
    archive_manifest.write_text(json.dumps(sorted(archives, key=lambda row: row['path']), indent=2)+'\n')
    result['sample_archives'] = {'path': archive_manifest.relative_to(ROOT).as_posix(),
                                'sha256': digest(archive_manifest), 'count': len(archives),
                                'json_bytes': sum(row['json_bytes'] for row in archives),
                                'archive_bytes': sum(row['archive_bytes'] for row in archives)}
    result['passed_geometry_and_same_gait_release'] = True
    (WORK/'production-summary.json').write_text(json.dumps(result, indent=2)+'\n')
    print(json.dumps({gait: {k: v for k, v in item.items() if k != 'reports'} for gait, item in result['gaits'].items()}, indent=2))


if __name__ == '__main__':
    main()
