"""Check the packed board and the per-item reference that identifies its ride."""

import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from add_hopper_records import find_record, subrecords


esm = (ROOT / 'dist/New Vegas Drivables.esm').read_bytes()
record = find_record(esm, b'MISC', 0x0147B4A5)
item = dict(subrecords(record))
assert item[b'EDID'] == b'DrvCarriedSkateboard\0' and item[b'FULL'] == b'Skateboard\0'
flags, = struct.unpack_from('<I', record, 8)
assert flags == 0
value, weight = struct.unpack('<If', item[b'DATA'])
assert value > 0 and weight == 5.0
for tag, folder, name in [(b'MODL', 'meshes', 'skateboard.nif'), (b'ICON', 'textures', 'skateboard.dds')]:
	path = ROOT / 'mod' / folder / item[tag].rstrip(b'\0').decode('ascii').replace('\\', '/')
	assert path.name == name and path.is_file(), path

script_id, = struct.unpack('<I', item[b'SCRI'])
script = dict(subrecords(find_record(esm, b'SCPT', script_id)))
assert script[b'EDID'] == b'DrvCarriedSkateboardScript\0'
_, refs, size, count, kind, compiled = struct.unpack('<IIIIHH', script[b'SCHR'])
assert (refs, count, kind, compiled) == (1, 1, 0, 1)
assert size == len(script[b'SCDA'])
assert script[b'SCVR'] == b'originalBoard\0'
assert struct.unpack_from('<I', script[b'SLSD'])[0] == 1 and script[b'SLSD'][16] == 4
assert struct.unpack('<I', script[b'SCRV']) == (1,)
print('Carried skateboard MISC, assets and original-board script local passed.')
