#!/usr/bin/env python3
"""Create, check and package independent Drivables road-car add-ons."""
import argparse
import configparser
import json
import math
import re
import sys
import struct
import zipfile
from dataclasses import dataclass, field
from pathlib import Path

from author_kit.assets import Incomplete, find_file, inspect_nif, read_plugin, relative_path
from author_kit.audio import validate_audio
from author_kit.features import validate_features
from author_kit.schema import HERE, load as load_schema

ID = re.compile(r'[a-z0-9][a-z0-9._-]*\Z')
FORM = re.compile(r'([^|/\\:]+\.(?:esp|esm))\|([0-9a-fA-F]{1,6})\Z', re.I)
ADDONS = Path('config/NewVegasDrivables/addons')
REQUIRED = [k for k in load_schema()['required'] if k not in ('sForm', 'sPrompt', 'sTemplate')]
POSITIVE = set('''fMass fDynamicsFrontDistance fDynamicsRearDistance fDynamicsHalfTrack
wheelRadiusUnitF wheelRadiusUnitR wheelHalfWidthUnitF wheelHalfWidthUnitR fProbeHalfWidth
fDynamicsCGHeight fProbeHeight camDistMin fEngineTorque fBrakeTorque fFinalDrive fEngineIdleRPM
fEngineRedlineRPM fReverseRatio restLengthF restLengthR fSuspensionHalfTrackF fSuspensionHalfTrackR'''.split())
FEATURE_REFS = {'sDriverPack', 'sTransitionPack', 'sParts', 'sAudioProfile', 'sImpactProfile'}
FORM_TYPES = {'sForm': {'CONT'}, 'sHulkID': {'CONT'}, 'sKeyID': {'KEYM'},
              'sWeaponID': {'WEAP'}, 'sMissileID': {'WEAP'}, 'sFlamerID': {'WEAP'}, 'sDoorLeftID': {'MSTT'}, 'sDoorRightID': {'MSTT'}, 'sGearCollisionID': {'STAT'}, 'sProxyID': {'CONT'}, 'sParkedProxyID': {'CONT'}}


def csv(value):
    return [item.strip() for item in value.split(',') if item.strip()]


def valid_id(value):
    return bool(ID.fullmatch(value)) and len(value) <= 95


def qualified(value):
    parts = value.split(':')
    return len(parts) == 2 and all(valid_id(p) for p in parts) and len(value) <= 95


@dataclass
class Report:
    errors: list = field(default_factory=list)
    incomplete: list = field(default_factory=list)
    notes: list = field(default_factory=list)
    files: set = field(default_factory=set)

    @property
    def ok(self):
        return not self.errors and not self.incomplete

    def error(self, location, message):
        self.errors.append(f'{location}: {message}')


class Ini:
    def __init__(self, path):
        self.path = path
        if path.stat().st_size > 1024 * 1024:
            raise ValueError('definition file exceeds runtime 1 MiB limit')
        self.parser = configparser.ConfigParser(interpolation=None, delimiters=('=',),
            inline_comment_prefixes=(';', '#'), empty_lines_in_values=False)
        self.parser.optionxform = str
        self.parser.read_string(path.read_text(encoding='utf-8-sig'), source=str(path))
        if self.parser.defaults():
            raise ValueError('[DEFAULT] is not supported')
        self.lines = {}
        section = ''
        for number, line in enumerate(path.read_text(encoding='utf-8-sig').splitlines(), 1):
            line = line.strip()
            if line.startswith('[') and ']' in line:
                section = line[1:line.index(']')]
                self.lines[section, ''] = number
            elif '=' in line and not line.startswith((';', '#')):
                self.lines[section, line.split('=', 1)[0].strip()] = number

    def where(self, section, key=''):
        return f'{self.path}:{self.lines.get((section, key), self.lines.get((section, ""), 1))} [{section}] {key}'.rstrip()


def locate(pack):
    pack = pack.resolve()
    if (pack / 'Data').is_dir():
        data = pack / 'Data'
    elif (pack / ADDONS).is_dir():
        data = pack
    elif (pack / 'pack.ini').is_file():
        data = pack.parents[3]
        if pack.parent != data / ADDONS:
            raise ValueError('pack.ini must be under Data/config/NewVegasDrivables/addons/<id>')
        return data, pack
    else:
        raise ValueError('expected author project, Data folder, or installed pack folder')
    manifests = sorted((data / ADDONS).glob('*/pack.ini'))
    if len(manifests) != 1:
        raise ValueError(f'author project must contain exactly one pack (found {len(manifests)})')
    return data, manifests[0].parent


