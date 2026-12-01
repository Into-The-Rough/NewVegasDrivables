"""Check the native display, inverse swap, casino gate and interior group round-trip."""
import json
import struct
import sys
from copy import deepcopy
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'tools'), '/mnt/d/plugins/dialogue-editor']
from esp_parser import PluginFile
from make_esp import build_esp, manifest_records, value_bytes
from export_esp_manifest import export_manifest
from add_world_distribution import apply, ESM

native = PluginFile(str(ESM))
esp = PluginFile(str(ROOT / 'dist/New Vegas Drivables.esm'))
def subs(plugin, fid):
    return {s.type: s.data for s in plugin.read_record(fid)[1]}

base = subs(esp, 0x01000CBE)
assert esp.records[0x01000CBE].type == 'ACTI'
assert base['MODL'] == subs(native, 0xD7C02)['MODL']
assert base['OBND'] == subs(native, 0xD7C02)['OBND']
assert set(base) == {'EDID', 'FULL', 'MODL', 'OBND', 'XATO'}
display = subs(esp, 0xD7892)
assert display['DATA'] == subs(native, 0xD7892)['DATA']
assert struct.unpack('<I', display['NAME']) == (0x01000CBE,)
assert struct.unpack('<II', display['XESP']) == (0x01000CBD, 1)
assert esp.records[0xD7892].flags == 0x400
assert subs(esp, 0xD7845) == subs(native, 0xD7845), 'casino cell fields must remain unchanged'
assert esp.cell_children[0xD7845] == [0xD7892]
car, parent, arrival = (subs(esp, n) for n in (0x01000CBC, 0x01000CBD, 0x01000CBF))
assert struct.unpack('<I', car['NAME']) == (0x01000B17,)
assert struct.unpack('<II', car['XESP']) == (0x01000CBD, 0)
assert car['DATA'] == parent['DATA']
assert esp.records[0x01000CBD].flags == 0xC00
assert esp.records[0x01000CBF].flags == 0x400 and 'XESP' not in arrival
assert struct.unpack('<6f', arrival['DATA'])[:3] == (-53450, -51900, 5810)
assert 0x01000CBC in esp.cell_children[0x846EA] and 0x01000CBF in esp.cell_children[0x846EA]
for fid in (0xD7C02, 0xDA115, 0xE8D24, 0xEE065, 0x161FD0, 0xE2888, 0xE2889):
    assert fid not in esp.records, f'leave native base/quest/enabler/doors untouched: {fid:08X}'
assert not (native.records[0x161FD0].flags & 0x800), 'casino inverse enabler begins enabled'
quest = native.read_record(0xDA115)[1]
endings = {}
stage = None
for s in quest:
    if s.type == 'INDX': stage = struct.unpack('<H', s.data)[0]
    elif s.type == 'QSDT' and stage in (100, 110, 120, 130): endings[stage] = s.data[0]
assert endings == {100: 2, 110: 1, 120: 1, 130: 1}
script = subs(native, 0xEE065)['SCTX'].decode(errors='replace').lower()
assert 'primmvikkivancecasinoenabler.disable' in script and 'beaglecaptured >= 4' in script
manifest = json.loads((ROOT / 'tools/esp_manifest.json').read_text())
original = build_esp(manifest)
assert original == (ROOT / 'dist/New Vegas Drivables.esm').read_bytes()
apply(manifest, native)
assert build_esp(manifest) == original, 'authoring must be idempotent'
assert build_esp(export_manifest(ROOT / 'dist/New Vegas Drivables.esm')) == original
xml = (ROOT / 'mod/menus/prefabs/Drivables/DrivablesPrimmDeathCar.xml').read_text()
assert '<image name="vehPrimmRecoverySCR">' in xml and '<alpha>0</alpha>' in xml
assert (ROOT / 'mod/uio/public/DrivablesPrimmDeathCar.txt').read_text().splitlines() == [
    'Drivables\\DrivablesPrimmDeathCar.xml::hudmainmenu', 'true']
print('Death Car: native casino/display preservation, inverse parents, sheriff endings, reopening gate, round-trip and idempotence passed')
