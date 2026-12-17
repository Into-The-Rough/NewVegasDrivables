"""Offline feature checks using field names/types extracted from the native parser."""
import math
import re

from .assets import Incomplete, inspect_nif, relative_path
from .schema import load_features


def validate_features(documents, pack_id, report, lookup, qualified, form_pattern, declared, references):
    schema = load_features()
    registry, groups, consumed_slots = {}, {}, set()
    for category, document in documents:
        for section in document.parser.sections():
            kind, _, local = section.partition(' ')
            identifier = pack_id + ':' + local
            loc = document.where(section)
            if not qualified(identifier) or kind not in schema['sections']:
                report.error(loc, 'unknown feature section or invalid ID')
                continue
            expected = 'sAnimations' if kind in ('DriverPack', 'Transition') else 'sParts'
            if category != expected:
                report.error(loc, f'{kind} sections belong in {expected} files')
            identity = kind, identifier
            if identity in registry:
                report.error(loc, 'duplicate feature ID')
            values = dict(document.parser[section])
            registry[identity] = values
            fields = schema['sections'][kind]
            for key, rule in fields.items():
                if rule['required'] and key not in values:
                    report.error(loc, 'missing required field ' + key)
            parsed = {}
            for key, value in values.items():
                where = document.where(section, key)
                if key not in fields:
                    report.error(where, 'unknown feature field')
                    continue
                rule, method = fields[key], fields[key]['method']
                try:
                    if not value or 'TODO' in value or any(ord(c) < 32 for c in value):
                        raise ValueError('empty, unfinished or invalid field')
                    if method == 'Ref':
                        if not qualified(value):
                            raise ValueError('expected namespace:local')
                    elif method == 'Prop':
                        match = form_pattern.fullmatch(value)
                        if not match or len(match[2]) != 6 or int(match[2], 16) == 0:
                            raise ValueError('expected Plugin.esp|001234 with six nonzero local hex digits')
                        if match[1].casefold() not in declared:
                            raise ValueError('prop plugin must be listed in sRequiredPlugins')
                        record_type = 'CONT' if kind == 'Bonnet' and values.get('bContainerProp') == '1' else 'MSTT'
                        references.append((match[1].casefold(), int(match[2], 16), 'prop:' + record_type, where))
                    elif method == 'Resource':
                        if key.endswith('Path') and not value.lower().endswith('.kf'):
                            raise ValueError('animation path must end with .kf')
                        relative_path(value.rstrip('/\\') if key == 'sFolder' else value)
                        if len(value.encode()) > 240:
                            raise ValueError('resource path exceeds 240 bytes')
                    elif method == 'Text':
                        if len(value.encode()) > 127:
                            raise ValueError('text exceeds 127 bytes')
                    elif method in ('Integer', 'Boolean'):
                        if not value.isascii() or not value.isdigit():
                            raise ValueError('expected unsigned decimal integer')
                        number = int(value)
                        maximum = 1 if method == 'Boolean' else rule['maximum']
                        if number > maximum:
                            raise ValueError(f'maximum is {maximum}')
                        parsed[key] = number
                    else:
                        numbers = [float(v.strip()) for v in value.split(',')]
                        if len(numbers) != rule.get('count', 1) or not all(math.isfinite(v) and abs(v) <= 3.402823466e38 for v in numbers):
                            raise ValueError('expected finite float32 components of the correct count')
                        if method == 'Positive' and numbers[0] <= 0:
                            raise ValueError('must be positive')
                        parsed[key] = numbers if 'count' in rule else numbers[0]
                except (ValueError, OSError) as exc:
                    report.error(where, str(exc))
            if kind == 'DriverPack':
                folder = values.get('sFolder', '').rstrip('/\\')
                for group in schema['groups']:
                    path_key, time_key = 's' + group + 'Path', 'f' + group + 'Seconds'
                    if (path_key in values) != (time_key in values):
                        report.error(loc, f'{path_key} and {time_key} must be supplied together')
                    if path_key in values:
                        resource = folder + '/' + values[path_key]
                        if len(resource.encode()) > 240:
                            report.error(loc, 'combined animation path exceeds 240 bytes')
                        inspect_clip(resource, None, lookup, report, loc)
            elif kind == 'Transition':
                for action, fallback in (('Mount', 1.65), ('Dismount', .90)):
                    timing = parsed.get('f' + action + 'SeatSeconds', fallback)
                    if timing <= 0 or timing > parsed.get('f' + action + 'Seconds', 0):
                        report.error(loc, 'seat transfer timing must be positive and within clip duration')
                if parsed.get('bRequiresDriverDoor') and not parsed.get('iAuthoredDoors', 0) & 1:
                    report.error(loc, 'transition requires an authored left door')
                for action in ('Mount', 'Dismount'):
                    if 's' + action + 'Path' in values:
                        inspect_clip(values['s' + action + 'Path'], values.get('s' + action + 'Sequence'), lookup, report, loc)
            else:
                group = values.get('sParts', '')
                if not group.startswith(pack_id + ':'):
                    report.error(loc, 'parts records must belong to a group in their own pack')
                siblings = groups.setdefault((kind, group), [])
                siblings.append(values)
                if kind in ('Bonnet', 'Boot', 'SteeringWheel') and len(siblings) > 1:
                    report.error(loc, 'only one ' + {'SteeringWheel': 'steering wheel'}.get(kind, kind.lower()) + ' per parts set')
                slot_key = {'Door': 'iSide', 'Bumper': 'iSlot', 'RearLamp': 'iSlot', 'Glass': 'sShape', 'Gauge': 'sNode'}.get(kind)
                if slot_key:
                    slot = kind, group, values.get(slot_key)
                    if slot in consumed_slots:
                        report.error(loc, 'duplicate slot/shape in parts set')
                    consumed_slots.add(slot)
                if kind == 'Glass':
                    if values.get('sGroup') not in ('primary', 'secondary', 'body'):
                        report.error(loc, 'glass group must be primary, secondary or body')
                    if len(siblings) > 16:
                        report.error(loc, 'glass capacity is 16')
                common = {'Glass': 'bMeshPicking', 'RearLamp': 'bIntactLayers'}.get(kind)
                if common and any(s.get(common, '0') != values.get(common, '0') for s in siblings):
                    report.error(loc, common + ' must match throughout the parts set')
                if kind == 'RearLamp' and values.get('bIntactLayers') == '1':
                    for key in ('sIntactLens', 'sIntactGlow'):
                        if not values.get(key):
                            report.error(loc, key + ' required with bIntactLayers=1')
                if kind == 'SteeringWheel' and parsed.get('fLockDegrees', 0) > 1080:
                    report.error(loc, 'fLockDegrees must not exceed 1080')
                if kind == 'Gauge':
                    if values.get('sReading') not in ('speed', 'rpm', 'fuel', 'condition', 'throttle'):
                        report.error(loc, 'gauge reading must be speed, rpm, fuel, condition or throttle')
                    if 'sUnits' in values and (values['sUnits'] not in ('mph', 'kmh') or values.get('sReading') != 'speed'):
                        report.error(loc, 'sUnits must be mph or kmh and applies to speed gauges only')
                    if values.get('sMotion', 'turn') not in ('turn', 'slide'):
                        report.error(loc, 'gauge motion must be turn or slide')
                    if values.get('sMotion') == 'slide' and not ('fStart' in values and 'fSweep' in values):
                        report.error(loc, 'slide gauges require fStart and fSweep')
                    if len(siblings) > 7:
                        report.error(loc, 'gauge capacity is 7')
                if kind == 'Bumper' and parsed.get('fContactInset', 16) < 0:
                    report.error(loc, 'fContactInset must be nonnegative')
                if 'vMinimum' in parsed and 'vMaximum' in parsed:
                    if any(a > b for a, b in zip(parsed['vMinimum'], parsed['vMaximum'])):
                        report.error(loc, 'bounds maximum precedes minimum')
                matrix = parsed.get('mLooseRotation')
                if matrix:
                    valid = all(abs(sum(matrix[r * 3 + c] * matrix[s * 3 + c] for c in range(3)) - int(r == s)) <= .005 for r in range(3) for s in range(r, 3))
                    determinant = matrix[0] * (matrix[4] * matrix[8] - matrix[5] * matrix[7]) - matrix[1] * (matrix[3] * matrix[8] - matrix[5] * matrix[6]) + matrix[2] * (matrix[3] * matrix[7] - matrix[4] * matrix[6])
                    if not valid or abs(determinant - 1) > .005:
                        report.error(loc, 'loose rotation must be orthonormal with positive determinant')
    for (kind, group), records in groups.items():
        if kind in ('Bumper', 'RearLamp') and not any(record.get('iSlot') == '0' for record in records):
            report.error(group, kind + ' slots must start at zero')
    return registry, {group for _, group in groups}


def inspect_clip(resource, sequence, lookup, report, loc):
    try:
        inspect_nif(lookup('meshes/' + resource), lookup, sequence=sequence, animation=True)
    except Incomplete as exc:
        report.incomplete.append(str(exc))
    except (ValueError, OSError) as exc:
        report.error(loc, str(exc))
