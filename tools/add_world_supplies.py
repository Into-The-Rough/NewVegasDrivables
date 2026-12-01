#!/usr/bin/env python3
"""Supply can prices and the rare loose cans: jerry cans at mid and late route stations and yards, reactor coolant at the reactor-driven finds and sites."""

import json
import math
import struct
from pathlib import Path

from make_esp import build_esp, manifest_records, update_metadata, write_atomic

ROOT = Path(__file__).resolve().parents[1]
JERRYCAN = 0x01000AE2
COOLANT = 0x01000C9F
COOLANT_LOOT = 0x01000D70
COOLANT_LOOT_CHANCE = 0x01000D71
COOLANT_LOOT_CHANCE_NONE = 60.0
WASTELAND_PERSISTENT = 0x846EA
#non-respawning, one or two per site, nothing on the early route out of goodsprings
JERRYCANS = (
    (0x01000D30, 'NovacStationA', (22468.0, -35118.0, 6989.3)),
    (0x01000D31, 'NovacStationB', (22590.0, -35044.0, 6989.3)),
    (0x01000D32, 'ElDorado', (40927.0, -376.0, 5360.3)),
    (0x01000D33, 'GrubGulp', (7670.0, 59478.0, 4216.3)),
    (0x01000D34, 'TradingPost188', (29701.0, 33012.0, 5510.5)),
    (0x01000D35, 'QuarryJunctionA', (-33638.0, 16666.0, 5704.3)),
    (0x01000D36, 'QuarryJunctionB', (-34222.0, 16914.0, 5703.2)),
    (0x01000D37, 'Sloan', (-29038.0, 9052.0, 6152.3)),
    (0x01000D38, 'SamsonPlantA', (-30652.6, 47950.6, 4283.8)),
    (0x01000D39, 'SamsonPlantB', (-30728.5, 48665.2, 4304.0)),
    (0x01000D3A, 'NellisFuelTankA', (35808.0, 146143.0, 4347.3)),
    (0x01000D3B, 'NellisFuelTankB', (35294.0, 146251.0, 4347.3)),
)
#one beside each reactor-driven find (corvega, patrol cars, desoto, vertibird, street cleaner, bucket loaders) and at the reactor sites
COOLANTS = (
    (0x01000D60, 'Junction15Corvega', (-19791.8, 27921.5, 4364.0)),
    (0x01000D61, 'ElDoradoCleaner', (33161.2, 16802.2, 4603.4)),
    (0x01000D62, 'QuarryNorthLoader', (-35667.4, 20118.3, 6200.5)),
    (0x01000D63, 'QuarryWestLoader', (-40881.5, 15951.9, 5701.7)),
    (0x01000D64, 'SloanEastLoader', (-23852.7, 17338.4, 5913.3)),
    (0x01000D65, 'HeliosGate', (22041.7, -8629.5, 5479.1)),
    (0x01000D66, 'HeliosEastLoader', (33623.3, -7945.9, 6143.2)),
    (0x01000D67, 'GypsumLoader', (39659.2, 82669.6, 4092.4)),
    (0x01000D68, 'BlackMountain', (3463.5, 7221.5, 9144.5)),
    (0x01000D69, 'Searchlight', (27332.0, -99548.0, 6790.1)),
    (0x01000D6A, 'SearchlightPatrolCar', (29772.0, -95800.0, 7052.6)),
    (0x01000D6B, 'HighwayPatrolCar', (-65400.9, -73467.8, 5266.1)),
    (0x01000D6C, 'HorowitzDeSoto', (-46862.3, 129630.0, 4688.2)),
    (0x01000D6D, 'CrashedVertibird', (4802.4, -122665.2, 7451.1)),
)
#resting attitude in degrees as GetAngle reports it, from cans laid down by hand in game
ATTITUDES = {
    'SamsonPlantA': (91.11, 23.34, -168.35),
    'SamsonPlantB': (-89.53, 41.37, 175.17),
    'Junction15Corvega': (101.65, -16.03, 176.32),
    'ElDoradoCleaner': (78.4, 88.19, 168.73),
    'QuarryNorthLoader': (-87.53, -6.14, -169.26),
    'QuarryWestLoader': (90.09, 6.25, 176.81),
    'SloanEastLoader': (69.75, -1.12, 93.13),
    'HeliosGate': (-103.83, 86.8, -13.68),
    'HeliosEastLoader': (152.49, -81.97, -62.77),
    'GypsumLoader': (-106.05, -74.46, -169.78),
    'BlackMountain': (-88.34, 24.17, 139.7),
    'HighwayPatrolCar': (90.09, -24.66, 0.12),
    'HorowitzDeSoto': (89.94, -4.18, 0.12),
    'CrashedVertibird': (133.59, -30.94, 166.57),
}
SUPPLIES = (
    (JERRYCAN, 'DrvJerrycan', 1000, JERRYCANS),
    (COOLANT, 'DrvReactorCoolant', 500, COOLANTS),
)


