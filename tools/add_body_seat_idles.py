#!/usr/bin/env python3
"""Seat clips a real body can hold, for the passenger seats whose clip leaves the root to the standing pose: a copy of
the clip that owns Bip01 NonAccum where the clip keys it, its own idle record, and the seats pointed at it. A copy of
the passenger plays its clip alone, so it sits as before. The source clips stay as they are, drivers are posed on them.
Safe to rerun."""
import copy
import json
import os
import re
import sys
from pathlib import Path

#pyffi writes its string table through set(), so pin hashing before the schema loads
if __name__ == '__main__' and os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from make_esp import build_esp, manifest_records, update_metadata  # noqa: E402
from own_pillion_root import ANIMS, NODE, ROOT_PRIORITY, load, own_root, shape  # noqa: E402

MANIFEST = ROOT / 'tools/esp_manifest.json'
CONFIG = ROOT / 'config/NewVegasDrivables.ini'
FOLDER = 'Characters\\_male\\IdleAnims\\Drivables\\'
#donor idle, its low form id, the seat clip's stem, the new idle and its form id
SEATS = (
    ('DrvChariotPassengerIdle', 0xC13, 'SpecialIdle_DrvChariotPassengerSeat', 'DrvChariotPassengerSeatIdle', 0x01000E0D),
    ('DrvGolfCartDriverIdle', 0xB48, 'SpecialIdle_DrvGolfCartSeat', 'DrvGolfCartSeatIdle', 0x01000E0E),
)
SEAT_KEY = re.compile(r'^(sPassenger[23]?IdleID)=([0-9A-Fa-f]+)\s*$')


def text(record, kind):
    return next(sub['text'] for sub in record['subrecords'] if sub['type'] == kind).rstrip('\0')


def seat_clip(source, stem):
    data = load(source)
    sequence = data.roots[0]
    before = shape(sequence)
    sequence.name = stem.encode()
    own_root(sequence)
    path = ANIMS / (stem + '.kf')
    with open(path, 'wb') as stream:
        data.write(stream)
    after = load(path).roots[0]
    assert after.name == stem.encode() and shape(after) == before, f'{path.name} changed beyond its name and root'
    root = next(link for link in after.controlled_blocks if link.get_node_name() == NODE)
    assert root.priority == ROOT_PRIORITY
    return root.interpolator.translation


def seat_record(donor, stem, editor_id, form_id):
    record = copy.deepcopy(donor)
    record['form_id'] = f'{form_id:08X}'
    record['editor_id'] = editor_id
    for sub in record['subrecords']:
        if sub['type'] == 'EDID':
            sub['text'] = editor_id + '\0'
        if sub['type'] == 'MODL':
            sub['text'] = FOLDER + stem + '.kf\0'
    return record


def point_seats(moves):
    """Every passenger seat on a donor idle takes the seat idle, a driver or body idle key is never touched."""
    lines = CONFIG.read_text(encoding='utf-8').split('\n')
    changed = 0
    for index, line in enumerate(lines):
        match = SEAT_KEY.match(line.rstrip('\r'))
        if not match or int(match.group(2), 16) not in moves:
            continue
        ending = '\r' if line.endswith('\r') else ''
        lines[index] = f'{match.group(1)}={moves[int(match.group(2), 16)]:06X}{ending}'
        changed += 1
    if changed:
        CONFIG.write_text('\n'.join(lines), encoding='utf-8')
    return changed


def main():
    manifest = json.loads(MANIFEST.read_text(encoding='utf-8'))
    by_editor = {item.get('editor_id'): item for item in manifest_records(manifest)}
    taken = {int(item['form_id'], 16): item for item in manifest_records(manifest)}
    idles = next(group for group in manifest['groups'] if group['signature'] == 'IDLE')['records']
    moves = {}
    for donor_id, low, stem, editor_id, form_id in SEATS:
        donor = by_editor[donor_id]
        assert int(donor['form_id'], 16) == 0x01000000 | low, donor['form_id']
        model = text(donor, 'MODL')
        assert model.lower().startswith(FOLDER.lower()), model
        at = seat_clip(ANIMS / model[len(FOLDER):], stem)
        record = seat_record(donor, stem, editor_id, form_id)
        old = by_editor.get(editor_id)
        if old:
            assert old['form_id'] == record['form_id'] and old['signature'] == 'IDLE', f'{editor_id} exists as {old["form_id"]}'
            old.clear()
            old.update(record)
        else:
            assert form_id not in taken, f'form id {form_id:08X} is taken by {taken[form_id].get("editor_id")}'
            idles.append(record)
        moves[low] = form_id & 0xFFFFFF
        print(f'{editor_id} {form_id:08X} on {stem}.kf, root at {at.x:.2f}/{at.y:.2f}/{at.z:.2f} priority {ROOT_PRIORITY}')
    update_metadata(manifest)
    MANIFEST.write_text(json.dumps(manifest, indent='\t') + '\n', encoding='utf-8')
    (ROOT / 'dist/New Vegas Drivables.esm').write_bytes(build_esp(manifest))
    print(f'{point_seats(moves)} passenger seats pointed at their seat idles, record_count {manifest["record_count"]}, '
          f'sha256 {manifest["expected_sha256"]}')


if __name__ == '__main__':
    main()
