#!/usr/bin/env python3
"""Check shipped industrial records against original plugins and native transforms."""
import argparse
from collections import Counter
from dataclasses import dataclass
import json
import math
from pathlib import Path
import struct
import sys
import zlib

ROOT = Path(__file__).resolve().parents[1]
MAIN_SITES = (
    ('ElDoradoCleaner', 0x157C91, None),
    ('QuarryNorthLoader', 0xE73A7, 0xE73A6),
    ('QuarryWestLoader', 0xE791A, 0xE791B),
    ('QuarrySouthLoader', 0xE791C, 0xE791D),
    ('SloanEastLoader', 0xE7442, 0xE7443),
    ('HeliosEastLoader', 0xE7463, 0xE7464),
    ('GypsumLoader', 0x12B677, 0x12B676),
)
LONG_SITES = (('Long15ConstructionLoader', 0x06002A50, 0x06002A51),
              ('Long15JunkyardLoader', 0x060078EB, 0x060078EA))


@dataclass
class Record:
    signature: str
    flags: int
    body: bytes
    ancestry: tuple = ()
    offset: int = 0

    def fields(self):
        body = self.body
        if self.flags & 0x40000:
            size, = struct.unpack_from('<I', body)
            body = zlib.decompress(body[4:])
            assert len(body) == size, 'compressed record length'
        result, cursor, extended = [], 0, None
        while cursor < len(body):
            assert cursor + 6 <= len(body), 'truncated subrecord header'
            name, size = struct.unpack_from('<4sH', body, cursor)
            cursor += 6
            if name == b'XXXX':
                assert size == 4 and extended is None
                extended, = struct.unpack_from('<I', body, cursor)
                cursor += 4
                continue
            size = size if extended is None else extended
            extended = None
            assert cursor + size <= len(body), 'truncated subrecord'
            result.append((name.decode('ascii'), body[cursor:cursor + size]))
            cursor += size
        assert extended is None
        return result

    def one(self, name):
        values = [value for key, value in self.fields() if key == name]
        assert len(values) == 1, f'{self.signature} {name} count {len(values)}'
        return values[0]


class Plugin:
    def __init__(self, data, masters):
        self.records = {}

        def walk(start, end, ancestry):
            cursor = start
            while cursor < end:
                assert cursor + 24 <= end, 'truncated record header'
                signature, size = struct.unpack_from('<4sI', data, cursor)
                if signature == b'GRUP':
                    assert size >= 24 and cursor + size <= end, 'group size'
                    label, kind = struct.unpack_from('<4si', data, cursor + 8)
                    walk(cursor + 24, cursor + size, ancestry + ((kind, label),))
                    cursor += size
                else:
                    assert cursor + 24 + size <= end, 'record size'
                    flags, form = struct.unpack_from('<II', data, cursor + 8)
                    assert form not in self.records, f'duplicate FormID {form:08X}'
                    self.records[form] = Record(signature.decode('ascii'), flags,
                        data[cursor + 24:cursor + 24 + size], ancestry, cursor)
                    cursor += 24 + size
            assert cursor == end

        walk(0, len(data), ())
        header = self.get(0, 'TES4')
        assert [v for k, v in header.fields() if k == 'MAST'] == [s.encode() + b'\0' for s in masters], 'master order'
        version, count, next_id = struct.unpack('<fII', header.one('HEDR'))
        assert abs(version - 1.34) < 0.0001 and count == len(self.records) - 1, 'HEDR count/version'
        assert next_id > max(fid & 0xFFFFFF for fid in self.records if fid >> 24 == len(masters)), 'HEDR next object'
        assert all(fid >> 24 <= len(masters) for fid in self.records), 'unmapped record master'

    def get(self, form, signature):
        assert form in self.records, f'missing {signature} {form:08X}'
        record = self.records[form]
        assert record.signature == signature, f'{form:08X}: expected {signature}, found {record.signature}'
        return record


def original(plugin, fid):
    record, subs = plugin.read_record(fid)
    body = b''.join(s.type.encode() + struct.pack('<H', len(s.data)) + s.data for s in subs if s.type != 'OFST')
    return Record(record.type, record.flags & ~0x40000, body)