def sub(kind, data):
    return {'type': kind, 'hex': data.hex()}


def text(kind, value):
    return {'type': kind, 'text': value + '\0'}


def record(signature, fid, editor_id, subrecords):
    return {'signature': signature, 'form_id': f'{fid:08X}', 'editor_id': editor_id, 'flags': '00000000',
            'revision': '00000000', 'version': 15, 'unknown': 0, 'subrecords': [text('EDID', editor_id)] + subrecords}


def group(manifest, signature):
    for entry in manifest['groups']:
        if entry.get('signature') == signature and 'records' in entry:
            return entry
    entry = {'signature': signature, 'header_hex': (signature.encode() + bytes(12)).hex(), 'records': []}
    manifest['groups'].append(entry)
    return entry


def loot_records(manifest, records):
    #the sub-list rolls its chance none from the global, so the plugin can drive it from the ini
    chance = record('GLOB', COOLANT_LOOT_CHANCE, 'DrvCoolantLootChance',
                    [sub('FNAM', b'f'), sub('FLTV', struct.pack('<f', COOLANT_LOOT_CHANCE_NONE))])
    loot = record('LVLI', COOLANT_LOOT, 'DrvCoolantLoot',
                  [sub('OBND', bytes(12)), sub('LVLD', bytes([int(COOLANT_LOOT_CHANCE_NONE)])), sub('LVLF', bytes([0])),
                   sub('LVLG', struct.pack('<I', COOLANT_LOOT_CHANCE)),
                   sub('LVLO', struct.pack('<hHIhH', 1, 0, COOLANT, 1, 0))])
    for new in (chance, loot):
        fid = int(new['form_id'], 16)
        old = records.get(fid)
        if old and old['signature'] != new['signature']:
            raise ValueError(f'occupied form id {fid:08X}')
        target = group(manifest, new['signature'])['records']
        target[:] = [r for r in target if r['form_id'] != new['form_id']]
        target.append(new)
        records[fid] = new


def apply(manifest):
    records = {int(r['form_id'], 16): r for r in manifest_records(manifest)}
    persistent = records[WASTELAND_PERSISTENT]['children'][0]['groups'][0]['records']
    for base, editor_id, value, cans in SUPPLIES:
        can = records[base]
        assert can['editor_id'] == editor_id
        for entry in can['subrecords']:
            if entry['type'] == 'DATA':
                _, weight = struct.unpack('<If', bytes.fromhex(entry['hex']))
                entry['hex'] = struct.pack('<If', value, weight).hex()
        for fid, key, (x, y, z) in cans:
            name = f'{editor_id}{key}REF'
            old = records.get(fid)
            if old and old['signature'] != 'REFR':
                raise ValueError(f'occupied form id {fid:08X}')
            reference = {'signature': 'REFR', 'form_id': f'{fid:08X}', 'editor_id': name,
                         'flags': '00000400', 'revision': '00000000', 'version': 15, 'unknown': 0,
                         'subrecords': [{'type': 'EDID', 'text': name + '\0'}, sub('NAME', struct.pack('<I', base)),
                                        sub('DATA', struct.pack('<6f', x, y, z, *map(math.radians, ATTITUDES.get(key, (0, 0, 0)))))]}
            persistent[:] = [r for r in persistent if r['form_id'] != reference['form_id']]
            persistent.append(reference)
            records[fid] = reference
    loot_records(manifest, records)
    update_metadata(manifest)


def main():
    path = ROOT / 'tools/esp_manifest.json'
    manifest = json.loads(path.read_text())
    apply(manifest)
    write_atomic(path, (json.dumps(manifest, indent='\t') + '\n').encode())
    write_atomic(ROOT / 'dist/New Vegas Drivables.esm', build_esp(manifest))
    for _, editor_id, value, cans in SUPPLIES:
        print(f'{editor_id} value {value}, {len(cans)} loose cans placed')
    print(f'DrvCoolantLoot sub-list, chance none {COOLANT_LOOT_CHANCE_NONE:.0f} from DrvCoolantLootChance')


if __name__ == '__main__':
    main()
