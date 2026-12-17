"""Validate pack audio fields against the production audio parser schema."""
import math
import re
from .assets import Incomplete, relative_path
from .schema import load_audio


def number(value):
    parsed = float(value)
    if not math.isfinite(parsed) or abs(parsed) > 3.402823466e38:
        raise ValueError('expected finite float32')
    return parsed


def wave(path, lookup):
    if '/' in path or len(path) >= 200 or not path.lower().startswith('data\\sound\\') or not path.lower().endswith('.wav'):
        raise ValueError('expected Data\\Sound\\...\\sample.wav, fewer than 200 bytes, backslashes only')
    relative_path(path)
    asset = lookup(path[5:].replace('\\', '/'))
    with asset.open('rb') as stream:
        header = stream.read(12)
    if header[:4] != b'RIFF' or header[8:12] != b'WAVE':
        raise ValueError('sample is not a RIFF WAV file')


def folder(path, lookup):
    if '/' in path or ':' in path or '..' in path or len(path) > 200 or not path.endswith('\\'):
        raise ValueError('impact folder must end with a backslash, contain no traversal, and fit 200 bytes')
    if path.lower().startswith('data\\'):
        resource = path[5:]
    elif path.lower().startswith('fx\\'):
        resource = 'Sound\\' + path
    else:
        raise ValueError('impact folder must start Data\\ or fx\\')
    resource = resource.rstrip('\\').replace('\\', '/')
    asset = lookup(resource)
    if not asset.is_dir():
        raise ValueError('impact resource must be a folder')
    samples = [p for p in asset.iterdir() if p.suffix.lower() == '.wav']
    if not samples:
        raise ValueError('impact folder contains no WAV files')
    for sample in samples:
        wave('Data\\' + resource.replace('/', '\\') + '\\' + sample.name, lookup)


def check_ranges(values):
    checks = [('fPitchMinimum', values['fPitchMinimum'] > 0 and values['fPitchMaximum'] >= values['fPitchMinimum']),
        ('fCrossfadeWidth', 0 < values['fCrossfadeWidth'] <= 1),
        ('fLoadCrossfadeWidth', 0 < values['fLoadCrossfadeWidth'] <= 1),
        ('fShiftMinimumGain', 0 <= values['fShiftMinimumGain'] <= 1),
        ('fShiftAttackFraction', 0 < values['fShiftAttackFraction'] <= 1 and 0 < values['fShiftReleaseFraction'] <= 1 and values['fShiftAttackFraction'] + values['fShiftReleaseFraction'] <= 1),
        ('fShiftRpmGlideStartFraction', 0 <= values['fShiftRpmGlideStartFraction'] <= .5 and .2 <= values['fShiftRpmGlideEndFraction'] <= .85 and values['fShiftRpmGlideEndFraction'] - values['fShiftRpmGlideStartFraction'] >= .2),
        ('fShiftNodeFadeScale', .2 <= values['fShiftNodeFadeScale'] <= .8),
        ('fIdleBoostDb', 0 <= values['fIdleBoostDb'] <= 30 and (values['fIdleBoostDb'] == 0 or 0 < values['fIdleBoostStartRPM'] < values['fIdleBoostEndRPM']))]
    for key, valid in checks:
        if not valid:
            raise ValueError(key + ' violates the runtime audio range')
    rise, start, end = (values[k] for k in ('fPitchRise', 'fPitchRiseStartRPM', 'fPitchRiseEndRPM'))
    if not 0 <= rise <= .5 or min(start, end) < 0 or (rise and start >= end):
        raise ValueError('fPitchRise needs an ordered RPM range and a rise between 0 and 0.5')
    mapping = [values[k] for k in ('fSourceIdleRPM', 'fSourceRedlineRPM', 'fPhysicalIdleRPM', 'fPhysicalRedlineRPM')]
    lift = values['fMidrangeLift']
    if not 0 <= lift <= .2 or (lift and not all(v > 0 for v in mapping)):
        raise ValueError('fMidrangeLift requires an RPM map and a value between 0 and 0.2')
    if any(v > 0 for v in mapping) and not (0 < mapping[0] < mapping[1] and 0 < mapping[2] < mapping[3]):
        raise ValueError('RPM mapping requires complete, ordered source and physical ranges')