def uint(value):
    return struct.unpack('<I', value)[0]


def pose(record):
    value = struct.unpack('<6f', record.one('DATA'))
    assert all(math.isfinite(v) for v in value), 'nonfinite placement'
    return value


def multiply(a, b):
    return tuple(tuple(sum(a[i][k] * b[k][j] for k in range(3)) for j in range(3)) for i in range(3))


def vector(a, b):
    return tuple(sum(a[i][k] * b[k] for k in range(3)) for i in range(3))


def native_rotation(angles):
    x, y, z = (-v for v in angles)
    cx, cy, cz, sx, sy, sz = math.cos(x), math.cos(y), math.cos(z), math.sin(x), math.sin(y), math.sin(z)
    rx = ((1, 0, 0), (0, cx, -sx), (0, sx, cx))
    ry = ((cy, 0, sy), (0, 1, 0), (-sy, 0, cy))
    rz = ((cz, -sz, 0), (sz, cz, 0), (0, 0, 1))
    return multiply(multiply(rx, ry), rz)


def placement(live, source_pose, source_position, translation):
    output = pose(live)
    old_rotation, new_rotation = native_rotation(source_pose[3:]), native_rotation(output[3:])
    source_to_model = ((-1, 0, 0), (0, -1, 0), (0, 0, 1))
    recovered = multiply(new_rotation, source_to_model)
    assert max(abs(recovered[i][j] - old_rotation[i][j]) for i in range(3) for j in range(3)) < 2e-6, 'native orientation round-trip'
    #basis points expose translation, multiplication order and tilted-placement errors
    for point in ((0, 0, 0), (137, 0, 0), (0, 89, 0), (0, 0, 71), (-33, 17, 23)):
        authored = tuple(a + b for a, b in zip(vector(source_to_model, point), translation))
        actual = tuple(a + b for a, b in zip(output[:3], vector(new_rotation, authored)))
        expected = tuple(a + b for a, b in zip(source_position, vector(old_rotation, point)))
        assert max(abs(a - b) for a, b in zip(actual, expected)) < 0.012, 'native placement round-trip'


def audit_sources(esm, long15, yup):
    audit = json.loads((ROOT / 'assets/work/industrial/active_plugin_audit.json').read_text())
    assert not audit['missing'], 'incomplete active-plugin audit'
    vanilla = json.loads((ROOT / 'assets/work/industrial/vanilla_instances.json').read_text())
    expected_cabins = {c for _, c, _ in MAIN_SITES}
    assert {int(r['id'], 16) for r in vanilla if int(r['base']['id'], 16) in (0x20058, 0xE67C7)} == expected_cabins
    for entry in vanilla:
        source = original(esm, int(entry['id'], 16))
        assert uint(source.one('NAME')) == int(entry['base']['id'], 16)
        assert pose(source) == tuple(entry['pose']) and entry['scale'] == 1
        assert entry['world']['id'] == '000DA726'
    sources = {'FalloutNV.esm': esm, 'Long15Reloaded.esm': long15, 'YUP - Base Game + All DLC.esm': yup}
    seen = set()
    for entry in audit['matches']:
        if entry['plugin'] not in sources or entry['type'] != 'REFR':
            continue
        fid = int(entry['id'], 16)
        source = original(sources[entry['plugin']], fid)
        if 'pose' in entry:
            assert pose(source) == tuple(entry['pose'])
            assert entry['base'] == ['falloutnv.esm', uint(source.one('NAME'))]
        else:
            for key in ('NAME', 'DATA'):
                assert source.one(key).hex() == entry['data'][key], f'audit drift {entry["plugin"]} {fid:08X}'
        seen.add((entry['plugin'], fid))
    for plugin, sites in (('FalloutNV.esm', MAIN_SITES), ('Long15Reloaded.esm', LONG_SITES)):
        for _, cabin, base in sites:
            assert (plugin, cabin) in seen and (base is None or (plugin, base) in seen)
    assert ('YUP - Base Game + All DLC.esm', 0x157C91) in seen
    assert original(yup, 0x157C91).one('DATA') != original(esm, 0x157C91).one('DATA'), 'YUP correction absent'


