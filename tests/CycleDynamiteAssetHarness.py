"""Check the shipped timed projectile against the native dynamite record."""
import json
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from add_race_dynamite_projectile import projectile, FORM_ID
from make_esp import build_esp, manifest_records, value_bytes
from export_esp_manifest import export_manifest

manifest = json.loads((ROOT/'tools/esp_manifest.json').read_text())
expected = projectile()
actual = next(r for r in manifest_records(manifest) if r['form_id'] == FORM_ID)
assert actual == expected
assert (ROOT/'dist/New Vegas Drivables.esm').read_bytes() == build_esp(manifest)
shipped = export_manifest(ROOT/'dist/New Vegas Drivables.esm')
assert next(r for r in manifest_records(shipped) if r['form_id'] == FORM_ID) == actual
assert not any(r['form_id'] == '000E3F03' for r in manifest_records(shipped)), 'must not override ordinary dynamite'
fields = {s['type']: value_bytes(s) for s in actual['subrecords']}
flags, kind = struct.unpack_from('<HH', fields['DATA'])
assert flags & 2 and flags & 4 and kind == 2
assert struct.unpack_from('<f', fields['DATA'], 28)[0] == 0, 'not a proximity mine'
assert struct.unpack_from('<f', fields['DATA'], 32)[0] == 2.5
assert struct.unpack_from('<I', fields['DATA'], 36)[0] == 0xE397F
assert struct.unpack_from('<I', fields['DATA'], 56)[0] == 0x17242D
assert fields['MODL'] == b'weapons\\1handgrenadethrow\\dynamiteThrown.NIF\0'
print('shipped race PROJ: vanilla model/sound/explosion, native timed trigger, no override of impact dynamite, manifest/ESP round-trip passed')
