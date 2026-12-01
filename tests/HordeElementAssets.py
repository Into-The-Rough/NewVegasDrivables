"""Validate the native effect contracts and the mutable atlas mesh consumed by SpriteBatch."""
import json
import struct
import sys
from pathlib import Path

from PIL import Image
from pyffi.formats.nif import NifFormat

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root/'tools'))
from make_esp import manifest_records, value_bytes, build_esp
from build_horde_elements import DATA
from build_horde_arena import Source, load_tooling

manifest = json.loads((root/'tools/esp_manifest.json').read_text())
records = {r.get('editor_id'): r for r in manifest_records(manifest)}


def fields(name):
    return {s['type']: value_bytes(s) for s in records[name]['subrecords']}


for name, magnitude, duration, av, recovery in [('Cryo', 80, 8, 21, True), ('Pyro', 40, 6, 16, False)]:
    spell = fields('DrvHorde'+name+'Spell')
    effect_record = records['DrvHorde'+name+'Effect']
    effect = fields('DrvHorde'+name+'Effect')['DATA']
    assert struct.unpack('<4I', spell['SPIT']) == (0, 0, 0, 0x41)
    assert struct.unpack('<5I', spell['EFIT']) == (magnitude, 0, duration, 0, av)
    assert struct.unpack('<I', spell['EFID'])[0] == int(effect_record['form_id'], 16)
    flags, = struct.unpack_from('<I', effect)
    assert bool(flags & 2) == recovery
    assert flags & 0x414 == 0x414 and not flags & (1 | 0x80 | 0x100 | 0x8000000)
    assert struct.unpack_from('<i', effect, 16)[0] == -1
    assert struct.unpack_from('<2I', effect, 64) == (0, av)
    assert effect[40:56] == bytes(16)

shader = fields('DrvHordeFrostShader')['DATA']
assert shader[0] & 8  #no particle shader
#xEdit EFSH DATA: four-byte fill/edge colours; full alpha ratios at 84/88, destination blend at 92.
assert struct.unpack_from('<I', shader, 92)[0] == 6
assert 0 < struct.unpack_from('<f', shader, 84)[0] < 1
assert struct.unpack_from('<I', fields('DrvHordeCryoEffect')['DATA'], 32)[0] == int(records['DrvHordeFrostShader']['form_id'], 16)
assert struct.unpack_from('<I', fields('DrvHordePyroEffect')['DATA'], 32)[0] == int(records['DrvHordePyroShader']['form_id'], 16)
load_tooling(root.parent/'esp-mcp-server')
stock = Source(DATA/'FalloutNV.esm').values(0x5F9B6)
fire = fields('DrvHordePyroShader')
assert struct.unpack_from('<I', stock['DATA'], 0xF4)[0] == 0x5F9B7
assert struct.unpack_from('<I', fire['DATA'], 0xF4)[0] == 0
assert fire['DATA'][:0xF4] == stock['DATA'][:0xF4]
assert fire['DATA'][0xF8:] == stock['DATA'][0xF8:]
assert {k: v for k, v in fire.items() if k not in ('EDID', 'DATA')} == {
    k: v for k, v in stock.items() if k not in ('EDID', 'DATA')}
assert all(int(r['form_id'], 16) not in (0x5F9B6, 0x5F9B7) for r in records.values())
assert (root/'dist/New Vegas Drivables.esm').read_bytes() == build_esp(manifest)

for name in ('cryo', 'pyro'):
    image = Image.open(root/f'mod/textures/interface/drivables/horde/{name}.dds')
    assert image.size == (256, 256) and image.mode == 'RGBA'
    assert image.getchannel('A').getextrema() == (0, 255)
    assert image.getpixel((0, 0))[3] == 0

atlas = Image.open(root/'mod/textures/drivables/horde/elements.dds')
assert atlas.size == (256, 512) and atlas.mode == 'RGBA'
for cell in range(24):
    x, y = cell % 4 * 64, cell // 4 * 64
    assert atlas.getpixel((x, y))[3] == 0
    assert atlas.crop((x, y, x+64, y+64)).getchannel('A').getextrema()[1] > 0
data = NifFormat.Data()
with (root/'mod/meshes/drivables/horde/elements.nif').open('rb') as stream:
    data.read(stream)
shape = next(b for b in data.blocks if isinstance(b, NifFormat.NiTriShape))
assert shape.skin_instance is None and shape.data.num_vertices == 24000
assert shape.data.num_triangles == 12000 and shape.data.consistency_flags == 0
assert shape.data.has_normals and shape.data.extra_vectors_flags == 0x10
alpha = next(p for p in shape.properties if isinstance(p, NifFormat.NiAlphaProperty))
assert int(alpha.flags) == 0xED
shader = next(p for p in shape.properties if isinstance(p, NifFormat.BSShaderPPLightingProperty))
assert shader.texture_set.textures[0] == b'textures\\drivables\\horde\\elements.dds'
assert shader.texture_set.textures[1] == b'textures\\drivables\\horde\\elements_n.dds'
print('horde element assets: native spell flags/AV/range/duration/shaders, ESP consistency, icon alpha and sprite buffer contracts passed')
