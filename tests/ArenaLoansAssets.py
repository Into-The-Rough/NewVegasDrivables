"""Check the authored persistent loans, parking markers and repeatable world import."""
from pathlib import Path
import json
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from add_arena_loans import author, PLANE, TRUCK, TRUCK_MARKER, PLANE_MARKER, BOARD, BOARD_MARKER, BMX, BMX_BASE, WORLD
from make_esp import build_esp

data = (ROOT / 'dist/world_blobs/thunderdome_WRLD.bin').read_bytes()
assert author(data) == data
found = {}


def walk(start, end, world=0, persistent=False):
    pos = start
    while pos < end:
        size = struct.unpack_from('<I', data, pos + 4)[0]
        if data[pos:pos + 4] == b'GRUP':
            label, kind = struct.unpack_from('<II', data, pos + 8)
            walk(pos + 24, pos + size, label if kind == 1 else world, kind == 8 or persistent)
            pos += size
        else:
            fid = struct.unpack_from('<I', data, pos + 12)[0]
            if fid in (PLANE, TRUCK, TRUCK_MARKER, PLANE_MARKER, BOARD, BOARD_MARKER, BMX):
                assert fid not in found and world == WORLD and persistent
                assert data[pos:pos + 4] == b'REFR' and struct.unpack_from('<I', data, pos + 8)[0] == 0x400
                at, subs = pos + 24, {}
                while at < pos + size + 24:
                    tag, n = struct.unpack_from('<4sH', data, at)
                    subs[tag] = data[at + 6:at + 6 + n]
                    at += 6 + n
                found[fid] = subs
            pos += size + 24
    assert pos == end


walk(0, len(data))
assert len(found) == 7
for vehicle, marker, base in ((PLANE, PLANE_MARKER, 0x01000CCC), (TRUCK, TRUCK_MARKER, 0x01000CDA)):
    assert struct.unpack('<I', found[vehicle][b'NAME'])[0] == base
    assert struct.unpack('<I', found[marker][b'NAME'])[0] == 0x34
    assert found[vehicle][b'DATA'] == found[marker][b'DATA']
    x, y, z, *_ = struct.unpack('<6f', found[vehicle][b'DATA'])
    assert 31000 < x < 35000 and 17000 < y < 18000 and -40 < z < 10
#the park board's marker stands where the world generator stood the board, on the skatepark slab
assert struct.unpack('<I', found[BOARD][b'NAME'])[0] == 0x01000AEF and struct.unpack('<I', found[BOARD_MARKER][b'NAME'])[0] == 0x34
assert found[BOARD][b'DATA'] == found[BOARD_MARKER][b'DATA']
x, y, z, *_ = struct.unpack('<6f', found[BOARD][b'DATA'])
assert 23764 < x < 29266 and 14284 < y < 18718 and -10 < z < 20
#the bmx stands on the slab a berth beyond the generator's bicycle, no loan and no marker
assert struct.unpack('<I', found[BMX][b'NAME'])[0] == BMX_BASE
bx, by, bz, *_ = struct.unpack('<6f', found[BMX][b'DATA'])
assert 23764 < bx < 29266 and 14284 < by < 18718 and bz == z and (bx, by) != (x, y)
manifest = json.loads((ROOT / 'tools/esp_manifest.json').read_text())
assert build_esp(manifest) == (ROOT / 'dist/New Vegas Drivables.esm').read_bytes()
assert 'from add_arena_loans import author' in (ROOT / 'tools/embed_world.py').read_text()
print('PASS two persistent loans near arrival, the skatepark board loan, matching parking markers, the park bmx, valid ESM and idempotent authoring')
