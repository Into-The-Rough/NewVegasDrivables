#!/usr/bin/env python3
"""Add dedicated mounted weapons referencing FalloutNV.esm visuals and sounds."""
import argparse
import copy
import json
from pathlib import Path
import struct
import zlib
from export_esp_manifest import record, export_manifest
from make_esp import build_esp, manifest_records, update_metadata, value_bytes

ROOT = Path(__file__).resolve().parents[1]
GAME = Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/FalloutNV.esm')


def donors():
    result = {}
    with GAME.open('rb') as source:
        header = source.read(24)
        source.seek(24 + struct.unpack_from('<I', header, 4)[0])
        while header := source.read(24):
            size = struct.unpack_from('<I', header, 4)[0]
            if header[8:12] not in (b'WEAP', b'PROJ', b'SOUN', b'EXPL'):
                source.seek(size - 24, 1)
                continue
            data = source.read(size - 24)
            offset = 0
            while offset < len(data):
                size, flags, fid = struct.unpack_from('<III', data, offset + 4)
                raw = data[offset:offset + 24 + size]
                offset += 24 + size
                if flags & 0x40000:
                    body = zlib.decompress(raw[28:])
                    raw = raw[:4] + struct.pack('<IIIIHH', len(body), flags & ~0x40000, fid, 0, 15, 0) + body
                result[fid] = record(raw, 0)[0]
    return result


def field(rec, key):
    return value_bytes(next(s for s in rec['subrecords'] if s['type'] == key))


def set_field(rec, key, value):
    items = [s for s in rec['subrecords'] if s['type'] == key]
    assert len(items) == 1, (rec['editor_id'], key)
    items[0].clear()
    items[0].update(type=key, hex=bytes(value).hex())


def clone(donor, fid, name):
    result = copy.deepcopy(donor)
    result.update(form_id=f'{fid:08X}', editor_id=name, flags='00000000', revision='00000000')
    set_field(result, 'EDID', (name + '\0').encode())
    return result


def build(manifest, vanilla):
    output = copy.deepcopy(manifest)
    specs = [('PlasmaCannon', 0x01000BB0, 0x00004344, 80, 3500, 0),
             ('RocketPod', 0x01000BB2, 0x00004340, 65, 4000, 0),
             ('NukeRack', 0x01000BB4, 0x0000432C, 400, 300, 1)]
    changed = {}
    for name, fid, donor_id, damage, speed, gravity in specs:
        weapon = clone(vanilla[donor_id], fid, 'DrvVertibird' + name)
        dnam = bytearray(field(weapon, 'DNAM'))
        proj_id = struct.unpack_from('<I', dnam, 36)[0]
        projectile = clone(vanilla[proj_id], fid + 1, 'DrvVertibird' + name + 'Projectile')
        data = bytearray(field(projectile, 'DATA'))
        assert len(data) == 84 and struct.unpack_from('<H', data, 2)[0] == 1
        struct.pack_into('<fff', data, 4, gravity, speed, 35000)
        struct.pack_into('<I', data, 64, fid)
        set_field(projectile, 'DATA', data)
        dnam[12] |= 0xA0  #embedded and non-playable, as the existing nose gun
        struct.pack_into('<ff', dnam, 16, 0, 0)
        struct.pack_into('<I', dnam, 36, fid + 1)
        dnam[42] = 1
        set_field(weapon, 'DNAM', dnam)
        data = bytearray(field(weapon, 'DATA'))
        struct.pack_into('<h', data, 12, damage)
        set_field(weapon, 'DATA', data)
        weapon['subrecords'] = [s for s in weapon['subrecords'] if s['type'] not in ('NNAM', 'SCRI')]
        inam = next(i for i, s in enumerate(weapon['subrecords']) if s['type'] == 'INAM')
        weapon['subrecords'].insert(inam, {'type': 'NNAM', 'text': 'ProjectileNode\0'})
        for rec in [weapon, projectile]:
            changed[rec['form_id']] = rec
            group = next((g for g in output['groups'] if g['signature'] == rec['signature']), None)
            if group is None:
                group = {'signature': rec['signature'], 'header_hex': (rec['signature'].encode() + bytes(12)).hex(), 'records': []}
                output['groups'].append(group)
            old = next((r for r in group['records'] if r['form_id'] == rec['form_id']), None)
            assert old is None or old.get('editor_id') == rec['editor_id'], 'form ID already occupied'
            if old: group['records'][group['records'].index(old)] = rec
            else: group['records'].append(rec)
    before = {r['form_id']: r for r in manifest_records(manifest)}
    after = {r['form_id']: r for r in manifest_records(output)}
    for fid, rec in before.items():
        if fid not in changed: assert after[fid] == rec, f'unrelated form changed: {fid}'
    update_metadata(output)
    return output


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--write', action='store_true')
    args = parser.parse_args()
    path = ROOT / 'tools/esp_manifest.json'
    manifest_bytes = path.read_bytes()
    current = json.loads(manifest_bytes)
    esp = ROOT / 'dist/New Vegas Drivables.esm'
    esp_bytes = esp.read_bytes()
    esp_manifest = export_manifest(esp)
    assert build_esp(esp_manifest) == esp_bytes, 'ESP round trip failed'
    vanilla = donors()
    updated = build(current, vanilla)
    updated_esp = build(esp_manifest, vanilla)
    assert build(updated, vanilla) == updated, 'rebuild is not idempotent'
    if args.write:
        assert path.read_bytes() == manifest_bytes and esp.read_bytes() == esp_bytes, 'source changed during build'
        path.write_text(json.dumps(updated, indent='\t') + '\n')
        esp.write_bytes(build_esp(updated_esp))
    print('Hardpoint records verified: three mounted weapons, three native missile-class projectiles; unrelated forms unchanged.')
    for fid in [0x00044526, 0x00036B97]:
        print(vanilla[fid]['editor_id'], field(vanilla[fid], 'FNAM').decode().strip('\0'))


if __name__ == '__main__':
    main()
