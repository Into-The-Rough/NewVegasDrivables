"""Keep the six audited reflection masks' existing 2K mip chains."""

import argparse
from pathlib import Path
import struct

from reduce_engine_bay_textures import reduce


ROOT = Path(__file__).resolve().parents[1]
AUTHORING = ROOT/'assets/source/control-atlas-masks'
MASKS = ('highwayman_1_m.dds', 'highwayman_2_m.dds', 'highwayman_3_m.dds',
         'highwayman_body_m.dds', 'motorcycle/fallout_moto_m.dds', 'alien_craft_a_m.dds')
CONTROL_MASKS = MASKS[:3]
TARGET_SIZE = 2048


def write(path, raw):
    if path.is_file() and path.read_bytes() == raw:
        return
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_suffix('.dds.tmp')
    temporary.write_bytes(raw)
    temporary.replace(path)


def reduce_masks(source, output, names=MASKS, authoring=AUTHORING):
    pending = []
    for name in names:
        if name not in MASKS:
            raise ValueError(f'not an audited mask: {name}')
        raw = (source/name).read_bytes()
        result = reduce(raw, 'd', TARGET_SIZE)
        original = None
        if name in CONTROL_MASKS:
            if struct.unpack_from('<I', raw, 16)[0] == 4096:
                original = raw
            else:
                retained = (authoring/name).read_bytes() if (authoring/name).is_file() else b''
                if (len(retained) < 128 or struct.unpack_from('<I', retained, 16)[0] != 4096
                        or reduce(retained, 'd', TARGET_SIZE) != raw):
                    raise ValueError(f'original control-mask source missing or mismatched: {name}')
        pending.append((name, raw, result, original))
    #keep native control texels outside the package before trimming the shipped masks
    for name, raw, result, original in pending:
        if original is not None:
            write(authoring/name, original)
        write(output/name, result)
        print(f'{name}: {len(raw):,} -> {len(result):,} bytes')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=ROOT/'mod/textures/drivables')
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--names', nargs='+', choices=MASKS, default=MASKS)
    args = parser.parse_args()
    reduce_masks(args.source, args.output, args.names)


if __name__ == '__main__':
    main()
