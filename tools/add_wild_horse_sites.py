"""Add an invisible travel anchor at each herd and the one non-respawning white horse."""
import json
import re
import struct
from pathlib import Path

from make_esp import manifest_records, manifest_blob_records, update_metadata, write_atomic, build_esp

ROOT = Path(__file__).resolve().parents[1]
ANCHORS = (0x01000CF0, 0x01000CF1, 0x01000CF2, 0x01000E0A, 0x01000E0B)
UNIQUE = 0x01000CF3


def sites():
    source = (ROOT / 'drivables/WildHorseSites.h').read_text()
    return [tuple(float(x.rstrip('f')) for x in match) for match in
            re.findall(r'\{\s*(-?[\d.]+f?),\s*(-?[\d.]+f?),\s*(-?[\d.]+f?)\s*\}', source)]


def herd_sizes():
    source = (ROOT / 'drivables/WildHorsePolicy.h').read_text()
    return [int(n) for n in re.search(r'kHerdSize\[kHerds\] = \{([\d, ]+)\}', source).group(1).split(',')]


def apply(manifest):
    records = {int(r['form_id'], 16): r for r in manifest_records(manifest)}
    occupied = {fid for _, fid in manifest_blob_records(manifest)}
    assert not occupied.intersection((*ANCHORS, UNIQUE))
    positions = sites()
    sizes = herd_sizes()
    assert len(sizes) == len(ANCHORS) and len(positions) == sum(sizes) + 1
    target = records[0x846EA]['children'][0]['groups'][0]['records']
    for index, fid in enumerate((*ANCHORS, UNIQUE)):
        unique = fid == UNIQUE
        name = 'DrvWildHorseGhostREF' if unique else f'DrvWildHorseHerd{index + 1}Marker'
        xyz = positions[-1 if unique else sum(sizes[:index])]
        record = dict(signature='ACRE' if unique else 'REFR', form_id=f'{fid:08X}',
                      editor_id=name, flags='00000C00' if unique else '00000400',
                      revision='00000000', version=15, unknown=0,
                      subrecords=[dict(type='EDID', text=name + '\0'),
                                  dict(type='NAME', hex=struct.pack('<I', 0x01000C31 if unique else 0x3B).hex()),
                                  dict(type='DATA', hex=struct.pack('<6f', *xyz, 0, 0, 0).hex())])
        old = records.get(fid)
        if old:
            assert old.get('editor_id') == name and old in target, f'occupied {fid:08X}'
            target[target.index(old)] = record
        else:
            target.append(record)
    for coat in range(0x01000C2C, 0x01000C32):
        acbs = next(s for s in records[coat]['subrecords'] if s['type'] == 'ACBS')
        assert not struct.unpack_from('<I', bytes.fromhex(acbs['hex']))[0] & 10, 'horses must be mortal and non-respawning'
    update_metadata(manifest)


if __name__ == '__main__':
    path = ROOT / 'tools/esp_manifest.json'
    manifest = json.loads(path.read_text())
    apply(manifest)
    write_atomic(path, (json.dumps(manifest, indent='\t') + '\n').encode())
    write_atomic(ROOT / 'dist/New Vegas Drivables.esm', build_esp(manifest))
    print('Added herd anchors ' + ', '.join(f'{fid & 0xFFFFFF:06X}' for fid in ANCHORS) + ' and unique horse 000CF3; no deployment.')
