"""Extract accepted scalar names from the runtime parser for portable author kits."""
import hashlib
import json
import re
from pathlib import Path

HERE = Path(__file__).resolve().parent
SOURCE = HERE.parents[1] / 'drivables' / 'ConfigKeys.cpp'
SNAPSHOT = HERE / 'vehicle_schema.json'


def extract(source):
    text = source.read_text(encoding='utf-8')
    body = text.split('bool ApplyKey(', 1)[1].split('bool ParseConfigUInt(', 1)[0]
    #remove global-only blocks before extracting names
    while match := re.search(r'if\s*\(!vehicleSection\b', body):
        start = body.index('{', match.start())
        depth, end = 1, start + 1
        while depth:
            depth += (body[end] == '{') - (body[end] == '}')
            end += 1
        body = body[:match.start()] + body[end:]
    names = set(re.findall(r'key\s*==\s*"([A-Za-z0-9]+)"', body))
    for number in ('', '1', '2', '3'):
        for creature in ('', 'Creature'):
            for prefix, suffix in [('s', 'IdleID'), ('s', 'Skeleton')] + [
                ('f', suffix) for suffix in ('SideOffset', 'CapsuleSideOffset', 'FwdOffset', 'ZOffset', 'YawOffset')
            ]:
                names.add(prefix + 'Passenger' + number + creature + suffix)
    policy = source.with_name('VehicleAddonPolicy.h').read_text(encoding='utf-8')
    names -= set(re.findall(r'\{\s*"([^"]+)",\s*&Config::', policy))
    names = {name for name in names if not name.startswith('iKey')}
    profiles = source.with_name('VehicleAddonProfiles.cpp').read_text(encoding='utf-8')
    measured = re.findall(r'"([^"]+)"', profiles.split('kMeasured[] = {', 1)[1].split('};', 1)[0])
    header = source.with_name('Config.h').read_text(encoding='utf-8')
    capacities = dict((name, int(size)) for name, size in re.findall(r'char\s+(\w+)\[(\d+)\]', header))
    text_limits = {key: capacities[name] - 1 for key, name in [('sPrompt', 'promptText'), ('sClass', 'rideClass'), ('sTagline', 'tagline'), ('sHudStyle', 'hudStyle')]}
    return {'text_limits': text_limits, 'required': measured, 'policy_sha256': hashlib.sha256(policy.encode()).hexdigest(),
            'profiles_sha256': hashlib.sha256(profiles.encode()).hexdigest(),
            'source': 'drivables/ConfigKeys.cpp', 'sha256': hashlib.sha256(text.encode()).hexdigest(),
            'keys': sorted(names)}


def load():
    return extract(SOURCE) if SOURCE.is_file() else json.loads(SNAPSHOT.read_text(encoding='utf-8'))


if __name__ == '__main__':
    SNAPSHOT.write_text(json.dumps(extract(SOURCE), indent=2) + '\n', encoding='utf-8')

FEATURE_SOURCE = SOURCE.with_name('VehicleFeatureDefinitions.cpp')
FEATURE_SNAPSHOT = HERE / 'feature_schema.json'


def extract_features(source):
    text = source.read_text(encoding='utf-8')
    groups_text = text.split('kGroups[] = {', 1)[1].split('};', 1)[0]
    groups = re.findall(r'"([A-Za-z]+)"', groups_text)
    definitions = {}
    for match in re.finditer(r'(?:if|else if) \(section.kind == "(\w+)"\) \{', text):
        start = match.end()
        depth, end = 1, start
        while depth:
            depth += (text[end] == '{') - (text[end] == '}')
            end += 1
        block = text[start:end].replace('std::numeric_limits<unsigned>::max()', '4294967295').replace('(std::numeric_limits<unsigned>::max)()', '4294967295')
        kind = match[1]
        fields = {}
        for call in re.finditer(r'r\.(Text|Resource|ClipPath|Ref|Number|Positive|Integer|Boolean|Values<(\d+)>)\("([^"]+)"([^)]*)\)', block):
            method, count, key, rest = call.groups()
            args = [v.strip() for v in rest.lstrip(',').split(',') if v.strip()]
            required = not (method == 'Boolean' or (args and args[-1] == 'false'))
            field = {'method': 'Resource' if method == 'ClipPath' else method, 'required': required}
            if count:
                field['count'] = int(count)
            if method == 'Integer':
                field['maximum'] = int(args[0]) if args and args[0].isdigit() else 0xFFFFFFFF
            fields[key] = field
        if 'r.Box()' in block:
            fields.update({key: {'method': 'Values<3>', 'count': 3, 'required': True} for key in ('vMinimum', 'vMaximum')})
        if 'r.Prop(' in block:
            fields['sProp'] = {'method': 'Prop', 'required': True}
        if kind not in ('DriverPack', 'Transition'):
            fields['sParts'] = {'method': 'Ref', 'required': True}
        if kind == 'DriverPack':
            for group in groups:
                fields['s' + group + 'Path'] = {'method': 'Resource', 'required': group == 'Idle'}
                fields['f' + group + 'Seconds'] = {'method': 'Positive', 'required': group == 'Idle'}
        if kind == 'RearLamp':
            for key in ('sIntactLens', 'sIntactGlow'):
                fields[key]['required'] = False
        definitions[kind] = fields
    return {'source': 'drivables/VehicleFeatureDefinitions.cpp', 'sha256': hashlib.sha256(text.encode()).hexdigest(),
            'groups': groups, 'sections': definitions}


def load_features():
    return extract_features(FEATURE_SOURCE) if FEATURE_SOURCE.is_file() else json.loads(FEATURE_SNAPSHOT.read_text())


if __name__ == '__main__':
    FEATURE_SNAPSHOT.write_text(json.dumps(extract_features(FEATURE_SOURCE), indent=2) + '\n', encoding='utf-8')

AUDIO_SOURCE = SOURCE.parent.parent / 'audio' / 'VehicleAudioProfile.cpp'
IMPACT_SOURCE = AUDIO_SOURCE.with_name('VehicleImpactProfile.cpp')
AUDIO_SNAPSHOT = HERE / 'audio_schema.json'


def extract_audio():
    text = AUDIO_SOURCE.read_text()
    impact = IMPACT_SOURCE.read_text()
    def array(source, name):
        return re.findall(r'"([^\"]+)"', source.split(name, 1)[1].split('};', 1)[0])
    fields = dict(re.findall(r'key == "(f\w+)"\) profile\.(\w+) = value', text))
    header = AUDIO_SOURCE.with_suffix('.h').read_text()
    members = dict((name, float(value)) for name, value in re.findall(r'float (\w+) = ([\d.-]+)f?;', header))
    return {'source_sha256': hashlib.sha256(text.encode()).hexdigest(), 'impact_sha256': hashlib.sha256(impact.encode()).hexdigest(),
            'banks': array(text, 'kBankNames[kBank_Count] = {'), 'shots': array(text, 'kShotNames[kShot_Count] = {'),
            'classes': array(impact, 'kClassNames[kClass_BankCount] = {'),
            'defaults': {key: members[member] for key, member in fields.items()},
            'settings': sorted(set(re.findall(r'key == "([fs]\w+)"', text)))}


def load_audio():
    return extract_audio() if AUDIO_SOURCE.is_file() else json.loads(AUDIO_SNAPSHOT.read_text())


if __name__ == '__main__':
    AUDIO_SNAPSHOT.write_text(json.dumps(extract_audio(), indent=2) + '\n')
