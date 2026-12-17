import configparser
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PROFILE_CLASSES = {
    'horse': list(range(21, 33)) + [59, 60, 61, 66, 67],
    'bicycle': [3, 63, 64],
    'motorcycle': [4, 52, 53],
    'car': [1, 2, 7, 9, 10, 13, 14, 15, 16, 33, 34, 43, 44, 57, 58],
    'truck': [11, 55, 56],
    'tracked': [39, 41, 42],
    'monster_truck': [46],
    'hover': [19],
    'industrial': [49, 50],
    'other': [6, 8, 12, 17, 18],
    'trailer': [47, 48],
    'aircraft': [20, 36, 37, 40, 45, 51, 54, 65],
    'boat': [35, 62],
}


def read(path):
    parser = configparser.ConfigParser(interpolation=None)
    parser.optionxform = str
    parser.read(path)
    return parser


def validate_profile_route_classes(profiles, only=None):
    expected = {f'Vehicle{i}': name for name, ids in PROFILE_CLASSES.items() for i in ids}
    for section in only or expected:
        assert profiles[section].get('sRouteClass') == expected[section], f'{section}: expected route class {expected[section]}'
    authored = {s for s in profiles if re.fullmatch(r'Vehicle\d+', s)}
    assert authored == set(expected), 'route class audit must cover every built-in vehicle profile'


def validate(root=ROOT):
    profiles = read(root / 'config/NewVegasDrivables.ini')
    validate_profile_route_classes(profiles)
    folder = root / 'config/drivables/patrols'
    roads = read(folder / 'patrols.ini')
    access = read(folder / 'access.ini')
    keys = {roads[s]['sFile'].replace('\\', '/').lower().removesuffix('.txt')
            for s in roads if re.fullmatch(r'Road\d+', s)}
    names = set(PROFILE_CLASSES)
    policies = {}
    for section in access:
        if section == 'DEFAULT':
            assert not access.defaults(), 'access.ini does not support inherited DEFAULT policies'
            continue
        assert section.lower() in keys, f'access.ini policy has no route: {section}'
        allowed, excluded = names.copy(), set()
        for key, value in access[section].items():
            #the keys src/RouteAccess.cpp reads, any other disables the road's policy in game
            assert key in ('sAllowedClasses', 'sExcludedClasses', 'sForwardOnlyClasses', 'sReverseOnlyClasses',
                           'sOpposingClearClasses', 'sReason'), f'{section}: unknown policy key {key}'
            if key == 'sReason':
                continue
            classes = {v.strip().lower() for v in value.split(',')}
            assert classes and classes <= names, f'{section}: invalid classes {classes - names}'
            if key == 'sAllowedClasses':
                allowed = classes
            elif key == 'sExcludedClasses':
                excluded = classes
        policies[section.lower()] = allowed - excluded
    for road in ('sloan-primm', 'goodsprings-primm'):
        key = f'falloutnv_esm-0da726/{road}'
        assert key in policies and 'truck' not in policies[key], f'{road} must exclude trucks'
        assert policies[key] == names - {'truck'}, f'{road}: preserve existing non-truck traffic'
    parser = re.sub(r'\s+', '', (root / 'src/RouteAccess.cpp').read_text())
    for key in ('sAllowedClasses', 'sExcludedClasses', 'sForwardOnlyClasses', 'sReverseOnlyClasses', 'sOpposingClearClasses'):
        assert f'Equal(name,"{key}")' in parser, f'the plugin no longer reads {key}'
    generator = (root / 'tools/build_patrol_roads.py').read_text()
    assert not re.search(r"access\.ini.*(?:write_text|open)|(?:write_text|open).*access\.ini", generator), 'generation must preserve access.ini'
    print(f'route access: PASS ({len(keys)} roads, {len(policies)} policies, all truck profiles excluded from both ditch routes)')


if __name__ == '__main__':
    validate()