def validate_audio(documents, pack_id, qualified, lookup, report):
    schema = load_audio()
    profiles, impacts, seen = set(), set(), set()
    for document in documents:
        for section in document.parser.sections():
            kind, _, local = section.partition(' ')
            values = dict(document.parser[section])
            location = document.where(section)
            if (kind, local) in seen:
                report.error(location, 'duplicate audio section across files')
            seen.add((kind, local))
            try:
                if kind == 'ImpactBank':
                    local, separator, cls = local.rpartition('.')
                    identifier = pack_id + ':' + local
                    if not separator or cls.lower() not in schema['classes'] or not qualified(identifier):
                        raise ValueError('expected [ImpactBank local-id.class-name]')
                    impacts.add(identifier)
                    for key, value in values.items():
                        if key == 'fGainDb':
                            if not -60 <= number(value) <= 20:
                                raise ValueError('fGainDb must be between -60 and 20')
                        elif key in ('sTapFolder', 'sHitFolder', 'sBreakFolder'):
                            folder(value, lookup)
                        else:
                            raise ValueError('unknown impact-bank key ' + key)
                    continue
                identifier = pack_id + ':' + local
                if kind != 'AudioProfile' or not qualified(identifier):
                    raise ValueError('expected [AudioProfile local-id] or [ImpactBank local-id.class]')
                profiles.add(identifier)
                used, counts = set(), {}
                for group in schema['banks'] + schema['shots']:
                    count_key = group + '.count'
                    used.add(count_key)
                    count_text = values.get(count_key, '0')
                    if not count_text.isascii() or not count_text.isdigit() or int(count_text) > 32:
                        raise ValueError(count_key + ' must be between 0 and 32')
                    counts[group] = int(count_text)
                    previous = 0
                    for i in range(counts[group]):
                        key = group + '.' + str(i)
                        used.add(key)
                        if key not in values:
                            raise ValueError('missing audio node ' + key)
                        parts = [part.strip() for part in values[key].split('|')]
                        if group in schema['banks']:
                            if not 2 <= len(parts) <= 3:
                                raise ValueError(key + ' requires rpm|path[|gain]')
                            rpm = number(parts[0])
                            if rpm <= previous:
                                raise ValueError(key + ' RPM must be positive and strictly increasing')
                            previous = rpm
                            wave(parts[1], lookup)
                            if len(parts) == 3 and number(parts[2]) < 0:
                                raise ValueError(key + ' gain must be nonnegative')
                        else:
                            if not 1 <= len(parts) <= 3:
                                raise ValueError(key + ' requires path[|gain[|weight]]')
                            wave(parts[0], lookup)
                            if len(parts) >= 2 and number(parts[1]) < 0:
                                raise ValueError(key + ' gain must be nonnegative')
                            if len(parts) == 3 and number(parts[2]) <= 0:
                                raise ValueError(key + ' weight must be positive')
                if not counts['engine.on'] and not counts['engine.off']:
                    raise ValueError('audio profile requires at least one engine bank')
                numbers = dict(schema['defaults'])
                for key, value in values.items():
                    if key in used:
                        continue
                    if key in numbers:
                        numbers[key] = number(value)
                    elif key in ('sSample.idle', 'sSample.start', 'sSample.shutdown'):
                        wave(value, lookup)
                    elif key in schema['settings']:
                        enums = {'sNodeBlend': ('switch', 'crossfade'), 'sCrossfadeCurve': ('linear', 'equal-power'), 'sLoadCrossfadeCurve': ('linear', 'equal-power'), 'sMissingOffLoadFallback': ('use-on-load', 'omit')}
                        if key in enums and value.lower() not in enums[key]:
                            raise ValueError('invalid ' + key)
                    else:
                        raise ValueError('unknown field or extra node ' + key)
                check_ranges(numbers)
                fraction = numbers['fNodeSwitchFraction']
                if fraction and (values.get('sNodeBlend', '').lower() != 'switch' or not .5 < fraction < 1):
                    raise ValueError('fNodeSwitchFraction requires switch mode and a value above 0.5 and below 1')
            except Incomplete as exc:
                report.incomplete.append(f'{location}: {exc}')
            except (ValueError, OSError) as exc:
                report.error(location, str(exc))
    return profiles, impacts
