"""Keep the pillion upper body and use the hoverbike's wider leg tracks."""
from pathlib import Path
import struct

import numpy as np

from add_hopper_records import (build_record, find_record, header_fields,
    record_count, replace_values, rewrite_record, subrecords)
from validate_motorcycle_rider_kf import animation_pose, check_structure, load_nif

ROOT = Path(__file__).resolve().parents[1]
ANIMS = ROOT / 'mod/meshes/characters/_male/idleanims/drivables'
DONOR = ANIMS / 'SpecialIdle_DrvPillion.kf'
WIDE = ANIMS / 'SpecialIdle_DrvHoverBikeRider.kf'
OUTPUT = ANIMS / 'SpecialIdle_DrvHoverBikePillion.kf'
SEQUENCE = b'SpecialIdle_DrvHoverBikePillion'
FORM_ID = 0x01000C3F
EDITOR_ID = b'DrvHoverBikePillionIdle\0'
MODEL = b'Characters\\_male\\IdleAnims\\Drivables\\SpecialIdle_DrvHoverBikePillion.kf\0'
LEGS = {f'Bip01 {side} {part}'.encode() for side in ['L', 'R']
        for part in ['Thigh', 'Calf', 'Foot']}


def build():
    data = load_nif(DONOR)
    wide = load_nif(WIDE).roots[0]
    sequence = data.roots[0]
    sequence.name = SEQUENCE
    tracks = {link.get_node_name(): link for link in wide.controlled_blocks}
    for link in sequence.controlled_blocks:
        if link.get_node_name() in LEGS:
            link.interpolator = tracks[link.get_node_name()].interpolator
    with OUTPUT.open('wb') as stream:
        data.write(stream)
    validate()


def validate():
    donor, wide, result = [load_nif(path).roots[0] for path in (DONOR, WIDE, OUTPUT)]
    check_structure(result, SEQUENCE, 600, [link.get_node_name() for link in donor.controlled_blocks])
    for before, source, after in zip(donor.controlled_blocks, wide.controlled_blocks, result.controlled_blocks):
        assert before.get_node_name() == source.get_node_name() == after.get_node_name()
        assert before.priority == after.priority
        expected = source if after.get_node_name() in LEGS else before
        assert after.interpolator.get_hash() == expected.interpolator.get_hash()
        assert before.interpolator.translation.as_tuple() == after.interpolator.translation.as_tuple()
    skeleton = load_nif(ROOT / 'assets/work/wheelchair/rider_sources/vanilla_skeleton.nif')
    poses = [animation_pose(skeleton, sequence) for sequence in (donor, wide, result)]
    for name in [b'Bip01 Pelvis', b'Bip01 Spine', b'Bip01 L Hand', b'Bip01 R Hand']:
        for old, new in zip(poses[0](name), poses[2](name)):
            assert np.allclose(old, new, atol=.001)
    for name in LEGS:
        for source, new in zip(poses[1](name), poses[2](name)):
            assert np.allclose(source, new, atol=.001)
    print('hoverbike pillion: driver leg clearance matched, passenger root and upper body preserved')


def install_idle():
    path = ROOT / 'dist/New Vegas Drivables.esm'
    data = path.read_bytes()
    try:
        existing = find_record(data, b'IDLE', FORM_ID)
    except ValueError as error:
        if 'is missing' not in str(error):
            raise
    else:
        assert dict(subrecords(existing))[b'EDID'] == EDITOR_ID
    donor = find_record(data, b'IDLE', 0x01000B38)
    values = replace_values(subrecords(donor), {b'EDID': EDITOR_ID, b'MODL': MODEL})
    result, inserted = rewrite_record(data, b'IDLE', FORM_ID, build_record(b'IDLE', FORM_ID, values))
    assert find_record(result, b'IDLE', 0x01000B38) == donor
    result = bytearray(result)
    count_offset, next_offset = header_fields(result)
    assert record_count(result) == record_count(data) + int(inserted)
    struct.pack_into('<I', result, count_offset, record_count(result))
    next_id = struct.unpack_from('<I', result, next_offset)[0]
    struct.pack_into('<I', result, next_offset, max(next_id, (FORM_ID & 0xFFFFFF) + 1))
    path.write_bytes(result)


if __name__ == '__main__':
    build()
    install_idle()
