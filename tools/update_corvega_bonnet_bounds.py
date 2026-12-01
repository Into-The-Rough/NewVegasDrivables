#!/usr/bin/env python3
"""Patch only the existing bonnet's OBND; preserve record identity and all other bytes."""

import argparse
import hashlib
import json
import math
import struct
from pathlib import Path

from build_corvega_bonnet import PROP, ROOT
from build_vehicle_onebody import load
from make_esp import build_esp, manifest_records, value_bytes, write_atomic

FORM_ID = 0x01000B24


def bounds():
    root = load(PROP).roots[0]
    vertices = [v for s in root.children if getattr(s, 'data', None) for v in s.data.vertices]
    return struct.pack('<6h', *[math.floor(min(getattr(v,a) for v in vertices)) for a in 'xyz'],
                       *[math.ceil(max(getattr(v,a) for v in vertices)) for a in 'xyz'])


def patch_esp(data, replacement):
    found = []
    def walk(start, end):
        while start < end:
            assert start+24 <= end
            signature, size = struct.unpack_from('<4sI', data, start)
            stop = start+size if signature == b'GRUP' else start+24+size
            assert start+24 <= stop <= end
            if signature == b'GRUP':
                walk(start+24, stop)
            elif struct.unpack_from('<I', data, start+12)[0] == FORM_ID:
                assert signature == b'CONT'
                assert not struct.unpack_from('<I', data, start+8)[0] & 0x40000
                offset, fields = start+24, {}
                while offset < stop:
                    kind, length = struct.unpack_from('<4sH', data, offset)
                    assert offset+6+length <= stop and kind != b'XXXX'
                    fields[kind] = (offset+6, data[offset+6:offset+6+length])
                    offset += 6+length
                assert fields[b'EDID'][1] == b'DrvCorvegaHood\0'
                assert fields[b'MODL'][1] == b'drivables\\corvega\\corvega_hoodprop.nif\0'
                assert len(fields[b'OBND'][1]) == len(replacement) == 12
                found.append(fields[b'OBND'][0])
            start = stop
        assert start == end
    walk(0, len(data))
    assert len(found) == 1
    at = found[0]
    return data[:at]+replacement+data[at+12:]


def patch_manifest(manifest, replacement):
    record = next(r for r in manifest_records(manifest) if int(r['form_id'],16) == FORM_ID)
    assert record['signature'] == 'CONT' and record['editor_id'] == 'DrvCorvegaHood'
    field = next(s for s in record['subrecords'] if s['type'] == 'OBND')
    assert len(value_bytes(field)) == 12
    field.clear(); field.update(type='OBND', hex=replacement.hex())
    manifest.pop('expected_sha256', None)
    manifest['expected_sha256'] = hashlib.sha256(build_esp(manifest)).hexdigest()


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--manifest', type=Path, default=ROOT/'tools/esp_manifest.json')
    parser.add_argument('--esp', type=Path, default=ROOT/'dist/New Vegas Drivables.esm')
    args = parser.parse_args()
    replacement = bounds()
    manifest = json.loads(args.manifest.read_text())
    patch_manifest(manifest, replacement)
    data = patch_esp(args.esp.read_bytes(), replacement)
    write_atomic(args.manifest, (json.dumps(manifest,indent='\t')+'\n').encode())
    write_atomic(args.esp, data)
    print('Corvega existing CONT bounds:', struct.unpack('<6h',replacement))