def definitions(main, esm, reports):
    for local, folder, title, source_id, idle in ((0xD40, 'street_cleaner', 'Street Cleaner', 0x20058, 0xD4A),
                                               (0xD42, 'bucket_loader', 'Bucket Loader', 0xE67C7, 0xD4B)):
        stem = 'Drv' + title.replace(' ', '')
        for hulk in (False, True):
            record = main.get(0x01000000 | (local + hulk), 'CONT')
            assert record.flags == 0
            assert Counter(k for k, _ in record.fields()) == Counter(('EDID', 'OBND', 'FULL', 'MODL', 'DATA'))
            assert record.one('EDID') == (stem + ('Hulk' if hulk else '') + '\0').encode()
            assert record.one('FULL') == (title + (' Wreck' if hulk else '') + '\0').encode()
            model = f'drivables\\{folder}\\{folder}_{"hulk" if hulk else "onebody"}.nif'
            assert record.one('MODL') == (model + '\0').encode() and (ROOT / 'mod/meshes' / model.replace('\\', '/')).is_file()
            assert record.one('DATA') == bytes(5), 'container must have no flags or respawn'
            report = reports[folder]
            bounds = report.get('hulk_bounds' if hulk else 'game_bounds')
            low, high = (bounds['minimum'], bounds['maximum']) if bounds else report['bounds']
            assert struct.unpack('<6h', record.one('OBND')) == tuple(map(math.floor, low)) + tuple(map(math.ceil, high))
        activator = main.get(0x01000D48 + (folder == 'bucket_loader'), 'ACTI')
        source = original(esm, source_id)
        assert activator.flags == 0 and Counter(k for k, _ in activator.fields()) == Counter(('EDID', 'OBND', 'MODL', 'FULL', 'XATO'))
        assert activator.one('EDID') == (stem + 'Unrepaired\0').encode()
        assert activator.one('FULL') == (title + '\0').encode() and activator.one('XATO') == b'Inspect\0'
        for field in ('OBND', 'MODL'):
            assert activator.one(field) == source.one(field), f'original {folder} {field}'
        animation = main.get(0x01000000 | idle, 'IDLE')
        assert animation.flags == 0
        assert Counter(k for k, _ in animation.fields()) == Counter(('EDID', 'MODL', 'ANAM', 'DATA'))
        assert animation.one('EDID') == (stem + 'BodyIdle\0').encode()
        path = f'drivables\\{folder}\\SpecialIdle_{stem}.kf'
        assert animation.one('MODL') == (path + '\0').encode() and (ROOT / 'mod/meshes' / path.replace('\\', '/')).is_file()
        assert animation.one('ANAM') == bytes(8)
        assert animation.one('DATA') == struct.pack('<BBBBHBB', 0x47, 0, 0, 0, 0, 1, 0)


