"""Export the offline contact study without changing installed horse assets."""
import argparse
import hashlib
import io
import json
import math
from pathlib import Path

from pyffi.formats.nif import NifFormat as N

from build_horse_mounted_pat import rotation_at, translation_at
from expand_horse_motion_imports import expand
from finalize_pogo_rider_kf import copy_link
from validate_hap_rider_kf import load_nif

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'assets/work/horse-affinity'
TEMPLATES = {
    'horse': ROOT / 'mod/meshes/drivables/hap_horse/life/horse_Idle_Neutral.kf',
    'player': ROOT / 'mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvHorse_Pet.kf',
}
FILENAMES = {'horse': 'NuzzleHorse_L.kf', 'player': 'SpecialIdle_DrvHorse_Nuzzle_L.kf'}
HORSE_MASK = {'Bip01 Neck', 'Bip01 Neck1', 'Bip01 Neck2', 'Bip01 Head',
              'Bip01 Ear L', 'Bip01 Ear R'}
SUPPORTS = {'Bip01 NonAccum', 'Bip01 Pelvis'} | {
    f'Bip01 {side} {part}' for side in ('L', 'R') for part in ('Thigh', 'Calf', 'Foot', 'Toe0')}
DURATION = 4.0
POSITION_TOLERANCE = 0.002
ROTATION_TOLERANCE = 0.1
SCALE_TOLERANCE = 0.00001


def require(condition, message):
    if not condition:
        raise ValueError(message)


def finite(values, count, label):
    require(isinstance(values, (list, tuple)) and len(values) == count, label + ': wrong component count')
    require(all(isinstance(v, (int, float)) and math.isfinite(v) and abs(v) < 1e20
                for v in values), label + ': invalid component')
    return list(values)


def normalized(values):
    values = finite(values, 4, 'quaternion')
    length = math.sqrt(sum(v * v for v in values))
    require(abs(length - 1) < 0.001, f'non-unit authored quaternion: {length}')
    return [v / length for v in values]


def angle(a, b):
    dot = abs(sum(x * y for x, y in zip(normalized(a), normalized(b))))
    return math.degrees(2 * math.acos(min(1, dot)))


def rotation(interpolator, time=0):
    x, y, z, w = rotation_at(interpolator, time).as_quat()
    return [float(w), float(x), float(y), float(z)]


def scale(interpolator):
    track = interpolator.data
    if track and track.scales.num_keys:
        keys = list(track.scales.keys)
        require(all(abs(key.value - keys[0].value) < SCALE_TOLERANCE for key in keys),
                'template contains animated scale')
        return float(keys[0].value)
    return float(interpolator.scale)


def validate_container(data):
    require((data.version, data.user_version, data.user_version_2) == (0x14020007, 11, 34),
            'expected Fallout New Vegas KF version 20.2.0.7/11/34')
    require(len(data.roots) == 1 and isinstance(data.roots[0], N.NiControllerSequence),
            'expected one native controller sequence')
    seq = data.roots[0]
    require(seq.target_name == b'Bip01', 'unexpected controller target')
    names = [link.get_node_name().decode() for link in seq.controlled_blocks]
    require(len(names) == len(set(names)), 'duplicate controlled bone')
    for link in seq.controlled_blocks:
        require(isinstance(link.interpolator, N.NiTransformInterpolator),
                f'unsupported interpolator: {link.get_node_name()}')
        require(link.controller_type == b'NiTransformController', 'unexpected controller type')
    return seq


def validate_input(document):
    samples = document['samples']
    require(len(samples) >= 3, 'contact study needs sampled entry, contact and release')
    times = [row['time'] for row in samples]
    require(all(isinstance(t, (int, float)) and math.isfinite(t) for t in times), 'invalid sample time')
    require(abs(times[0]) < 1e-8 and abs(times[-1] - DURATION) < 1e-8, 'contact must cover 0..4 seconds')
    require(all(b > a for a, b in zip(times, times[1:])), 'sample times must strictly increase')
    for actor in TEMPLATES:
        mask = document[actor + '_mask']
        require(len(mask) == len(set(mask)) and mask, actor + ': empty or duplicate mask')
        for row in samples:
            require(set(mask) <= set(row[actor]), actor + ': missing authored track')
            for name in mask:
                pose = row[actor][name]
                normalized(pose['q'])
                finite(pose['p'], 3, name + ' translation')
                finite(pose['s'], 3, name + ' scale')
        if 'Bip01' in samples[0][actor]:
            root = samples[0][actor]['Bip01']
            for row in samples:
                current = row[actor]['Bip01']
                require(math.dist(current['p'], root['p']) < POSITION_TOLERANCE
                        and angle(current['q'], root['q']) < ROTATION_TOLERANCE
                        and max(abs(a - b) for a, b in zip(current['s'], root['s'])) < SCALE_TOLERANCE,
                        actor + ': authoring root moves outside the exported mask')
    require(set(document['horse_mask']) == HORSE_MASK, 'horse mask must contain only six neck/head/ear bones')
    return samples