def create(template, identifier, output):
    if template != 'road-car-v1' or not valid_id(identifier) or identifier == 'drivables' or identifier.startswith('legacy.'):
        raise ValueError('use template road-car-v1 and a lowercase non-reserved pack ID, up to 95 characters')
    if not qualified(identifier + ':coupe'):
        raise ValueError('pack ID leaves no room for the generated :coupe vehicle ID (95 character limit)')
    if output.exists():
        raise ValueError('output already exists; choose a new directory')
    folder = output / 'Data' / ADDONS / identifier
    (folder / 'vehicles').mkdir(parents=True)
    (folder / 'pack.ini').write_text(f'[Pack]\niFormatVersion=1\nsID={identifier}\nsName={identifier}\nsRequiredPlugins=TODO.esp\n\n[Files]\nsVehicles=vehicles/coupe.ini\n', encoding='utf-8')
    (folder / 'vehicles/coupe.ini').write_text((HERE / 'templates/road-car-v1.ini').read_text(), encoding='utf-8')
    (output / 'authoring.json').write_text(json.dumps({'format': 1, 'installFiles': ['TODO.esp', f'meshes/{identifier}/coupe.nif']}, indent=2) + '\n', encoding='utf-8')
    (output / 'README.txt').write_text('Unfinished road-car project. Do not install it yet.\n\n'
        'Replace every TODO in pack.ini, vehicles/coupe.ini and authoring.json.\n'
        'Create your own ESP with a CONT record pointing to your one-body vehicle NIF.\n'
        'Put redistributable exports in Data; list each shipped plugin/asset in authoring.json installFiles.\n'
        'Measure the exported rig and enter the driver/camera/exit fit and drivetrain values.\n'
        'For iGears=N, supply positive fGearRatio1 through fGearRatioN.\n'
        'Do not copy private source assets into Data.\n'
        'The template provides no mesh, collision body, driver pose, sounds or finished handling.\n'
        'Run validate before package. NIF inspection requires nifgen or pyffi.\n'
        'A successful offline check does not verify visual fit, driving or save/load behavior.\n', encoding='utf-8')


def unsigned(value):
    return int(value, 16 if value.lower().startswith('0x') else 8 if len(value) > 1 and value.startswith('0') else 10)


def scalar_error(key, value):
    if not value or 'TODO' in value:
        return 'unfinished value'
    if any(ord(c) < 32 for c in value):
        return 'control characters or multiline values are not supported'
    if re.match(r's[A-Z]', key):
        limit = load_schema()['text_limits'].get(key, 127 if 'Skeleton' in key else 95)
        if len(value.encode()) > limit:
            return f'text exceeds runtime capacity ({limit} bytes)'
        if (key.startswith('sSnd') or 'Skeleton' in key) and value != 'none':
            try:
                relative_path(value.rstrip('/\\'))
            except ValueError as exc:
                return str(exc)
        if key == 'sHudStyle' and value not in ('bakelite', 'chrome', 'utility', 'holo'):
            return 'unknown dashboard style'
        return None
    try:
        if key.startswith(('b', 'i')):
            if not re.fullmatch(r'(?:0[xX][0-9a-fA-F]+|[0-9]+)', value):
                raise ValueError()
            number = unsigned(value)
            if number > 0xFFFFFFFF or (key.startswith('b') and number not in (0, 1)):
                raise ValueError()
        else:
            number = float(value)
            if not math.isfinite(number) or abs(number) > 3.402823466e38:
                raise ValueError()
            number = struct.unpack('<f', struct.pack('<f', number))[0]
        if (key in POSITIVE or re.fullmatch('fGearRatio[1-6]', key)) and number <= 0:
            return 'must be positive'
        if key == 'fProbeDepthTolerance' and number < 0:
            return 'must be nonnegative'
        if key == 'iGears' and not 1 <= number <= 6:
            return 'must be between 1 and 6'
        if key == 'iNumCompanions' and not 0 <= number <= 3:
            return 'must be between 0 and 3'
        if 'Passenger' in key and key.startswith('f') and abs(number) > 10000:
            return 'passenger value exceeds runtime range [-10000, 10000]'
    except (ValueError, OverflowError):
        return 'expected 0 or 1' if key.startswith('b') else 'expected finite float32 or valid unsigned integer'
    return None