def sites(plugin, source_plugin, yup, reports, optional=False):
    world, cell = (0x01000BF8, 0x01001308) if optional else (0x000DA726, 0x000846EA)
    ancestry = ((0, b'WRLD'), (1, struct.pack('<I', world)), (6, struct.pack('<I', cell)), (8, struct.pack('<I', cell)))
    for i, (name, cabin_id, base_id) in enumerate(LONG_SITES if optional else MAIN_SITES):
        vehicle_prefix = 0x02000000 if optional else 0x01000000
        live_id = (0x03000800 if optional else 0x01000D50) + 2 * i
        parent_id = live_id + 1
        remap = lambda fid: 0x01000000 | (fid & 0xFFFFFF) if optional else fid
        source = original(source_plugin, cabin_id)
        assert uint(source.one('NAME')) == (0xE67C7 if base_id else 0x20058), 'original cabin base'
        expected_pose = original(yup, cabin_id).one('DATA') if not base_id else source.one('DATA')
        unrepaired = plugin.get(remap(cabin_id), 'REFR')
        live, parent = plugin.get(live_id, 'REFR'), plugin.get(parent_id, 'REFR')
        assert Counter(k for k, _ in live.fields()) == Counter(('EDID', 'NAME', 'XESP', 'DATA'))
        assert Counter(k for k, _ in parent.fields()) == Counter(('EDID', 'NAME', 'DATA'))
        assert unrepaired.one('NAME') == struct.pack('<I', vehicle_prefix | (0xD49 if base_id else 0xD48))
        assert unrepaired.one('DATA') == expected_pose, f'{name}: original/YUP pose'
        assert unrepaired.one('XESP') == struct.pack('<II', parent_id, 1), 'unrepaired enable polarity'
        assert unrepaired.flags == source.flags | 0x400
        excluded = {'NAME', 'DATA', 'XESP'}
        assert [v for v in unrepaired.fields() if v[0] not in excluded] == [v for v in source.fields() if v[0] not in excluded]
        assert live.one('NAME') == struct.pack('<I', vehicle_prefix | (0xD42 if base_id else 0xD40)), 'restored base master'
        assert live.one('XESP') == struct.pack('<II', parent_id, 0), 'restored enable polarity'
        assert live.one('EDID') == ('Drv' + name + 'REF\0').encode()
        assert parent.one('EDID') == ('Drv' + name + 'Enable\0').encode()
        assert live.flags == 0x400 and parent.flags == 0xC00, 'only marker initially disabled'
        assert parent.one('NAME') == struct.pack('<I', 0x34) and 'XESP' not in dict(parent.fields()), 'marker contract'
        assert parent.one('DATA') == live.one('DATA')
        source_pose = struct.unpack('<6f', expected_pose)
        position = source_pose[:3]
        related = [unrepaired, live, parent]
        if base_id:
            original_base = original(source_plugin, base_id)
            assert uint(original_base.one('NAME')) == 0xE67BE, 'original tracked base'
            base = plugin.get(remap(base_id), 'REFR')
            assert base.flags == original_base.flags | 0x400
            assert [v for v in base.fields() if v[0] != 'XESP'] == original_base.fields(), 'tracked base altered'
            assert base.one('XESP') == struct.pack('<II', parent_id, 1), 'tracked base enable polarity'
            position = pose(original_base)[:3]
            related.append(base)
        assert all(r.ancestry == ancestry for r in related), f'{name}: persistent world/cell group'
        report = reports['bucket_loader' if base_id else 'street_cleaner']
        transform = report['source_transform']
        assert transform.get('rotation_z_degrees', transform.get('rotation_degrees_z')) == 180
        placement(live, source_pose, position, transform['translation'])


def validate(data, patch_data, esm, long15, yup, reports):
    main = Plugin(data, ('FalloutNV.esm',))
    patch = Plugin(patch_data, ('FalloutNV.esm', 'Long15Reloaded.esm', 'New Vegas Drivables.esm'))
    definitions(main, esm, reports)
    sites(main, esm, yup, reports)
    sites(patch, long15, yup, reports, True)
    assert 0xEC024 not in main.records and 0xEC026 not in main.records, 'unpaired excavation scenery replaced'
    assert set(patch.records) == {0, 0x01000BF8, 0x01001308, 0x01002A50, 0x01002A51, 0x010078EA, 0x010078EB,
                                  0x03000800, 0x03000801, 0x03000802, 0x03000803}, 'optional patch scope'
    for source_id, signature in ((0x06000BF8, 'WRLD'), (0x06001308, 'CELL')):
        target = patch.get(0x01000000 | (source_id & 0xFFFFFF), signature)
        source = original(long15, source_id)
        assert target.fields() == source.fields() and target.flags == source.flags, 'optional world/cell remapping'
    assert patch.get(0x01001308, 'CELL').ancestry == ((0, b'WRLD'), (1, struct.pack('<I', 0x01000BF8)))
    for field in ('CNAM', 'NAM2', 'NAM3', 'INAM'):
        assert uint(patch.get(0x01000BF8, 'WRLD').one(field)) >> 24 == 0, 'unmapped world master'
    return main, patch