def build_actor(actor, document, samples):
    source = TEMPLATES[actor]
    data = load_nif(source)
    seq = validate_container(data)
    original = {link.get_node_name().decode(): link for link in seq.controlled_blocks}
    mask = document[actor + '_mask']
    require(set(mask) <= set(original), actor + ': mask contains non-template tracks')
    if actor == 'player':
        require(set(mask) == set(original), 'player mask must preserve the accepted full standing idle ownership')
    selected = [link for link in seq.controlled_blocks if link.get_node_name().decode() in mask]
    seq.num_controlled_blocks = len(selected)
    seq.controlled_blocks.update_size()
    report = {'template': source.relative_to(ROOT).as_posix(),
              'template_sha256': hashlib.sha256(source.read_bytes()).hexdigest(),
              'tracks': [], 'samples': len(samples), 'duration': DURATION,
              'max_translation_error': 0.0, 'max_scale_error': 0.0,
              'max_support_rotation_error_degrees': 0.0,
              'max_endpoint_rotation_error_degrees': 0.0, 'max_angular_speed_degrees_s': 0.0}
    for destination, source_link in zip(seq.controlled_blocks, selected):
        copy_link(destination, source_link)
        name = destination.get_node_name().decode()
        ip = destination.interpolator
        expected_p = list(map(float, translation_at(ip, 0)))
        expected_q, expected_s = rotation(ip), scale(ip)
        finite(expected_p, 3, name + ' template translation')
        require(math.isfinite(expected_s) and abs(expected_s - 1) < SCALE_TOLERANCE,
                name + ': invalid template scale')
        if ip.data and ip.data.translations.num_keys:
            require(all(math.dist(key.value.as_list(), expected_p) < POSITION_TOLERANCE
                        for key in ip.data.translations.keys), name + ': animated template translation')
        quaternions = []
        for row in samples:
            pose = row[actor][name]
            p_error = math.dist(pose['p'], expected_p)
            s_error = max(abs(value - expected_s) for value in pose['s'])
            report['max_translation_error'] = max(report['max_translation_error'], p_error)
            report['max_scale_error'] = max(report['max_scale_error'], s_error)
            require(p_error < POSITION_TOLERANCE, f'{actor} {name}: translation changed by {p_error:.6f}')
            require(s_error < SCALE_TOLERANCE, f'{actor} {name}: scale changed by {s_error:.8f}')
            q = normalized(pose['q'])
            if quaternions and sum(a * b for a, b in zip(quaternions[-1], q)) < 0:
                q = [-value for value in q]
            quaternions.append(q)
            if actor == 'player' and name in SUPPORTS:
                error = angle(q, expected_q)
                report['max_support_rotation_error_degrees'] = max(report['max_support_rotation_error_degrees'], error)
                require(error < ROTATION_TOLERANCE, f'{name}: standing support changed by {error:.6f} degrees')
        endpoint_error = angle(quaternions[0], quaternions[-1])
        report['max_endpoint_rotation_error_degrees'] = max(report['max_endpoint_rotation_error_degrees'], endpoint_error)
        require(endpoint_error < ROTATION_TOLERANCE, f'{name}: contact does not return to its starting pose')
        for index in range(1, len(samples)):
            speed = angle(quaternions[index - 1], quaternions[index]) / (samples[index]['time'] - samples[index - 1]['time'])
            report['max_angular_speed_degrees_s'] = max(report['max_angular_speed_degrees_s'], speed)
        track = N.NiTransformData()
        track.rotation_type = N.KeyType.LINEARKEY
        track.num_rotation_keys = len(samples)
        track.quaternion_keys.update_size()
        for key, row, q in zip(track.quaternion_keys, samples, quaternions):
            key.time = row['time']
            key.value.w, key.value.x, key.value.y, key.value.z = q
        ip.data = track
        #pet's standing height is keyed on nonaccum; preserve its evaluated value.
        ip.translation.x, ip.translation.y, ip.translation.z = expected_p
        ip.rotation.w, ip.rotation.x, ip.rotation.y, ip.rotation.z = quaternions[0]
        ip.scale = expected_s
        destination.priority = 98 if actor == 'horse' else 90
        report['tracks'].append(name)
    seq.name = (b'DrvHorseAffinity_Nuzzle_L' if actor == 'horse' else b'SpecialIdle_DrvHorse_Nuzzle_L')
    seq.start_time, seq.stop_time, seq.frequency, seq.weight = 0, DURATION, 1, 1
    seq.cycle_type = N.CycleType.CYCLECLAMP
    seq.text_keys = N.NiTextKeyExtraData()
    keys = () if actor == 'horse' else ((0, b'start'), (0, b'blendin: 0.25'),
                                      (3.75, b'blendout: 0.25'), (DURATION, b'end'))
    seq.text_keys.num_text_keys = len(keys)
    seq.text_keys.text_keys.update_size()
    for key, (time, value) in zip(seq.text_keys.text_keys, keys):
        key.time, key.value = time, value
    buffer = io.BytesIO()
    data.write(buffer)
    return buffer.getvalue(), report


