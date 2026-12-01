from pathlib import Path
import struct


root = Path(__file__).resolve().parents[1]
raw = (root / 'dist/world_blobs/mojave_horde_SCPT.bin').read_bytes()
position = 0
checked = 0
while position < len(raw):
    signature, size = struct.unpack_from('<4sI', raw, position)
    assert signature == b'SCPT'
    body = raw[position + 24:position + 24 + size]
    fields = {}
    offset = 0
    while offset < len(body):
        tag, length = struct.unpack_from('<4sH', body, offset)
        fields[tag] = body[offset + 6:offset + 6 + length]
        offset += 6 + length
    assert offset == len(body)
    position += 24 + size
    if fields[b'EDID'] != b'MDHGhoulScript\0':
        continue
    code = fields[b'SCDA']
    assert struct.unpack_from('<I', fields[b'SCHR'], 8)[0] == len(code)
    offset = 0
    disables = 0
    while offset < len(code):
        opcode, length = struct.unpack_from('<HH', code, offset)
        payload = code[offset + 4:offset + 4 + length]
        assert len(payload) == length
        if opcode == 0x1022:
            #0x5c45e0 always calls 0x5accb0, which reads a uint16 argument count
            assert payload == struct.pack('<HcI', 1, b'n', 0)
            disables += 1
        offset += 4 + length
    assert offset == len(code) and disables == 1
    assert b'Disable 0\r\n' in fields[b'SCTX']
    checked += 1
assert position == len(raw) and checked == 1
print('horde cleanup: Disable carries one integer argument, value zero')
