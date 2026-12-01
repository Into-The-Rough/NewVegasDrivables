#!/usr/bin/env python3
"""Prepare a private native flamer pair; runtime activation is separate."""
import argparse
import json
from pathlib import Path
import struct

from add_encounter_records import esm_records, group, record
from make_esp import build_esp, manifest_records, update_metadata, write_atomic, DEFAULT_DIST

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / 'tools/esp_manifest.json'
WEAPON = 0x01000C74
PROJECTILE = 0x01000C75
WEAPON_DONOR = 0x0000432D
PROJECTILE_DONOR = 0x0003BF0B
WEAPON_EDID = 'DrvCommonwealthTankFlamer'
PROJECTILE_EDID = 'DrvCommonwealthTankFlameProjectile'
MUZZLE = 'ProjectileNode'
RANGE = 750.0
RATE = 8.0
DAMAGE = 24


def make_records():
    donors = esm_records({('WEAP', WEAPON_DONOR), ('PROJ', PROJECTILE_DONOR)})
    result = []
    for signature, donor, form, edid, name in (
        ('WEAP', WEAPON_DONOR, WEAPON, WEAPON_EDID, 'Commonwealth Tank Flamethrower'),
        ('PROJ', PROJECTILE_DONOR, PROJECTILE, PROJECTILE_EDID, 'Tank Flame')):
        source = donors[signature, donor]
        values = []
        for kind, payload in source:
            if kind == 'EDID':
                payload = (edid + '\0').encode()
            elif kind == 'FULL':
                payload = (name + '\0').encode()
            elif signature == 'WEAP' and kind == 'DATA':
                assert len(payload) == 15
                value, health, weight, _, clip = struct.unpack('<iifhB', payload)
                payload = struct.pack('<iifhB', value, health, weight, DAMAGE, clip)
            elif signature == 'WEAP' and kind == 'DNAM':
                assert len(payload) == 204
                payload = bytearray(payload)
                #xedit fnv WEAP DNAM: projectile36, ranges44/48, rates64/88
                assert struct.unpack_from('<I', payload, 36)[0] == PROJECTILE_DONOR
                payload[12] |= 0x80
                struct.pack_into('<I', payload, 36, PROJECTILE)
                struct.pack_into('<ff', payload, 44, 0.0, RANGE)
                struct.pack_into('<f', payload, 64, RATE)
                struct.pack_into('<f', payload, 88, RATE)
                payload = bytes(payload)
            elif signature == 'PROJ' and kind == 'DATA':
                assert len(payload) == 68
                payload = bytearray(payload)
                #xedit fnv PROJ DATA: type2, range12, default weapon64
                assert struct.unpack_from('<H', payload, 2)[0] == 8
                struct.pack_into('<f', payload, 12, RANGE)
                struct.pack_into('<I', payload, 64, WEAPON)
                payload = bytes(payload)
            if signature == 'WEAP' and kind == 'DATA':
                values.append({'type': 'NNAM', 'text': MUZZLE + '\0'})
            values.append({'type': kind, 'text': payload.decode()} if kind in ('EDID', 'FULL')
                          else {'type': kind, 'hex': payload.hex()})
        assert not any(kind == 'NNAM' for kind, _ in source)
        result.append(record(signature, form, edid, values))
    return result


def author(manifest):
    existing = {int(r['form_id'], 16): r for r in manifest_records(manifest)}
    for addition in make_records():
        form = int(addition['form_id'], 16)
        if form in existing and existing[form].get('editor_id') != addition['editor_id']:
            raise ValueError(f"{form:08X} belongs to {existing[form].get('editor_id')}")
        records = group(manifest, addition['signature'])['records']
        records[:] = [r for r in records if int(r['form_id'], 16) != form]
        records.append(addition)
        records.sort(key=lambda r: int(r['form_id'], 16))
    update_metadata(manifest)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    parser.add_argument('--preview', action='store_true')
    args = parser.parse_args()
    if args.preview:
        print(json.dumps(make_records(), indent=2))
        return
    original = MANIFEST.read_bytes()
    manifest = json.loads(original)
    author(manifest)
    encoded = (json.dumps(manifest, indent='\t') + '\n').encode()
    binary = build_esp(manifest)
    if args.check:
        if original != encoded or DEFAULT_DIST.read_bytes() != binary:
            raise SystemExit('tank flamer records or dist ESP need rebuilding')
        print('tank flamer records and dist ESP match')
    else:
        write_atomic(MANIFEST, encoded)
        write_atomic(DEFAULT_DIST, binary)
        print(f'prepared WEAP {WEAPON:08X}, PROJ {PROJECTILE:08X}; {DAMAGE} damage, {RATE:g} pulses/sec, {RANGE:g} range')


if __name__ == '__main__':
    main()