def rejection_checks(data, patch_data, sources, reports, main, patch):
    def change(blob, record, field, value):
        assert not record.flags & 0x40000
        cursor = record.offset + 24
        for key, old in record.fields():
            if key == field:
                assert len(value) == len(old)
                return blob[:cursor + 6] + value + blob[cursor + 6 + len(old):]
            cursor += 6 + len(old)
        raise AssertionError(field)

    mutations = []
    mutations.append(('source polarity', change(data, main.get(0x157C91, 'REFR'), 'XESP', struct.pack('<II', 0x01000D51, 0)), patch_data))
    mutations.append(('live polarity', change(data, main.get(0x01000D50, 'REFR'), 'XESP', struct.pack('<II', 0x01000D51, 1)), patch_data))
    mutations.append(('split track parent', change(data, main.get(0xE73A6, 'REFR'), 'XESP', struct.pack('<II', 0x01000D55, 1)), patch_data))
    mutations.append(('vanilla cleaner pose', change(data, main.get(0x157C91, 'REFR'), 'DATA', original(sources[0], 0x157C91).one('DATA')), patch_data))
    live = main.get(0x01000D52, 'REFR')
    moved = list(pose(live))
    moved[0] += 1
    shifted = change(data, live, 'DATA', struct.pack('<6f', *moved))
    shifted = change(shifted, main.get(0x01000D53, 'REFR'), 'DATA', struct.pack('<6f', *moved))
    mutations.append(('placement shift', shifted, patch_data))
    mutations.append(('wrong optional master', data, change(patch_data, patch.get(0x03000800, 'REFR'), 'NAME', struct.pack('<I', 0x01000D42))))
    enabled_marker = bytearray(patch_data)
    struct.pack_into('<I', enabled_marker, patch.get(0x03000801, 'REFR').offset + 8, 0x400)
    mutations.append(('enabled repair marker', data, bytes(enabled_marker)))
    duplicate = bytearray(patch_data)
    struct.pack_into('<I', duplicate, patch.get(0x03000802, 'REFR').offset + 12, 0x03000800)
    mutations.append(('duplicate FormID', data, bytes(duplicate)))
    for name, changed_main, changed_patch in mutations:
        try:
            validate(changed_main, changed_patch, *sources, reports)
        except AssertionError:
            continue
        raise AssertionError('accepted corruption: ' + name)
    return len(mutations)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--esp', type=Path, default=ROOT / 'dist/New Vegas Drivables.esm')
    parser.add_argument('--patch', type=Path, default=ROOT / 'optional/Long15/New Vegas Drivables - Long15.esp')
    parser.add_argument('--game-esm', type=Path, default=Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/FalloutNV.esm'))
    parser.add_argument('--long15-esm', type=Path, default=Path('/mnt/d/Modding/VNV/mods/Long 15 - NCR Expansion/Long15Reloaded.esm'))
    parser.add_argument('--yup-esm', type=Path, default=Path('/mnt/d/Modding/VNV/mods/YUP - Base Game and All DLC/YUP - Base Game + All DLC.esm'))
    parser.add_argument('--parser-root', type=Path, default=Path('/mnt/d/plugins/esp-mcp-server'))
    parser.add_argument('--self-test', action='store_true', help='also reject deliberately corrupted plugin copies in memory')
    args = parser.parse_args()
    sys.path.insert(0, str(args.parser_root))
    from espfmt.parser import PluginFile
    sources = tuple(PluginFile(str(path)) for path in (args.game_esm, args.long15_esm, args.yup_esm))
    reports = {folder: json.loads((ROOT / f'assets/work/{folder}/build_report.json').read_text()) for folder in ('street_cleaner', 'bucket_loader')}
    audit_sources(*sources)
    data, patch_data = args.esp.read_bytes(), args.patch.read_bytes()
    main_plugin, patch_plugin = validate(data, patch_data, *sources, reports)
    print('industrial records: 7 Mojave + 2 Long 15 sites; source audit, YUP, records, enable parents, masters and native placement passed')
    if args.self_test:
        count = rejection_checks(data, patch_data, sources, reports, main_plugin, patch_plugin)
        print(f'industrial records: {count} deliberately corrupted plugins rejected')


if __name__ == '__main__':
    main()
