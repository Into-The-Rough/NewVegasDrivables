"""Independent native KF metadata, proportions and tack topology checks."""
import json
import math
import argparse
from pathlib import Path
from horse_motion_sources import SOURCE

import numpy as np
from pyffi.formats.nif import NifFormat
from validate_hap_rider_kf import load_nif
from validate_rider_weapon_tracks import exact

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT/'build/horse-motion-implementation'


def xyz(value):
    return value.x, value.y, value.z


def validate_clip(path, source):
    native, baseline = load_nif(path), load_nif(source)
    sequence, original = native.roots[0], baseline.roots[0]
    for field in ('name','cycle_type','frequency','start_time','stop_time','weight',
                  'target_name','num_controlled_blocks'):
        assert getattr(sequence,field) == getattr(original,field), (path,field)
    old_keys = [(key.time,bytes(key.value)) for key in original.text_keys.text_keys]
    keys = [(key.time,bytes(key.value)) for key in sequence.text_keys.text_keys]
    phase=[time for time,key in keys if key==b'drv:source_phase']
    if path.name in ('mtfastbackward.kf','mtdodgeleft.kf','mtdodgeright.kf'):
        assert len(phase)==1 and abs(phase[0]-sequence.stop_time*.875)<1e-6
    else:assert not phase
    assert [(time,key) for time,key in keys if not key.startswith(b'm:') and key!=b'drv:source_phase'] == old_keys
    assert [(time,key) for time,key in keys if key.startswith(b'm:')] == [
        (0,b'm:stride'), (sequence.stop_time/2,b'm:stride_half')]
    segment_error, quaternion_error = 0, 0
    for block, old in zip(sequence.controlled_blocks, original.controlled_blocks):
        name = block.get_node_name()
        assert name == old.get_node_name() and block.priority == old.priority
        if name in (b'Bip01',b'Bip01 NonAccum'):
            assert exact(block.interpolator,native) == exact(old.interpolator,baseline)
            continue
        track = block.interpolator.data
        assert isinstance(track,NifFormat.NiTransformData)
        assert track.rotation_type == 1 and track.translations.interpolation == 1
        rotations, translations = track.quaternion_keys, track.translations.keys
        rates=(120,240) if name in {b'Bip01 '+side+b' '+part for side in (b'L',b'R')
                                   for part in (b'UpperArm',b'Forearm',b'Hand')} else (120,)
        if len(rates)>1 and path.name=='SpecialIdle_DrvHorse_Rider_SprintRight.kf':rates=(*rates,960)
        assert len(rotations) == len(translations)
        assert len(rotations) in {round((sequence.stop_time-sequence.start_time)*rate)+1 for rate in rates}
        times = [key.time for key in rotations]
        assert times == [key.time for key in translations]
        assert times[0] == sequence.start_time and times[-1] == sequence.stop_time
        assert all(a < b for a,b in zip(times,times[1:]))
        for key in rotations:
            q = key.value
            values = (q.w,q.x,q.y,q.z)
            assert all(math.isfinite(value) for value in values)
            quaternion_error = max(quaternion_error,abs(math.sqrt(sum(v*v for v in values))-1))
        for key in translations:
            assert all(math.isfinite(value) for value in xyz(key.value))
        assert math.dist(xyz(translations[0].value),xyz(translations[-1].value)) < .002, (path,name,xyz(translations[0].value),xyz(translations[-1].value))
        a,b = rotations[0].value,rotations[-1].value
        assert abs(abs(a.w*b.w+a.x*b.x+a.y*b.y+a.z*b.z)-1) < .00001
        #translation length is the native parent-child segment, independent of pose
        if any(part in name for part in (b'Calf',b'Foot',b'Forearm',b'Hand',b'HorseLink',b'Finger',b'Toe')):
            old_track = old.interpolator.data
            old_positions = [xyz(key.value) for key in old_track.translations.keys] if old_track and old_track.translations.num_keys else [xyz(old.interpolator.translation)]
            expected = math.sqrt(sum(v*v for v in old_positions[0]))
            assert math.isfinite(expected) and expected < 1000, (path,name,'invalid reference')
            segment_error = max(segment_error,max(abs(math.sqrt(sum(v*v for v in xyz(key.value)))-expected) for key in translations))
    assert quaternion_error < .00001
    assert segment_error < .002, (path,segment_error)
    return {'segment_length_error':segment_error,'quaternion_length_error':quaternion_error,
            'tracks':sequence.num_controlled_blocks}


def validate_tack(path, source):
    native, baseline = load_nif(path), load_nif(source)
    shapes = lambda data: {bytes(b.name):b for b in data.get_global_iterator() if isinstance(b,NifFormat.NiGeometry)}
    actual, original = shapes(native),shapes(baseline)
    assert actual.keys() == original.keys()
    for name in actual:
        a,b = actual[name],original[name]
        assert a.flags == b.flags
        if name != b'Saddle':
            assert [xyz(v) for v in a.data.vertices] == [xyz(v) for v in b.data.vertices]
            continue
        assert list(a.data.get_triangles()) == list(b.data.get_triangles())
        assert a.data.num_vertices == b.data.num_vertices
        assert [bone.name for bone in a.skin_instance.bones] == [bone.name for bone in b.skin_instance.bones]
        assert exact(a.skin_instance.skin_partition,native) == exact(b.skin_instance.skin_partition,baseline)
        for one,two in zip(a.skin_instance.data.bone_list,b.skin_instance.data.bone_list):
            assert [(v.index,v.weight) for v in one.vertex_weights] == [(v.index,v.weight) for v in two.vertex_weights]
        positions = np.array([xyz(v) for v in a.data.vertices])
        normals = np.array([xyz(v) for v in a.data.normals])
        assert np.isfinite(positions).all() and np.isfinite(normals).all()
        assert np.max(np.abs(np.linalg.norm(normals,axis=1)-1)) < .001
        centre = np.array(xyz(a.data.center))
        assert np.max(np.linalg.norm(positions-centre,axis=1)) <= a.data.radius+.001
        triangles = np.array(a.data.get_triangles())
        old_positions = np.array([xyz(v) for v in b.data.vertices])
        old_normals = np.array([xyz(v) for v in b.data.normals])
        def orientation(points,directions):
            p,q,r = (points[triangles[:,i]] for i in range(3))
            return np.einsum('ij,ij->i',np.cross(q-p,r-p),directions[triangles].mean(axis=1))
        before,after = orientation(old_positions,old_normals),orientation(positions,normals)
        assert not np.any((before>1e-4)&(after<-1e-4)), 'outward faces inverted'
    return {'shapes':len(actual),'saddle_vertices':actual[b'Saddle'].data.num_vertices}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--staged',type=Path,default=WORK/'staged')
    parser.add_argument('--expected-files',type=int,default=12)
    args = parser.parse_args()
    report = {}
    for path in sorted((args.staged/'meshes').rglob('*')):
        if path.suffix not in ('.kf','.nif'):
            continue
        relative = path.relative_to(args.staged)
        source = SOURCE/relative
        report[relative.as_posix()] = (validate_clip if path.suffix == '.kf' else validate_tack)(path,source)
    assert len(report) == args.expected_files
    (args.staged/'asset-contract.json').write_text(json.dumps(report,indent=2)+'\n')
    print('native asset contract passed:',len(report),'files')


if __name__ == '__main__':
    main()
