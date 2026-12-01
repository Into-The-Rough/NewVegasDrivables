"""Author the named hitching rails, their form lists and their persistent world references."""
import json
import math
import struct
from copy import deepcopy
from pathlib import Path

from make_esp import build_esp, manifest_records, update_metadata, write_atomic

ROOT = Path(__file__).resolve().parents[1]
POST_BASE = 0x01000C32
BASE_LIST = 0x01000C76
RAIL_LIST = 0x01000C77
WASTELAND = 0xDA726
WASTELAND_PERSISTENT = 0x846EA
#centre x, y and yaw as placed in game, z as settled on the lower post
RAILS = (
    (0x01000C78, 0x01000C81, 'Goodsprings', 'Goodsprings', (-68510.3, 3803.9, 8350.0, 84.2)),
    (0x01000C79, 0x01000C82, 'Novac', 'Novac', (20115.2, -33198.6, 6920.4, 18.8)),
    (0x01000C7A, 0x01000C83, 'TradingPost188', '188', (31691.7, 32307.6, 5467.3, 179.8)),
    (0x01000C7B, 0x01000C84, 'MojaveOutpost', 'Mojave Outpost', (-84643.0, -101160.1, 11006.0, 323.4)),
    (0x01000C7C, 0x01000C85, 'Primm', 'Primm', (-53810.7, -51627.6, 5806.0, 268.1)),
    (0x01000C7D, 0x01000C86, 'FreesideEastGate', 'Freeside East Gate', (-9865.3, 102249.6, 4322.5, 327.6)),
    (0x01000C7E, 0x01000C87, 'CampMcCarran', 'Camp McCarran', (-19588.7, 75725.5, 4340.1, 93.1)),
    (0x01000C7F, 0x01000C88, 'CrimsonCaravan', 'Crimson Caravan', (-1112.0, 106967.7, 4350.0, 274.6)),
    (0x01000C80, 0x01000C89, 'Westside', 'Westside', (-41853.0, 111196.7, 4342.0, 93.0)),
)


def sub(kind, data):
    return {'type': kind, 'hex': data.hex()}


def text(kind, value):
    return {'type': kind, 'text': value + '\0'}


def lnam(fid):
    return sub('LNAM', struct.pack('<I', fid))


def form_list(fid, name, members):
    return {'signature': 'FLST', 'form_id': f'{fid:08X}', 'editor_id': name,
            'flags': '00000000', 'revision': '00000000', 'version': 15, 'unknown': 0,
            'subrecords': [text('EDID', name)] + [lnam(m) for m in members]}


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

    post = records[POST_BASE]
    assert post['editor_id'] == 'DrvHorseHitchingPost'
    bases = []
    for base_id, _, key, label, _ in RAILS:
        name = 'DrvHorseHitchingPost' + key
        claim(base_id, name)
        base = deepcopy(post)
        base.update(form_id=f'{base_id:08X}', editor_id=name)
        base['subrecords'] = [text('EDID', name) if s['type'] == 'EDID'
                              else text('FULL', f'{label} Hitching Post') if s['type'] == 'FULL'
                              else s for s in base['subrecords']]
        place('ACTI', base)
        bases.append(base_id)

    claim(BASE_LIST, 'DrvHorseHitchingPostBases')
    claim(RAIL_LIST, 'DrvHorseHitchingRails')
    place('FLST', form_list(BASE_LIST, 'DrvHorseHitchingPostBases', [POST_BASE] + bases))
    place('FLST', form_list(RAIL_LIST, 'DrvHorseHitchingRails', [r[1] for r in RAILS]))

    persistent = records[WASTELAND_PERSISTENT]['children'][0]['groups'][0]['records']
    for base_id, ref_id, key, _, (x, y, z, yaw) in RAILS:
        name = f'DrvHitchingRail{key}REF'
        claim(ref_id, name)
        reference = {'signature': 'REFR', 'form_id': f'{ref_id:08X}', 'editor_id': name,
                     'flags': '00000400', 'revision': '00000000', 'version': 15, 'unknown': 0,
                     'subrecords': [text('EDID', name), sub('NAME', struct.pack('<I', base_id)),
                                    sub('DATA', struct.pack('<6f', x, y, z, 0.0, 0.0, math.radians(yaw)))]}
        persistent[:] = [r for r in persistent if r['form_id'] != reference['form_id']]
        persistent.append(reference)
        records[ref_id] = reference
    update_metadata(manifest)


def main():
    path = ROOT / 'tools/esp_manifest.json'
    manifest = json.loads(path.read_text())
    apply(manifest)
    write_atomic(path, (json.dumps(manifest, indent='\t') + '\n').encode())
    write_atomic(ROOT / 'dist/New Vegas Drivables.esm', build_esp(manifest))
    print(f'authored {len(RAILS)} hitching rails, their named bases and two form lists')


if __name__ == '__main__':
    main()