def validate(pack, external_data=None):
    report = Report()
    try:
        data, folder = locate(pack)
        manifest = Ini(folder / 'pack.ini')
        settings = manifest.parser['Pack']
        files = manifest.parser['Files']
    except (ValueError, KeyError, OSError, configparser.Error) as exc:
        report.error(pack, str(exc))
        return report
    pack_id = settings.get('sID', '')
    if not valid_id(pack_id) or pack_id == 'drivables' or pack_id.startswith('legacy.') or pack_id != folder.name:
        report.error(manifest.where('Pack', 'sID'), 'invalid/reserved pack ID or folder name does not match')
    if settings.get('iFormatVersion') != '1':
        report.error(manifest.where('Pack', 'iFormatVersion'), 'supported format is 1')
    if not settings.get('sName', '').strip():
        report.error(manifest.where('Pack', 'sName'), 'pack name is required')
    for section in manifest.parser.sections():
        if section not in ('Pack', 'Files'):
            report.error(manifest.where(section), 'unknown manifest section')
        allowed = {'iFormatVersion', 'sID', 'sName', 'sRequiredPlugins', 'sDependencies', 'sMinimumVersion'} if section == 'Pack' else {'sVehicles', 'sAnimations', 'sAudio', 'sParts'} if section == 'Files' else set()
        for key in manifest.parser[section]:
            if key not in allowed:
                report.error(manifest.where(section, key), 'unknown manifest field')
    for key, value in list(settings.items()) + list(files.items()):
        if key in ('sRequiredPlugins', 'sDependencies', 'sVehicles', 'sAnimations', 'sAudio', 'sParts') and value.strip() and any(not token.strip() for token in value.split(',')):
            report.error(manifest.path, key + ' contains an empty list entry')
    if settings.get('sMinimumVersion', '').strip():
        if settings['sMinimumVersion'] != '1':
            report.error(manifest.path, 'unsupported minimum runtime version; current pack contract is 1')
    plugins = csv(settings.get('sRequiredPlugins', ''))
    declared = {p.casefold() for p in plugins}
    if not plugins or len(declared) != len(plugins):
        report.error(manifest.where('Pack', 'sRequiredPlugins'), 'provide unique required plugin names')
    dependencies = csv(settings.get('sDependencies', ''))
    if len(set(dependencies)) != len(dependencies) or any(not valid_id(d) or d == pack_id for d in dependencies):
        report.error(manifest.where('Pack', 'sDependencies'), 'dependencies must be unique valid pack IDs, without self-dependency')
    sources = [data] + ([external_data.resolve()] if external_data else [])
    used_assets = set()

    def lookup(value):
        relative_path(value)
        for root in sources:
            try:
                found = find_file(root, value)
                if root == data and found.is_file():
                    used_assets.add(found.relative_to(data).as_posix())
                return found
            except FileNotFoundError:
                pass
        raise Incomplete(f'{value}: no loose file in pack or resolved Data; archive-backed resources are not inspected')

    cached = {}
    for plugin in plugins:
        try:
            if not re.fullmatch(r'[^|/\\:]+\.(esp|esm)', plugin, re.I) or 'TODO' in plugin:
                raise ValueError('expected a plugin filename, without TODO')
            path = lookup(plugin)
            cached[plugin.casefold()] = read_plugin(path)
        except Incomplete as exc:
            report.incomplete.append(str(exc))
        except (ValueError, OSError, struct.error) as exc:
            report.error(manifest.where('Pack', 'sRequiredPlugins'), str(exc))

    ownership, vehicle_ids, references = {}, set(), []
    feature_documents, feature_uses, audio_documents, vehicle_definitions = [], [], [], []
    model_names = {}
    allowed_keys = set(load_schema()['keys']) | {'sForm', 'sTemplate'} | FEATURE_REFS
    all_listed = set()
    for key, names in files.items():
        for name in csv(names):
            try:
                relative_path(name)
                if name.casefold() in all_listed:
                    raise ValueError('file listed more than once')
                all_listed.add(name.casefold())
                document = Ini(find_file(folder, name))
                report.files.add(document.path.relative_to(data).as_posix())
            except (ValueError, OSError, configparser.Error) as exc:
                report.error(manifest.where('Files', key), str(exc))
                continue
            if key != 'sVehicles':
                if key == 'sAudio':
                    audio_documents.append(document)
                else:
                    feature_documents.append((key, document))
                continue
            for section in document.parser.sections():
                values = document.parser[section]
                local = section.removeprefix('Vehicle ')
                identifier = pack_id + ':' + local
                where = document.where(section)
                if not section.startswith('Vehicle ') or not qualified(identifier):
                    report.error(where, 'expected [Vehicle lowercase-local-id], combined ID maximum 95 characters')
                    continue
                if identifier in vehicle_ids:
                    report.error(where, 'duplicate vehicle ID ' + identifier)
                vehicle_ids.add(identifier)
                vehicle_definitions.append((values, where))
                if values.get('sTemplate') != 'drivables:road-car-v1':
                    report.error(where, 'supported template is drivables:road-car-v1')
                if values.get('sDriverIdleID', 'none') != 'none' and values.get('sDriverPack', 'none') != 'none':
                    report.error(where, 'choose driver idle or driver pack, not both')
                if values.get('sTransitionPack', 'none') != 'none' and values.get('sDriverPack', 'none') == 'none':
                    report.error(where, 'transitions require a driver pack')
                if values.get('sDriverIdleID', 'none') == 'none' and values.get('sDriverPack', 'none') == 'none':
                    report.error(where, 'choose a fitted driver pose using sDriverIdleID or sDriverPack')
                for needed in ['sForm', 'sPrompt'] + REQUIRED:
                    if needed not in values:
                        report.error(where, 'missing required measurement/field ' + needed)
                for field_name, value in values.items():
                    loc = document.where(section, field_name)
                    if field_name not in allowed_keys:
                        report.error(loc, 'unknown or global-only vehicle field')
                        continue
                    if field_name in FEATURE_REFS:
                        if value != 'none':
                            if not qualified(value):
                                report.error(loc, 'expected namespace:local or none')
                            elif value.split(':')[0] not in (pack_id, 'drivables', *dependencies):
                                report.error(loc, 'reference requires a declared pack dependency')
                            feature_uses.append((field_name, value, loc, values.get('sForm', '')))
                        continue
                    if field_name == 'sTemplate':
                        continue
                    record_field = field_name == 'sForm' or field_name == 'sLiveryIDs' or bool(re.match(r's[A-Z].*ID$', field_name))
                    if record_field:
                        entries = csv(value) if field_name == 'sLiveryIDs' else [value]
                        if field_name == 'sLiveryIDs' and not 1 <= len(entries) <= 4:
                            report.error(loc, 'expected one to four livery records')
                        for entry in entries:
                            if entry == 'none' and field_name != 'sForm':
                                continue
                            match = FORM.fullmatch(entry)
                            if not match or int(match[2], 16) == 0 or 'TODO' in entry:
                                report.error(loc, 'expected Plugin.esp|001234 (nonzero local ID), or none for optional records')
                                continue
                            plugin, form = match[1].casefold(), int(match[2], 16)
                            if plugin not in declared:
                                report.error(loc, 'record plugin must be listed in sRequiredPlugins')
                            if field_name in ('sForm', 'sLiveryIDs'):
                                identity = (plugin, form)
                                if identity in ownership:
                                    report.error(loc, f'duplicate base/livery form also used at {ownership[identity]}')
                                ownership[identity] = loc
                            references.append((plugin, form, field_name, loc))
                        continue
                    if error := scalar_error(field_name, value):
                        report.error(loc, error)
                    elif (field_name.startswith('sSnd') or 'Skeleton' in field_name) and value != 'none':
                        try:
                            resource = value.replace('\\', '/').rstrip('/')
                            if resource.lower().startswith('data/'):
                                resource = resource[5:]
                            if 'Skeleton' in field_name and not resource.lower().startswith('meshes/'):
                                resource = 'meshes/' + resource
                            found = lookup(resource)
                            if found.is_dir():
                                sounds = [p for p in found.iterdir() if p.suffix.lower() in ('.wav', '.ogg', '.mp3')]
                                if not sounds:
                                    raise ValueError('audio directory contains no supported sound files')
                                for sound in sounds:
                                    lookup(resource + '/' + sound.name)
                            elif 'Skeleton' in field_name:
                                inspect_nif(found, lookup)
                        except Incomplete as exc:
                            report.incomplete.append(str(exc))
                        except (ValueError, OSError) as exc:
                            report.error(loc, str(exc))
                try:
                    gear_count = unsigned(values.get('iGears', '0'))
                    passengers = unsigned(values.get('iNumCompanions', '0'))
                except ValueError:
                    gear_count, passengers = 0, 0
                for number in range(1, min(6, gear_count) + 1):
                    if f'fGearRatio{number}' not in values:
                        report.error(where, f'missing active gear fGearRatio{number}')
                for slot in range(1, min(3, passengers) + 1):
                    aliases = ['Passenger' + str(slot)] + (['Passenger'] if slot == 1 else [])
                    if not any(values.get('s' + alias + 'IdleID', 'none') != 'none' for alias in aliases):
                        report.error(where, f'passenger {slot} requires an explicit idle')
                    for component in ('FwdOffset', 'SideOffset', 'ZOffset'):
                        if not any('f' + alias + component in values for alias in aliases):
                            report.error(where, f'passenger {slot} requires explicit {component}')
                    creature = [alias + 'Creature' for alias in aliases]
                    if any(any(key[1:].startswith(alias) for alias in creature) for key in values):
                        for prefix, component in [('s', 'IdleID'), ('s', 'Skeleton'), ('f', 'FwdOffset'), ('f', 'SideOffset'), ('f', 'ZOffset')]:
                            if not any(values.get(prefix + alias + component, 'none') != 'none' for alias in creature):
                                report.error(where, f'creature passenger {slot} requires {component}')
                for field_name, expected in {'bOneBody': '1', 'bHavokDrive': '1', 'bNodeWheels': '1', 'bCreatureAnims': '0'}.items():
                    if values.get(field_name, expected) != expected:
                        report.error(where, f'road-car-v1 requires {field_name}={expected}')
                for forbidden in ('bLivingMount', 'bBicycle', 'bMotorcycle', 'bRigidDeck', 'bHopper', 'bHoverBike', 'bBoat', 'bFixedWing', 'bTracked', 'bStandingRider', 'bHumanPowered', 'bRotorcraftPresentation', 'bVTOL', 'bHoverRigidFlight', 'bTractorBeam', 'bTurret', 'bNukeBay', 'bActionJump', 'bActionWheelie', 'bHorseAppearance', 'bHorseTacklessDefault'):
                    if values.get(forbidden, '0') != '0':
                        report.error(where, forbidden + ' is not supported by road-car-v1')
                for forbidden in ('sProxyID', 'sParkedProxyID', 'sGearCollisionID'):
                    if values.get(forbidden, 'none') != 'none':
                        report.error(where, forbidden + ' must be none for road-car-v1')
                try:
                    ratios = [float(values.get('fGearRatio' + str(n), 'nan')) for n in range(1, min(6, gear_count) + 1)]
                    if any(b >= a for a, b in zip(ratios, ratios[1:])):
                        report.error(where, 'active gear ratios must decrease')
                    if float(values.get('fEngineRedlineRPM', 'nan')) <= float(values.get('fEngineIdleRPM', 'nan')):
                        report.error(where, 'engine redline must exceed idle RPM')
                except ValueError:
                    pass
    if not vehicle_ids:
        report.error(manifest.path, 'pack must define at least one vehicle')
    audio_profiles, impact_profiles = validate_audio(audio_documents, pack_id, qualified, lookup, report)
    feature_registry, parts_groups = validate_features(feature_documents, pack_id, report, lookup, qualified, FORM, declared, references)
    for plugin, form, field_name, loc in references:
        if plugin not in cached:
            continue
        record = cached[plugin][1].get(form)
        if record is None:
            report.error(loc, f'{plugin} does not own form {form:06X}; master overrides are not local definitions')
            continue
        kind, flags, fields = record
        expected = {field_name.split(':')[1]} if field_name.startswith('prop:') else {'IDLE'} if 'Idle' in field_name else {'CONT'} if field_name == 'sLiveryIDs' else FORM_TYPES.get(field_name)
        if expected and kind not in expected:
            report.error(loc, f'expected {sorted(expected)}, found {kind}')
        if flags & 0x20:
            report.error(loc, 'record is deleted')
        models = [v.rstrip(b'\0').decode('cp1252') for k, v in fields if k == b'MODL']
        if field_name in ('sForm', 'sLiveryIDs') and not models:
            report.error(loc, 'vehicle container has no MODL model')
        for model in models if kind != 'IDLE' else []:
            try:
                names = inspect_nif(lookup('meshes/' + model), lookup, road_rig=field_name in ('sForm', 'sLiveryIDs'))
                model_names[plugin, form] = names
            except Incomplete as exc:
                report.incomplete.append(str(exc))
            except (ValueError, OSError) as exc:
                report.error(loc, str(exc))
    for values, where in vehicle_definitions:
        parts = values.get('sParts', 'none')
        kinds = {kind for (kind, _), fields in feature_registry.items() if fields.get('sParts') == parts}
        if parts == 'none' or parts.startswith(pack_id + ':'):
            for flag, supported in [('bHoodDamage', {'Bonnet', 'Boot'}), ('bDoorDamage', {'Door'}), ('bAnimatedDoors', {'Door'}), ('bBumperDamage', {'Bumper'}), ('bGlassShatter', {'Glass', 'RearLamp'})]:
                if values.get(flag) == '1' and not kinds.intersection(supported):
                    report.error(where, flag + ' requires a ' + ' or '.join(sorted(supported)) + ' definition')
        if values.get('bAnimatedDoors') == '1' and values.get('sTransitionPack', 'none') == 'none':
            report.error(where, 'animated doors require a transition pack')
    for key, value, loc, hull in feature_uses:
        if value.split(':')[0] != pack_id:
            report.incomplete.append(f'{loc}: external feature resource verification unavailable')
            continue
        kind = {'sDriverPack': 'DriverPack', 'sTransitionPack': 'Transition'}.get(key)
        if key == 'sParts':
            if value not in parts_groups:
                report.error(loc, 'missing parts group ' + value)
            match = FORM.fullmatch(hull)
            names = model_names.get((match[1].casefold(), int(match[2], 16))) if match else None
            if names is not None:
                for (_, _), fields in feature_registry.items():
                    if fields.get('sParts') == value:
                        for node in ('sNode', 'sShape', 'sBrakeGlow', 'sReverseGlow', 'sDeadBrake', 'sDeadReverse', 'sIntactLens', 'sIntactGlow', 'sBrakeParent', 'sReverseParent'):
                            if node in fields and fields[node] not in names:
                                report.error(loc, f'{node}={fields[node]} absent from vehicle model')
        elif kind and (kind, value) not in feature_registry:
            report.error(loc, 'missing ' + kind + ' ' + value)
        elif key == 'sAudioProfile' and value not in audio_profiles:
            report.error(loc, 'missing audio profile ' + value)
        elif key == 'sImpactProfile' and value not in impact_profiles:
            report.error(loc, 'missing impact profile ' + value)
    validate_dependencies(pack_id, dependencies, ownership, external_data, report)
    report.files.add((folder / 'pack.ini').relative_to(data).as_posix())
    metadata = data.parent / 'authoring.json'
    if metadata.is_file():
        try:
            authored = json.loads(metadata.read_text(encoding='utf-8'))
            if not isinstance(authored, dict) or authored.get('format') != 1 or not isinstance(authored.get('installFiles'), list):
                raise ValueError('expected format 1 and installFiles array')
            seen = set()
            for name in authored['installFiles']:
                if not isinstance(name, str):
                    raise ValueError('installFiles entries must be strings')
                rel = relative_path(name)
                if name.casefold() in seen:
                    raise ValueError('duplicate installFiles path ' + name)
                seen.add(name.casefold())
                if not allowed_asset(rel):
                    raise ValueError('not a supported distributable asset: ' + name)
                asset = find_file(data, name)
                if not asset.is_file():
                    raise ValueError('installFiles must list individual files: ' + name)
                report.files.add(asset.relative_to(data).as_posix())
            missing = {name.casefold() for name in used_assets} - {name.casefold() for name in report.files}
            if missing:
                raise ValueError('used pack assets absent from installFiles: ' + ', '.join(sorted(missing)))
        except (ValueError, TypeError, OSError) as exc:
            report.error(metadata, str(exc))
    else:
        report.incomplete.append(f'{metadata}: missing authoring file list; cannot prove package contents')
    report.notes.append('Offline checks do not verify visual fit, collision behavior, handling, load order activation, or saves. Test those in game yourself.')
    return report



