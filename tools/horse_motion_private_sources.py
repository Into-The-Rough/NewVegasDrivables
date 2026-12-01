"""Copy selected gait clips with native synchronization markers for private blending."""
import argparse
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GAITS = (
    ('Canter', ('mtdodgeforward', 'mtjumploopleft', 'mtjumploopright')),
    ('Walk', ('mtforward', 'mtleft', 'mtright')),
    ('Trot', ('mtfastforward', 'mtfastleft', 'mtfastright')),
    ('Gallop', ('mtjumploopforward', 'mtjumploopbackward', 'mtdodgeback')),
    ('Sprint', ('mtfastbackward', 'mtdodgeleft', 'mtdodgeright')),
)
FILES = tuple(
    (f'meshes/drivables/horse_motion/{actor}/{name}', f'{source}/{name}')
    for gait, clips in GAITS
    for actor, source, names in (
        ('horse', 'meshes/drivables/hap_horse/locomotion', tuple(c + '.kf' for c in clips)),
        ('rider', 'meshes/characters/_male/idleanims/drivables/horse_pack',
         tuple(f'SpecialIdle_DrvHorse_Rider_{gait}{side}.kf' for side in ('', 'Left', 'Right'))),
    ) for name in names
)


def private_bytes(source):
    from io import BytesIO
    from validate_hap_rider_kf import load_nif
    data = load_nif(source)
    sequence = data.roots[0]
    keys = [(key.time, bytes(key.value)) for key in sequence.text_keys.text_keys]
    if any(value == b'm:stride' for _, value in keys):
        return source.read_bytes()
    keys.extend(((0, b'm:stride'), (sequence.stop_time / 2, b'm:stride_half')))
    keys.sort(key=lambda key: key[0])
    sequence.text_keys.num_text_keys = len(keys)
    sequence.text_keys.text_keys.update_size()
    for key, (time, value) in zip(sequence.text_keys.text_keys, keys):
        key.time, key.value = time, value
    output = BytesIO()
    data.write(output)
    return output.getvalue()


def sync(root, check=False):
    for private, ordinary in FILES:
        source, destination = root / ordinary, root / private
        data = private_bytes(source)
        if check:
            if not destination.is_file() or destination.read_bytes() != data:
                raise ValueError(f'private horse source differs from selected clip: {destination}')
        else:
            destination.parent.mkdir(parents=True, exist_ok=True)
            destination.write_bytes(data)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    sync(ROOT / 'mod', args.check)
    print(('checked' if args.check else 'copied'), len(FILES), 'private horse blend sources')
