"""Make horse bases friends with Mojave wildlife without overriding wildlife records."""
import json
import struct
from pathlib import Path

from make_esp import build_esp, manifest_blob_records, manifest_records, update_metadata, write_atomic

ROOT = Path(__file__).resolve().parents[1]
FACTION = 0x01000CF4
EDITOR_ID = 'DrvHorseWildlifeFaction'
FRIEND = 3
WILDLIFE = (
    0x00021471, 0x00021472, 0x00021474, 0x00021475, 0x00021478, 0x00021479,
    0x0002147A, 0x0009189D, 0x000E603A, 0x000E60E2, 0x0011B9B3, 0x00140DAE,
    0x001466BD, 0x0014823D, 0x0014F3F5, 0x0014F3F6, 0x0014F3F7, 0x0014F3F8,
    0x0014F3F9, 0x0014F3FA, 0x0014F3FB, 0x0014F422, 0x0014F446,
)


def apply(manifest):
    records = {int(r['form_id'], 16): r for r in manifest_records(manifest)}
    assert FACTION not in {fid for _, fid in manifest_blob_records(manifest)}
    old = records.get(FACTION)
    assert not old or old.get('editor_id') == EDITOR_ID, f'occupied {FACTION:08X}'
    groups = manifest['groups']
    group = next((g for g in groups if g['signature'] == 'FACT'), None)
    if group is None:
        group = {'signature': 'FACT', 'header_hex': (b'FACT' + bytes(12)).hex(), 'records': []}
        groups.append(group)
    #native load finalization at 0x464cba makes friend/ally reactions reciprocal
    record = dict(signature='FACT', form_id=f'{FACTION:08X}', editor_id=EDITOR_ID,
                  flags='00000000', revision='00000000', version=15, unknown=0,
                  subrecords=[{'type': 'EDID', 'text': EDITOR_ID + '\0'},
                              {'type': 'FULL', 'text': 'Horse Wildlife Friendship\0'},
                              *({'type': 'XNAM', 'hex': struct.pack('<Iii', fid, 0, FRIEND).hex()} for fid in WILDLIFE),
                              {'type': 'DATA', 'hex': struct.pack('<I', 1).hex()}])
    if old:
        assert old in group['records']
        group['records'][group['records'].index(old)] = record
    else:
        group['records'].append(record)
    membership = struct.pack('<Ib3x', FACTION, 0).hex()
    changed = 0
    for horse in records.values():
        if horse['signature'] != 'CREA' or not horse.get('editor_id', '').startswith('DrvHorse'):
            continue
        subs = horse['subrecords']
        existing = [s for s in subs if s['type'] == 'SNAM' and s.get('hex', '')[:8] == membership[:8]]
        if existing:
            assert len(existing) == 1 and existing[0]['hex'] == membership
            continue
        at = next(i for i, s in enumerate(subs) if s['type'] == 'ACBS') + 1
        while at < len(subs) and subs[at]['type'] == 'SNAM':
            at += 1
        subs.insert(at, {'type': 'SNAM', 'hex': membership})
        changed += 1
    update_metadata(manifest)
    return changed


if __name__ == '__main__':
    path = ROOT / 'tools/esp_manifest.json'
    manifest = json.loads(path.read_text())
    changed = apply(manifest)
    write_atomic(path, (json.dumps(manifest, indent='\t') + '\n').encode())
    write_atomic(ROOT / 'dist/New Vegas Drivables.esm', build_esp(manifest))
    print(f'Added wildlife friendship to {changed} horse bases; no deployment.')
