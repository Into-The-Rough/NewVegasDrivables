#!/usr/bin/env python3
"""The Vertibird door seat's guns, vanilla weapons cloned into the plugin for the seat to hand the player: the minigun
as a 5mm cannon and the grenade machinegun as a 25mm launcher. A seat gun takes no ammunition, so it neither runs dry
nor reloads, it cannot be dropped, it carries no worth or modification slots, and its condition is too deep to wear
out over a flight. It keeps the donor's weight and damage: recoil mods work a gun's kick out from them. Its shot is
the donor's flown faster: a tracer's hit is instant and a slow one trails behind a gun that a craft carries sideways,
a grenade lobbed from the air at the donor's pace drops short of what it is aimed at. Safe to rerun."""
import json
import struct
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from add_hopper_records import find_record, subrecords  # noqa: E402
from make_esp import build_esp, manifest_records, update_metadata  # noqa: E402

MANIFEST = ROOT / 'tools/esp_manifest.json'
ESM = Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/FalloutNV.esm')
#ammunition, repair list, modification slots and their models stay with the donor
DROPPED = {'NAM0', 'REPL', 'WMI1', 'WMI2', 'WMI3', 'WNM1', 'WNM2', 'WNM3', 'MWD1', 'MWD2', 'MWD3', 'SCRI', 'BIPL'}
CANNOT_DROP = 0x08
FLAGS1 = 12
MIN_SPREAD = 16
SPREAD = 20
PROJECTILE = 36
FIRE_RATE = 64
HEALTH = 2000000
SPEED = 8
#donor, editor id, form id and name of the gun, then of its shot with the donor's speed and its own in game units a
#second, then the dnam floats the seat's gun differs from its donor in
GUNS = (
    #the donor's tracer flies 7000: at a craft's 1500 across the line of fire it trails two degrees at 45000, not twelve
    {'donor': 0x0000433F, 'editor_id': 'DrvVertibirdDoorGun', 'form_id': 0x01000E0F, 'name': '5mm Door Cannon',
     'shot_donor': 0x00031DE8, 'shot_editor_id': 'DrvVertibirdDoorTracer', 'shot_form_id': 0x01000E10,
     'shot_speed': (7000.0, 45000.0), 'dnam': {}},
    #half the donor's three rounds a second, thrown straight: the launcher is the slow gun of the pair
    {'donor': 0x00090A6A, 'editor_id': 'DrvVertibirdDoorLauncher', 'form_id': 0x01000E11, 'name': '25mm Door Launcher',
     'shot_donor': 0x00096C98, 'shot_editor_id': 'DrvVertibirdDoorGrenade', 'shot_form_id': 0x01000E12,
     'shot_speed': (2000.0, 3500.0), 'dnam': {FIRE_RATE: 1.5, MIN_SPREAD: 0.5, SPREAD: 0.0}},
)


def donor(signature, form_id):
    data = ESM.read_bytes()
    record = find_record(data, signature, form_id)
    body = record[24:]
    if struct.unpack_from('<I', record, 8)[0] & 0x00040000:
        size = struct.unpack_from('<I', body, 0)[0]
        body = zlib.decompress(body[4:])
        assert len(body) == size
    return subrecords(signature + struct.pack('<IIIIHH', len(body), 0, form_id, 0, 0x0F, 0) + body)


def entry(kind, value):
    """the manifest's own rule: printable text that ends at its only terminator is text"""
    if all(byte == 0 or 0x20 <= byte <= 0x7E for byte in value) and b'\0' not in value[:-1]:
        return {'type': kind, 'text': value.decode('ascii')}
    return {'type': kind, 'hex': value.hex()}


def record(gun):
    values = []
    for name, value in donor(b'WEAP', gun['donor']):
        kind = name.decode('ascii')
        if kind in DROPPED:
            continue
        if kind == 'EDID':
            value = gun['editor_id'].encode() + b'\0'
        elif kind == 'FULL':
            value = gun['name'].encode() + b'\0'
        elif kind == 'DATA':
            worth, health, weight, damage, clip = struct.unpack('<iifhB', value)
            value = struct.pack('<iifhB', 0, HEALTH, weight, damage, clip)
        elif kind == 'DNAM':
            value = bytearray(value)
            value[FLAGS1] |= CANNOT_DROP
            assert struct.unpack_from('<I', value, PROJECTILE)[0] == gun['shot_donor']
            struct.pack_into('<I', value, PROJECTILE, gun['shot_form_id'])
            for offset, number in gun['dnam'].items():
                struct.pack_into('<f', value, offset, number)
            value = bytes(value)
        values.append(entry(kind, value))
    return {'signature': 'WEAP', 'form_id': f'{gun["form_id"]:08X}', 'flags': '00000000', 'revision': '00000000',
            'version': 15, 'unknown': 0, 'subrecords': values, 'editor_id': gun['editor_id']}


def shot(gun):
    values = []
    was, flies = gun['shot_speed']
    for name, value in donor(b'PROJ', gun['shot_donor']):
        kind = name.decode('ascii')
        if kind == 'EDID':
            value = gun['shot_editor_id'].encode() + b'\0'
        elif kind == 'DATA':
            value = bytearray(value)
            assert struct.unpack_from('<f', value, SPEED)[0] == was
            struct.pack_into('<f', value, SPEED, flies)
            value = bytes(value)
        values.append(entry(kind, value))
    return {'signature': 'PROJ', 'form_id': f'{gun["shot_form_id"]:08X}', 'flags': '00000000', 'revision': '00000000',
            'version': 15, 'unknown': 0, 'subrecords': values, 'editor_id': gun['shot_editor_id']}


def place(manifest, signature, made):
    by_editor = {item.get('editor_id'): item for item in manifest_records(manifest)}
    taken = {int(item['form_id'], 16): item for item in manifest_records(manifest)}
    old = by_editor.get(made['editor_id'])
    if old:
        assert old['form_id'] == made['form_id'] and old['signature'] == signature, \
            f'{made["editor_id"]} exists as {old["form_id"]}'
        old.clear()
        old.update(made)
        return
    form_id = int(made['form_id'], 16)
    assert form_id not in taken, f'form id {form_id:08X} is taken by {taken[form_id].get("editor_id")}'
    next(group for group in manifest['groups'] if group['signature'] == signature)['records'].append(made)


def main():
    manifest = json.loads(MANIFEST.read_text(encoding='utf-8'))
    for gun in GUNS:
        made = record(gun)
        place(manifest, 'WEAP', made)
        place(manifest, 'PROJ', shot(gun))
        print(f'{gun["editor_id"]} {gun["form_id"]:08X} "{gun["name"]}" firing {gun["shot_editor_id"]} '
              f'{gun["shot_form_id"]:08X} at {gun["shot_speed"][1]:.0f}, {len(made["subrecords"])} subrecords')
    update_metadata(manifest)
    MANIFEST.write_text(json.dumps(manifest, indent='\t') + '\n', encoding='utf-8')
    (ROOT / 'dist/New Vegas Drivables.esm').write_bytes(build_esp(manifest))
    print(f'record_count {manifest["record_count"]}, sha256 {manifest["expected_sha256"]}')


if __name__ == '__main__':
    main()