def allowed_asset(path):
    suffix = path.suffix.lower()
    if len(path.parts) == 1:
        return suffix in ('.esp', '.esm', '.bsa') or path.name.lower().endswith('.license.txt')
    root = path.parts[0].lower()
    return (root == 'meshes' and suffix in ('.nif', '.kf')) or (root == 'textures' and suffix == '.dds') or (root == 'sound' and suffix in ('.wav', '.ogg', '.mp3'))


def validate_dependencies(pack_id, dependencies, ownership, external_data, report):
    if not external_data:
        if dependencies:
            report.incomplete.append('provide --data with resolved Data to check pack dependencies')
        return
    registry = {}
    for path in sorted((external_data / ADDONS).glob('*/pack.ini')):
        try:
            document = Ini(path)
            identifier = document.parser['Pack']['sID']
            if identifier in registry:
                report.error(path, 'duplicate installed pack ID ' + identifier)
            registry[identifier] = (document, csv(document.parser['Pack'].get('sDependencies', '')))
        except (ValueError, OSError, KeyError, configparser.Error) as exc:
            report.error(path, str(exc))
    graph = {identifier: deps for identifier, (_, deps) in registry.items()}
    graph[pack_id] = dependencies
    done, active = set(), set()
    def walk(identifier):
        if identifier in active:
            report.error(identifier, 'pack dependency cycle')
            return
        if identifier in done:
            return
        if identifier not in graph:
            report.error(identifier, 'missing pack dependency in resolved Data')
            return
        active.add(identifier)
        for dep in graph[identifier]:
            walk(dep)
        active.remove(identifier)
        done.add(identifier)
    walk(pack_id)
    for identifier, (manifest, _) in registry.items():
        if identifier == pack_id:
            continue
        for name in csv(manifest.parser['Files'].get('sVehicles', '')):
            try:
                vehicle_file = Ini(find_file(manifest.path.parent, name))
                for section in vehicle_file.parser.sections():
                    for key in ('sForm', 'sLiveryIDs'):
                        for entry in csv(vehicle_file.parser[section].get(key, '')):
                            match = FORM.fullmatch(entry)
                            if match and (match[1].casefold(), int(match[2], 16)) in ownership:
                                report.error(vehicle_file.where(section, key), 'base/livery also claimed by author pack')
            except (ValueError, OSError, KeyError, configparser.Error) as exc:
                report.error(manifest.path, str(exc))


