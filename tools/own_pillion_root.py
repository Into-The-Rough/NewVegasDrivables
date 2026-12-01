"""The pillion clips own their root: Bip01 NonAccum is keyed where the clip seats the body and held at a priority the
standing pose cannot take, so a real body sits on the pillion exactly where its copy does. A copy plays the clip
alone and sees no difference."""
import os
import sys
from pathlib import Path

#pyffi writes its string table through set(), so pin hashing before the schema loads
if __name__ == '__main__' and os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

from pyffi.formats.nif import NifFormat  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
ANIMS = ROOT / 'mod/meshes/characters/_male/idleanims/drivables'
CLIPS = ('SpecialIdle_DrvPillion.kf', 'SpecialIdle_DrvHoverBikePillion.kf')
NODE = b'Bip01 NonAccum'
#the seat clips a real body sits on hold their root at 35, mtidle keys it at 10
ROOT_PRIORITY = 35


def load(path):
    data = NifFormat.Data()
    with open(path, 'rb') as stream:
        data.inspect(stream)
        stream.seek(0)
        data.read(stream)
    return data


def own_root(sequence):
    """Raise the root block's priority, true when it changed."""
    links = [link for link in sequence.controlled_blocks if link.get_node_name() == NODE]
    assert len(links) == 1, f'{sequence.name!r} has {len(links)} root blocks'
    link = links[0]
    assert isinstance(link.interpolator, NifFormat.NiTransformInterpolator), 'the root block is not a plain transform'
    changed = link.priority != ROOT_PRIORITY
    link.priority = ROOT_PRIORITY
    return changed


def shape(sequence):
    return [(link.get_node_name(), link.interpolator.get_hash() if link.interpolator else None,
             link.priority if link.get_node_name() != NODE else None) for link in sequence.controlled_blocks]


def main():
    for name in CLIPS:
        path = ANIMS / name
        data = load(path)
        before = shape(data.roots[0])
        changed = own_root(data.roots[0])
        if changed:
            with open(path, 'wb') as stream:
                data.write(stream)
        after = load(path).roots[0]
        assert shape(after) == before, f'{name} changed beyond its root priority'
        root = next(link for link in after.controlled_blocks if link.get_node_name() == NODE)
        assert root.priority == ROOT_PRIORITY
        at = root.interpolator.translation
        print(f"{name}: root at {at.x:.1f}/{at.y:.1f}/{at.z:.1f} priority {root.priority}, {'written' if changed else 'already owned'}")


if __name__ == '__main__':
    main()