def validate_export(blob, actor, document, samples):
    data = N.Data()
    stream = io.BytesIO(blob)
    data.inspect(stream)
    stream.seek(0)
    data.read(stream)
    seq = validate_container(data)
    template = validate_container(load_nif(TEMPLATES[actor]))
    originals = {link.get_node_name().decode(): link.interpolator for link in template.controlled_blocks}
    require(seq.start_time == 0 and seq.stop_time == DURATION and seq.frequency == 1,
            'exported clip timing changed')
    require(seq.cycle_type == N.CycleType.CYCLECLAMP, 'contact must clamp')
    require({link.get_node_name().decode() for link in seq.controlled_blocks} == set(document[actor + '_mask']),
            'exported ownership mask changed')
    expected_keys = [] if actor == 'horse' else [(0, b'start'), (0, b'blendin: 0.25'),
                                                (3.75, b'blendout: 0.25'), (DURATION, b'end')]
    require([(key.time, key.value) for key in seq.text_keys.text_keys] == expected_keys,
            'exported text-key contract changed')
    maximum = 0.0
    for link in seq.controlled_blocks:
        name = link.get_node_name().decode()
        support_rotation = rotation(originals[name]) if actor == 'player' and name in SUPPORTS else None
        require(link.priority == (98 if actor == 'horse' else 90), name + ': priority changed')
        require(math.dist(link.interpolator.translation.as_list(), translation_at(originals[name], 0)) < 1e-6,
                name + ': serialized translation differs from template')
        require(abs(link.interpolator.scale - scale(originals[name])) < 1e-7,
                name + ': serialized scale differs from template')
        track = link.interpolator.data
        require(track.rotation_type == N.KeyType.LINEARKEY and track.num_rotation_keys == len(samples),
                name + ': missing exported quaternion samples')
        require(track.translations.num_keys == 0 and track.scales.num_keys == 0,
                name + ': contact must not animate translation or scale')
        previous = None
        previous_time = -1.0
        for key, row in zip(track.quaternion_keys, samples):
            q = [key.value.w, key.value.x, key.value.y, key.value.z]
            normalized(q)
            require(abs(sum(value * value for value in q) - 1) < 1e-6,
                    name + ': exported quaternion is not unit length')
            require(abs(key.time - row['time']) < 1e-6, name + ': sample time changed')
            require(key.time > previous_time, name + ': serialized sample times collide')
            require(previous is None or sum(a * b for a, b in zip(previous, q)) >= 0,
                    name + ': quaternion hemisphere discontinuity')
            maximum = max(maximum, angle(q, row[actor][name]['q']))
            if support_rotation is not None:
                require(angle(q, support_rotation) < ROTATION_TOLERANCE,
                        name + ': serialized standing support differs from template')
            previous = q
            previous_time = key.time
    require(maximum < 0.001, 'serialized KF differs from authored rotations')
    return {'max_serialized_rotation_error_degrees': maximum}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--input', type=Path, default=WORK / 'contact-authoring.json')
    args = parser.parse_args()
    document = json.loads(args.input.read_text())
    samples = validate_input(document)
    built = {actor: build_actor(actor, document, samples) for actor in TEMPLATES}
    for actor, (blob, entry) in built.items():
        entry.update(validate_export(blob, actor, document, samples))
    output = WORK / 'exports'
    output.mkdir(parents=True, exist_ok=True)
    report = {'input': args.input.resolve().relative_to(ROOT).as_posix(),
              'input_sha256': hashlib.sha256(args.input.read_bytes()).hexdigest(),
              'coordinate_convention': 'native parent-local game units; quaternion wxyz',
              'scope': 'offline package A only; no native playback approval', 'clips': {}}
    for actor, (blob, entry) in built.items():
        path = output / FILENAMES[actor]
        path.write_bytes(blob)
        entry['path'] = path.relative_to(ROOT).as_posix()
        entry['sha256'] = hashlib.sha256(blob).hexdigest()
        expand(path)
        entry['expanded_import'] = ('build/horse-motion-implementation/imports/' + entry['sha256'] + '.kf')
        report['clips'][actor] = entry
    (output / 'export-report.json').write_text(json.dumps(report, indent=2) + '\n')
    print('Exported and validated the isolated four-second contact pair; Blender readback remains required.')


if __name__ == '__main__':
    main()
