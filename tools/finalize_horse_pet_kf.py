import math
from pathlib import Path
from pyffi.formats.nif import NifFormat
from rider_kf import strip_weapon_track
from finalize_pogo_rider_kf import load_nif, copy_link
from validate_hap_rider_kf import (quaternion_matrix, matrix_multiply, matrix_vector, add, nearest_key, valid)

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'assets/work/horse-petting'
OUTPUT = ROOT / 'mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvHorse_Pet.kf'


def animation_pose(skeleton, sequence, time):
    nodes = {b.name: b for b in skeleton.get_global_iterator()
        if isinstance(b, NifFormat.NiAVObject) and b.name}
    parents = {c.name: p.name for p in nodes.values() if isinstance(p,NifFormat.NiNode)
        for c in p.children if c}
    links = {b.node_name: b for b in sequence.controlled_blocks}
    cache = {}
    def evaluate(name):
        if name in cache: return cache[name]
        node = nodes[name]
        rotation = [list(r) for r in zip(*node.rotation.as_list())]
        translation = node.translation.as_list()
        link = links.get(name)
        if link:
            ip = link.interpolator
            data = ip.data
            if data and data.num_rotation_keys:
                rotation = quaternion_matrix(nearest_key(data.quaternion_keys,time).value)
            elif valid((ip.rotation.w,ip.rotation.x,ip.rotation.y,ip.rotation.z)):
                rotation = quaternion_matrix(ip.rotation)
            candidate = (nearest_key(data.translations.keys,time).value.as_list()
                if data and data.translations.num_keys else ip.translation.as_list())
            if valid(candidate): translation = candidate
        #fnv evaluates bip01 as identity; nonaccum carries the wrapper and standing height
        if name == b'Bip01 NonAccum' or name not in parents:
            pr, pt = [[1,0,0],[0,1,0],[0,0,1]],[0,0,0]
        else: pr,pt = evaluate(parents[name])
        cache[name] = matrix_multiply(pr,rotation), add(pt,matrix_vector(pr,translation))
        return cache[name]
    return evaluate


def main():
    data = load_nif(str(WORK / 'SpecialIdle_DrvHorse_Pet.raw.kf'))
    seq = data.roots[0]
    strip_weapon_track(seq)
    source = load_nif(str(ROOT / 'assets/work/skateboard/vanilla_mtidle.kf'))
    wrapper = next(b.interpolator.rotation for b in source.roots[0].controlled_blocks
        if b.node_name == b'Bip01 NonAccum')
    for b in seq.controlled_blocks:
        if b.node_name == b'Bip01 NonAccum':
            for key in b.interpolator.data.quaternion_keys:
                key.value.w, key.value.x, key.value.y, key.value.z = wrapper.w, wrapper.x, wrapper.y, wrapper.z
    links = [b for b in seq.controlled_blocks if b.node_name not in (b'Bip01', b'Camera3rd')]
    seq.num_controlled_blocks = len(links)
    seq.controlled_blocks.update_size()
    for dest, source in zip(seq.controlled_blocks, links):
        copy_link(dest, source)
        dest.priority = 90
    seq.name = b'SpecialIdle_DrvHorse_Pet'
    seq.cycle_type = NifFormat.CycleType.CYCLECLAMP
    seq.frequency = 1
    seq.start_time = 0
    seq.stop_time = 3.6
    seq.text_keys.num_text_keys = 4
    seq.text_keys.text_keys.update_size()
    for key, (time, text) in zip(seq.text_keys.text_keys,
            ((0, b'start'), (0, b'blendin: 0.25'), (3.35, b'blendout: 0.25'), (3.6, b'end'))):
        key.time = time
        key.value = text
    if data.version != 0x14020007 or data.user_version != 11 or data.user_version_2 != 34:
        raise RuntimeError('petting must use the fallout nv nif version')
    skeleton = load_nif(str(ROOT / 'assets/work/wheelchair/vanilla_skeleton.nif'))
    rest = animation_pose(skeleton, seq, 0)
    for time in (1.0, 1.4, 1.8, 2.2, 2.6, 3.0):
        pose = animation_pose(skeleton, seq, time)
        wrist = pose(b'Bip01 R Hand')[1]
        print('contact', time, wrist)
        if abs(wrist[0]) > 1 or not 27 <= wrist[1] <= 31 or not 100 <= wrist[2] <= 108:
            raise RuntimeError('exported wrist misses horse neck contact volume')
        fingers = [pose(f'Bip01 R Finger{i}'.encode())[1] for i in range(1, 5)]
        if max(abs(point[1] - wrist[1]) for point in fingers) > 0.5:
            raise RuntimeError('the palm is not parallel to the neck surface')
        for name in (b'Bip01 L Foot', b'Bip01 R Foot', b'Bip01 Pelvis'):
            if math.dist(pose(name)[1], rest(name)[1]) > 0.01:
                raise RuntimeError('petting shifts the planted body')
    for link in seq.controlled_blocks:
        if not isinstance(link.interpolator, NifFormat.NiTransformInterpolator):
            raise RuntimeError('unexpected petting controller')
        kd = link.interpolator.data
        if kd:
            for key in kd.quaternion_keys:
                q = key.value
                if abs(sum(v*v for v in (q.w,q.x,q.y,q.z))-1) > 0.001:
                    raise RuntimeError('invalid petting quaternion')
    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    with OUTPUT.open('wb') as stream:
        data.write(stream)
    print('wrote', OUTPUT)


if __name__ == '__main__':
    main()
