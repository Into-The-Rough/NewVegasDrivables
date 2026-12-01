"""Keep the shared engine-bay pair's existing 1K mip chains without recompression."""

import argparse
from pathlib import Path
import struct


ROOT = Path(__file__).resolve().parents[1]
TARGET_SIZE = 1024
FORMATS = {'d': (b'DXT1', 8), 'n': (b'DXT5', 16)}


def reduce(raw, suffix, target_size=TARGET_SIZE):
    if target_size not in (1024, 2048):
        raise ValueError('expected a 1K or 2K target')
    fourcc, block_bytes = FORMATS[suffix]
    if len(raw) < 128 or raw[:4] != b'DDS ':
        raise ValueError('expected a legacy DDS')
    if struct.unpack_from('<I', raw, 4)[0] != 124 or raw[84:88] != fourcc:
        raise ValueError(f'expected {fourcc.decode()}')
    height, width, linear_size, depth, mip_count = struct.unpack_from('<5I', raw, 12)
    flags = struct.unpack_from('<I', raw, 8)[0]
    pixel_size, pixel_flags = struct.unpack_from('<2I', raw, 76)
    caps, caps2 = struct.unpack_from('<2I', raw, 108)
    if (pixel_size != 32 or pixel_flags != 4 or caps2 or depth not in (0, 1)
            or flags & 0xA1007 != 0xA1007 or flags & 0x800000
            or caps & 0x401008 != 0x401008):
        raise ValueError('expected a 2D compressed texture with a full mip chain')
    if width != height or width not in (4096, target_size):
        raise ValueError(f'unexpected dimensions: {width}x{height}')
    if mip_count != width.bit_length():
        raise ValueError('incomplete mip chain')
    sizes = [max(1, (width >> level)//4)**2*block_bytes for level in range(mip_count)]
    if linear_size != sizes[0] or len(raw) != 128+sum(sizes):
        raise ValueError('DDS payload size does not match its header')
    if width == target_size:
        return raw
    skipped = width.bit_length()-target_size.bit_length()
    header = bytearray(raw[:128])
    struct.pack_into('<3I', header, 12, target_size, target_size, sizes[skipped])
    struct.pack_into('<I', header, 28, mip_count-skipped)
    return bytes(header)+raw[128+sum(sizes[:skipped]):]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=ROOT/'mod/textures/drivables')
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    #validate both inputs before writing either output; --output may equal --source
    pair = []
    for suffix in FORMATS:
        name = f'highwayman_{suffix}.dds'
        raw = (args.source/name).read_bytes()
        pair.append((name, raw, reduce(raw, suffix)))
    args.output.mkdir(parents=True, exist_ok=True)
    for name, original, reduced in pair:
        output = args.output/name
        if not output.exists() or output.read_bytes() != reduced:
            temporary = output.with_suffix('.dds.tmp')
            temporary.write_bytes(reduced)
            temporary.replace(output)
        print(f'{name}: {len(original):,} -> {len(reduced):,} bytes')


if __name__ == '__main__':
    main()
