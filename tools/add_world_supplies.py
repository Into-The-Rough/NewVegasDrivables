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
VENDOR_JERRYCAN = 0x0147B4A7
VENDOR_JERRYCAN_CHANCE = 0x0147B4A8
VENDOR_COOLANT = 0x0147B4A9
VENDOR_COOLANT_CHANCE = 0x0147B4AA
JERRYCAN_LOOT = 0x0147B4AB
JERRYCAN_LOOT_CHANCE = 0x0147B4AC
JERRYCAN_LOOT_CHANCE_NONE = 40.0
RECIPE_JERRYCAN_REFINED = 0x0147B4AD
RECIPE_JERRYCAN_BIOFUEL = 0x0147B4AE
WASTELAND_PERSISTENT = 0x846EA
#non-respawning, one or two per site across early, mid and late routes
JERRYCANS = (
    (0x0147B4AF, 'GoodspringsA', (-68050.0, 2920.0, 8376.0)),
    (0x0147B4B0, 'GoodspringsB', (-68585.0, 4415.0, 8360.0)),
    (0x0147B4B1, 'JeanSkyDiving', (-53260.0, -17020.0, 6460.0)),
    (0x0147B4B2, 'PrimmGasA', (-56240.0, -51620.0, 5816.0)),
    (0x0147B4B3, 'PrimmGasB', (-56180.0, -51820.0, 5816.0)),
    (0x0147B4B4, 'MojaveOutpost', (-83820.0, -103640.0, 11016.0)),
    (0x0147B4B5, 'Nipton', (-34280.0, -95060.0, 6856.0)),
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
    (JERRYCAN, 'DrvJerrycan', 300, JERRYCANS),
    (COOLANT, 'DrvReactorCoolant', 500, COOLANTS),
)
LOOT_LISTS = (
    (COOLANT_LOOT, 'DrvCoolantLoot', COOLANT_LOOT_CHANCE, 'DrvCoolantLootChance', COOLANT, COOLANT_LOOT_CHANCE_NONE),
    (JERRYCAN_LOOT, 'DrvJerrycanLoot', JERRYCAN_LOOT_CHANCE, 'DrvJerrycanLootChance', JERRYCAN, JERRYCAN_LOOT_CHANCE_NONE),
    (VENDOR_JERRYCAN, 'DrvVendorJerrycan', VENDOR_JERRYCAN_CHANCE, 'DrvVendorJerrycanChance', JERRYCAN, 0.0),
    (VENDOR_COOLANT, 'DrvVendorCoolant', VENDOR_COOLANT_CHANCE, 'DrvVendorCoolantChance', COOLANT, 0.0),
)
#skillAV: 39 repair, 44 survival; categories: 0013B2C1 workbench, 0013B2C0 campfire; subcategory: 0013E11B misc
RECIPES = (
    (RECIPE_JERRYCAN_REFINED, 'DrvRecipeJerrycanRefined', 'Jerry Can (Refined Fuel)',
     (39, 30, 0x0013B2C1, 0x0013E11B),
     ((0x00029371, 50), (0x00022105, 1), (0x00031944, 1)),
     JERRYCAN, 1),
    (RECIPE_JERRYCAN_BIOFUEL, 'DrvRecipeJerrycanBiofuel', 'Jerry Can (Biofuel)',
     (44, 45, 0x0013B2C0, 0x0013E11B),
     ((0x000E9AD1, 4), (0x000151A3, 2), (0x00022105, 1), (0x00031944, 1)),
     JERRYCAN, 1),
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


def upsert(manifest, records, new):
    fid = int(new['form_id'], 16)
    old = records.get(fid)
    if old and old['signature'] != new['signature']:
        raise ValueError(f'occupied form id {fid:08X}')
    target = group(manifest, new['signature'])['records']
    target[:] = [r for r in target if r['form_id'] != new['form_id']]
    target.append(new)
    records[fid] = new


def loot_records(manifest, records):
    #each sub-list rolls its chance none from a global so the plugin can drive it live from the ini
    for loot_id, loot_edid, chance_id, chance_edid, item_id, chance_none in LOOT_LISTS:
        chance = record('GLOB', chance_id, chance_edid,
                        [sub('FNAM', b'f'), sub('FLTV', struct.pack('<f', chance_none))])
        loot = record('LVLI', loot_id, loot_edid,
                      [sub('OBND', bytes(12)), sub('LVLD', bytes([int(chance_none)])), sub('LVLF', bytes([0])),
                       sub('LVLG', struct.pack('<I', chance_id)),
                       sub('LVLO', struct.pack('<hHIhH', 1, 0, item_id, 1, 0))])
        upsert(manifest, records, chance)
        upsert(manifest, records, loot)


def recipe_records(manifest, records):
    for rid, edid, full, data_args, inputs, out_item, out_qty in RECIPES:
        subs = [text('FULL', full), sub('DATA', struct.pack('<iIII', *data_args))]
        for item_id, qty in inputs:
            subs.append(sub('RCIL', struct.pack('<I', item_id)))
            subs.append(sub('RCQY', struct.pack('<I', qty)))
        subs.append(sub('RCOD', struct.pack('<I', out_item)))
        subs.append(sub('RCQY', struct.pack('<I', out_qty)))
        upsert(manifest, records, record('RCPE', rid, edid, subs))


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
    recipe_records(manifest, records)
    update_metadata(manifest)


def main():
    path = ROOT / 'tools/esp_manifest.json'
    manifest = json.loads(path.read_text())
    apply(manifest)
    write_atomic(path, (json.dumps(manifest, indent='\t') + '\n').encode())
    write_atomic(ROOT / 'dist/New Vegas Drivables.esm', build_esp(manifest))
    for _, editor_id, value, cans in SUPPLIES:
        print(f'{editor_id} value {value}, {len(cans)} loose cans placed')
    for _, loot_edid, _, chance_edid, _, chance_none in LOOT_LISTS:
        print(f'{loot_edid} sub-list, chance none {chance_none:.0f} from {chance_edid}')
    for _, edid, full, _, _, _, _ in RECIPES:
        print(f'{edid}: {full}')


if __name__ == '__main__':
    main()
