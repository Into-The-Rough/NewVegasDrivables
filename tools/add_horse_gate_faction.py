"""Put every horse base in the Freeside gate safe faction the Strip gate volume spares."""
import json
import struct
from pathlib import Path

from make_esp import build_esp, manifest_records, update_metadata, write_atomic

ROOT = Path(__file__).resolve().parents[1]
#FalloutNV.esm DontTazeMeBroFaction, "Freeside Gate Safe Faction", checked by VFSVaporizationVolumeSCRIPT
GATE_SAFE_FACTION = 0x001736FF


def apply(manifest):
    snam = struct.pack('<IB3x', GATE_SAFE_FACTION, 0).hex()
    changed = 0
    for record in manifest_records(manifest):
        if record['signature'] != 'CREA' or not record.get('editor_id', '').startswith('DrvHorse'):
            continue
        subs = record['subrecords']
        if any(s['type'] == 'SNAM' and s.get('hex', '')[:8] == snam[:8] for s in subs):
            continue
        at = next(i for i, s in enumerate(subs) if s['type'] == 'ACBS') + 1
        while at < len(subs) and subs[at]['type'] == 'SNAM':
            at += 1
        subs.insert(at, {'type': 'SNAM', 'hex': snam})
        changed += 1
    update_metadata(manifest)
    return changed


def main():
    path = ROOT / 'tools/esp_manifest.json'
    manifest = json.loads(path.read_text())
    changed = apply(manifest)
    write_atomic(path, (json.dumps(manifest, indent='\t') + '\n').encode())
    write_atomic(ROOT / 'dist/New Vegas Drivables.esm', build_esp(manifest))
    print(f'put {changed} horse bases in the gate safe faction')


if __name__ == '__main__':
    main()
