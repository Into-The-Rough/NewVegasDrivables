"""Keep the accepted Highwayman normal maps' existing 2K mip chains."""

import argparse
from pathlib import Path
import struct

from reduce_engine_bay_textures import reduce
from reduce_environment_masks import write


ROOT = Path(__file__).resolve().parents[1]
AUTHORING = ROOT/'assets/source/control-atlas-normals'
NORMALS = ('highwayman_1_n.dds', 'highwayman_2_n.dds', 'highwayman_3_n.dds',
           'highwayman_body_n.dds', 'highwayman_clean_2_n.dds',
           'highwayman_clean_3_n.dds', 'highwayman_clean_body_n.dds')
CONTROL_NORMALS = NORMALS[:3]
#the vehicle limit of tools/cap_texture_sizes.py
SIZE = 1024


def reduce_normals(source, output, names=NORMALS, authoring=AUTHORING):
    pending = []
    for name in names:
        if name not in NORMALS:
            raise ValueError(f'not an approved normal map: {name}')
        raw = (source/name).read_bytes()
        result = reduce(raw, 'n', SIZE)
        original = None
        if name in CONTROL_NORMALS:
            if struct.unpack_from('<I', raw, 16)[0] == 4096:
                original = raw
            else:
                retained = (authoring/name).read_bytes() if (authoring/name).is_file() else b''
                if (len(retained) < 128 or struct.unpack_from('<I', retained, 16)[0] != 4096
                        or reduce(retained, 'n', SIZE) != raw):
                    raise ValueError(f'original control normal source missing or mismatched: {name}')
        pending.append((name, raw, result, original))
    for name, raw, result, original in pending:
        if original is not None:
            write(authoring/name, original)
        write(output/name, result)
        print(f'{name}: {len(raw):,} -> {len(result):,} bytes')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=ROOT/'mod/textures/drivables')
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--names', nargs='+', choices=NORMALS, default=NORMALS)
    args = parser.parse_args()
    reduce_normals(args.source, args.output, args.names)


if __name__ == '__main__':
    main()
