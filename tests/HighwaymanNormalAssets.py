"""Validate the accepted normal maps and their retained control-atlas donors."""

import io
from pathlib import Path
import struct
import sys
import tempfile

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from reduce_engine_bay_textures import reduce
from reduce_highwayman_normals import AUTHORING, CONTROL_NORMALS, NORMALS, SIZE, reduce_normals


def check_dds(raw):
    assert raw[:4] == b'DDS ' and raw[84:88] == b'DXT5'
    assert struct.unpack_from('<II', raw, 12) == (SIZE, SIZE)
    assert struct.unpack_from('<I', raw, 28)[0] == SIZE.bit_length()
    offset = 128
    for level in range(SIZE.bit_length()):
        size = max(1, SIZE >> level)
        length = max(1, size//4)**2*16
        header = bytearray(raw[:128])
        struct.pack_into('<III', header, 12, size, size, length)
        struct.pack_into('<I', header, 28, 1)
        image = Image.open(io.BytesIO(header+raw[offset:offset+length]))
        image.load()
        assert image.size == (size, size)
        offset += length
    assert offset == len(raw)


def main():
    directory = ROOT/'mod/textures/drivables'
    for name in NORMALS:
        raw = (directory/name).read_bytes()
        check_dds(raw)
        if name in CONTROL_NORMALS:
            assert reduce((AUTHORING/name).read_bytes(), 'n', SIZE) == raw
    with tempfile.TemporaryDirectory() as temporary:
        output = Path(temporary)/'textures'
        authoring = Path(temporary)/'authoring'
        reduce_normals(AUTHORING, output, NORMALS[:3], authoring)
        reduce_normals(output, output, NORMALS[:3], authoring)
        for name in NORMALS[:3]:
            assert (output/name).read_bytes() == (directory/name).read_bytes()
            assert (authoring/name).read_bytes() == (AUTHORING/name).read_bytes()
    print(f'PASS: {len(NORMALS)} {SIZE} BC3 normal maps, all {SIZE.bit_length()*len(NORMALS)} mips decode, retained donors reproduce packaged bytes')


if __name__ == '__main__':
    main()
