"""Author the Gibson scrapyard car crusher: its four bases and their persistent world references."""
import json
import math
import struct
from pathlib import Path

from make_esp import build_esp, manifest_records, update_metadata, write_atomic

ROOT = Path(__file__).resolve().parents[1]
WASTELAND_PERSISTENT = 0x846EA
#the press stands on the west end of Gibson's driveway against her yard gate, its bed running east to west
PRESS = (24952.0, -20500.0, 6408.0, 270.0)
BED_TOP = 6.0
HEAD_REST = 500.0
BASES = (
    (0x01000FA0, 'STAT', 'DrvCrusherFrame', None, 'drivables\\crusher\\frame.nif', (-257, -380, -60, 257, 344, 1100)),
    (0x01000FA1, 'STAT', 'DrvCrusherHead', None, 'drivables\\crusher\\head.nif', (-190, -285, 0, 190, 285, 600)),
    (0x01000FA2, 'ACTI', 'DrvCrusherControls', 'Car Crusher', 'clutter\\ControlPanel\\ControlPanel.NIF', (-59, -31, 0, 59, 31, 171)),
    (0x01000FA3, 'STAT', 'DrvCrushedCar', None, 'drivables\\crusher\\crushed_car.nif', (-274, -104, 0, 278, 105, 106)),
)
x, y, z, yaw = PRESS
REFS = (
    (0x01000FA8, 0x01000FA0, 'DrvCrusherFrameREF', (x, y, z, yaw), False),
    (0x01000FA9, 0x01000FA1, 'DrvCrusherHeadREF', (x, y, z + BED_TOP + HEAD_REST, yaw), False),
    (0x01000FAA, 0x01000FA2, 'DrvCrusherControlsREF', (25230.0, -20840.0, 6400.0, 0.0), False),
    (0x01000FAB, 0x01000FA3, 'DrvCrushedCarREF', (x, y, z + BED_TOP, 0.0), True),
)
PERSISTENT = 0x400
INITIALLY_DISABLED = 0x800


def sub(kind, data):
    return {'type': kind, 'hex': data.hex()}


def text(kind, value):
    return {'type': kind, 'text': value + '\0'}


def apply(manifest):
    records = {int(r['form_id'], 16): r for r in manifest_records(manifest)}

    def claim(fid, name):
        old = records.get(fid)
        if old and old.get('editor_id') != name:
            raise ValueError(f'occupied form id {fid:08X}')

    def place(group_signature, record):
        group = next(g for g in manifest['groups'] if g['signature'] == group_signature)['records']
        group[:] = [r for r in group if r['form_id'] != record['form_id']]
        group.append(record)
        records[int(record['form_id'], 16)] = record

    for fid, signature, name, full, model, bounds in BASES:
        claim(fid, name)
        subrecords = [text('EDID', name), sub('OBND', struct.pack('<6h', *bounds))]
        if full:
            subrecords.append(text('FULL', full))
        subrecords.append(text('MODL', model))
        place(signature, {'signature': signature, 'form_id': f'{fid:08X}', 'editor_id': name, 'flags': '00000000',
                          'revision': '00000000', 'version': 15, 'unknown': 0, 'subrecords': subrecords})

    persistent = records[WASTELAND_PERSISTENT]['children'][0]['groups'][0]['records']
    for fid, base, name, (px, py, pz, angle), disabled in REFS:
        claim(fid, name)
        flags = PERSISTENT | (INITIALLY_DISABLED if disabled else 0)
        reference = {'signature': 'REFR', 'form_id': f'{fid:08X}', 'editor_id': name,
                     'flags': f'{flags:08X}', 'revision': '00000000', 'version': 15, 'unknown': 0,
                     'subrecords': [text('EDID', name), sub('NAME', struct.pack('<I', base)),
                                    sub('DATA', struct.pack('<6f', px, py, pz, 0.0, 0.0, math.radians(angle)))]}
        persistent[:] = [r for r in persistent if r['form_id'] != reference['form_id']]
        persistent.append(reference)
        records[fid] = reference
    update_metadata(manifest)


def main():
    path = ROOT / 'tools/esp_manifest.json'
    manifest = json.loads(path.read_text())
    apply(manifest)
    write_atomic(path, (json.dumps(manifest, indent='\t') + '\n').encode())
    write_atomic(ROOT / 'dist/New Vegas Drivables.esm', build_esp(manifest))
    print(f'authored the car crusher: {len(BASES)} bases, {len(REFS)} references')


if __name__ == '__main__':
    main()
