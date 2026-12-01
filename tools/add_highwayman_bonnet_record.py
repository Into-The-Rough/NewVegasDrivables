#!/usr/bin/env python3
"""Add only the Highwayman bonnet MSTT to an existing ESP manifest."""

import argparse
import copy
import json
import struct
from pathlib import Path
from make_esp import DEFAULT_MANIFEST, manifest_records, update_metadata, write_atomic

FORM_ID = '01000B98'


def add(manifest):
    records = list(manifest_records(manifest))
    donor = next(r for r in records if r.get('editor_id') == 'DrvHighwaymanDoorLeft')
    record = copy.deepcopy(donor)
    record['form_id'] = FORM_ID
    record['editor_id'] = 'DrvHighwaymanBonnet'
    record['subrecords'] = [
        {'type': 'EDID', 'text': 'DrvHighwaymanBonnet\0'},
        {'type': 'OBND', 'hex': struct.pack('<6h', -45, -50, -8, 45, 50, 8).hex()},
        {'type': 'MODL', 'text': 'drivables\\highwayman\\highwayman_bonnetprop.nif\0'},
        {'type': 'DATA', 'text': '\0'},
    ]
    existing = next((r for r in records if r['form_id'] == FORM_ID), None)
    if existing:
        assert existing.get('editor_id') == record['editor_id'], 'bonnet FormID is already owned by another record'
        existing.update(record)
        update_metadata(manifest)
        return
    group = next(g for g in manifest['groups'] if g['signature'] == 'MSTT')
    group['records'].append(record)
    group['records'].sort(key=lambda r: int(r['form_id'],16))
    update_metadata(manifest)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--manifest', type=Path, default=DEFAULT_MANIFEST)
    args = parser.parse_args()
    manifest = json.loads(args.manifest.read_text())
    add(manifest)
    write_atomic(args.manifest, (json.dumps(manifest, indent='\t')+'\n').encode())
    print('Highwayman bonnet MSTT', FORM_ID)