def package(pack, output, external_data=None):
    report = validate(pack, external_data)
    if not report.ok:
        return report
    data, _ = locate(pack)
    if output.exists():
        report.error(output, 'output exists; choose a new filename')
        return report
    output.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(output, 'x', compression=zipfile.ZIP_DEFLATED) as archive:
        for name in sorted(report.files):
            archive.write(find_file(data, name), name)
    return report


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    new = commands.add_parser('new', help='create an explicitly unfinished road-car project')
    new.add_argument('--template', choices=['road-car-v1'], required=True)
    new.add_argument('--id', required=True)
    new.add_argument('--output', type=Path, required=True)
    for name in ('validate', 'package'):
        command = commands.add_parser(name)
        command.add_argument('--pack', type=Path, required=True)
        command.add_argument('--data', type=Path, help='resolved loose game Data, including dependencies')
        if name == 'package':
            command.add_argument('--output', type=Path, required=True)
    args = parser.parse_args(argv)
    try:
        if args.command == 'new':
            create(args.template, args.id, args.output)
            print(f'Created unfinished project: {args.output}')
            return 0
        report = package(args.pack, args.output, args.data) if args.command == 'package' else validate(args.pack, args.data)
        for label, entries in [('ERROR', report.errors), ('INCOMPLETE', report.incomplete), ('NOTE', report.notes)]:
            for entry in entries:
                print(f'{label}: {entry}')
        print('Offline validation passed.' if report.ok else 'Validation failed; pack is not ready to package.')
        if args.command == 'package' and report.ok:
            print(f'Packaged {len(report.files)} files: {args.output}')
        return 0 if report.ok else 1
    except (ValueError, OSError) as exc:
        print(f'ERROR: {exc}', file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
