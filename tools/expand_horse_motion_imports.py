"""Make native constant interpolator channels explicit for Blender's KF importer."""
import hashlib
import math
from pathlib import Path

from pyffi.formats.nif import NifFormat
from validate_hap_rider_kf import load_nif
from horse_motion_sources import SOURCE

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT/'build/horse-motion-implementation'


def expand(path):
    digest = hashlib.sha256(path.read_bytes()).hexdigest()
    output = WORK/'imports'/(digest+'.kf')
    if output.exists():
        return
    data = load_nif(path)
    sequence = data.roots[0]
    for block in sequence.controlled_blocks:
        interp = block.interpolator
        assert isinstance(interp,NifFormat.NiTransformInterpolator), path
        if interp.data is None:
            interp.data = NifFormat.NiTransformData()
        track = interp.data
        q = interp.rotation
        rotation = (q.w,q.x,q.y,q.z)
        position = interp.translation.as_list()
        valid = lambda values: all(math.isfinite(v) and abs(v)<1e20 for v in values)
        if not track.num_rotation_keys and valid(rotation):
            track.rotation_type = 1
            track.num_rotation_keys = 1
            track.quaternion_keys.update_size()
            key = track.quaternion_keys[0]
            key.time = sequence.start_time
            key.value.w,key.value.x,key.value.y,key.value.z = rotation
        if not track.translations.num_keys and valid(position):
            track.translations.interpolation = 1
            track.translations.num_keys = 1
            track.translations.keys.update_size()
            key = track.translations.keys[0]
            key.time = sequence.start_time
            key.value.x,key.value.y,key.value.z = position
        if not track.scales.num_keys and valid([interp.scale]):
            track.scales.interpolation = 1
            track.scales.num_keys = 1
            track.scales.keys.update_size()
            track.scales.keys[0].time = sequence.start_time
            track.scales.keys[0].value = interp.scale
    output.parent.mkdir(parents=True,exist_ok=True)
    with output.open('wb') as stream:
        data.write(stream)


def main():
    paths = set()
    for directory in (ROOT/'mod/meshes/drivables/hap_horse',
                      ROOT/'mod/meshes/characters/_male/idleanims/drivables/horse_pack',
                      SOURCE,WORK/'staged',WORK/'full-staged',WORK/'arm-staged'):
        paths.update(directory.rglob('*.kf'))
    for path in sorted(paths):
        expand(path)
    print('prepared explicit import channels for',len(paths),'KFs')


if __name__ == '__main__':
    main()
