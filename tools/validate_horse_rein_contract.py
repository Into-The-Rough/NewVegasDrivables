"""Check native rein topology, skin partitions and preservation of horse tracks."""
import json
from pathlib import Path
from horse_motion_sources import SOURCE

import numpy as np
from pyffi.formats.nif import NifFormat
from validate_hap_rider_kf import load_nif

ROOT=Path(__file__).resolve().parents[1]
WORK=ROOT/'build/horse-motion-implementation'


def xyz(value):return (value.x,value.y,value.z)


def skin_weights(shape):
    result=[{} for _ in shape.data.vertices]
    skin=shape.skin_instance
    for bone,entry in enumerate(skin.data.bone_list):
        for weight in entry.vertex_weights:
            result[weight.index][bone]=weight.weight
    assert all(abs(sum(row.values())-1)<1e-5 for row in result)
    for block in skin.skin_partition.skin_partition_blocks:
        assert block.num_strips==0
        for local,vertex in enumerate(block.vertex_map):
            actual={block.bones[b]:w for b,w in zip(block.bone_indices[local],block.vertex_weights[local]) if w>1e-7}
            expected={b:w for b,w in result[vertex].items() if w>1e-7}
            assert actual.keys()==expected.keys()
            assert all(abs(actual[b]-expected[b])<1e-5 for b in actual)
        triangles={tuple(block.vertex_map[v] for v in (t.v_1,t.v_2,t.v_3)) for t in block.triangles}
        def cyclic(t):return min(t,t[1:]+t[:1],t[2:]+t[:2])
        assert {cyclic(t) for t in triangles}<={cyclic(tuple(t)) for t in shape.data.get_triangles()}
    return result


def main():
    folder=WORK/'full-staged/meshes/drivables/hap_horse'
    report={'meshes':{},'clips':{}}
    for path in sorted(folder.glob('horse_creature*.nif')):
        data,source=load_nif(path),load_nif(WORK/'staged/meshes/drivables/hap_horse'/path.name)
        shapes=lambda d:{b.name:b for b in d.get_global_iterator() if isinstance(b,NifFormat.NiGeometry)}
        actual,old=shapes(data),shapes(source)
        assert set(actual)-set(old)=={b'Mounted Reins L',b'Mounted Reins R'}
        for name,shape in old.items():
            assert actual[name].flags==shape.flags
            assert actual[name].data.get_hash()==shape.data.get_hash()
            assert actual[name].skin_instance.data.get_hash()==shape.skin_instance.data.get_hash()
        for side in ('L','R'):
            shape=actual[('Mounted Reins '+side).encode()]
            assert shape.flags&1 and shape.data.num_vertices==96 and shape.data.num_triangles==120
            assert [bone.name for bone in shape.skin_instance.bones]==[
                ('DrvHorseReinGrip'+side).encode(),('Reins_Bn_Head_'+side).encode(),('DrvHorseReinGuide'+side).encode()]
            weights=skin_weights(shape)
            assert sum(row.get(1,0)>.999 for row in weights)>=4
            points=np.array([xyz(v) for v in shape.data.vertices])
            normals=np.array([xyz(v) for v in shape.data.normals])
            assert np.isfinite(points).all() and np.isfinite(normals).all()
            assert np.max(abs(np.linalg.norm(normals,axis=1)-1))<.001
            assert np.max(np.linalg.norm(points-np.array(xyz(shape.data.center)),axis=1))<=shape.data.radius+.001
            assert [p.get_hash() for p in shape.properties]==[p.get_hash() for p in old[b'Tether Lead'].properties]
        left,right=actual[b'Mounted Reins L'],actual[b'Mounted Reins R']
        shaders=[id(p) for s in (left,right,actual[b'Tether Lead']) for p in s.properties
                 if isinstance(p,NifFormat.BSShaderPPLightingProperty)]
        assert len(shaders)==len(set(shaders))==3
        for a,b in zip(left.data.vertices,right.data.vertices):
            assert np.linalg.norm(np.array((-a.x,a.y,a.z))-np.array(xyz(b)))<.001
        for a,b in zip(left.data.normals,right.data.normals):
            assert np.linalg.norm(np.array((-a.x,a.y,a.z))-np.array(xyz(b)))<.001
        assert [(t.v_1,t.v_3,t.v_2) for t in left.data.triangles]==list(right.data.get_triangles())
        report['meshes'][path.name]='preserved source; mirrored winding/normals; normalized matched skin partitions'
    assert len(report['meshes'])==6
    skeleton=load_nif(folder/'skeleton.nif')
    baseline=load_nif(SOURCE/'meshes/drivables/hap_horse/skeleton.nif')
    nodes=lambda d:{b.name:b for b in d.get_global_iterator() if isinstance(b,NifFormat.NiNode)}
    actual,old=nodes(skeleton),nodes(baseline)
    expected={('DrvHorseRein'+part+side).encode() for part in ('Grip','Guide') for side in ('L','R')}
    assert set(actual)-set(old)==expected
    for name,node in old.items():
        assert actual[name].get_transform().get_hash()==node.get_transform().get_hash()
        assert actual[name].flags==node.flags
        assert {c.name for c in node.children if c}<={c.name for c in actual[name].children if c}
    for side in ('L','R'):
        for part,parent in [('Grip',b'Bip01 Spine2'),('Guide',b'Bip01 Neck1')]:
            assert ('DrvHorseRein'+part+side).encode() in {c.name for c in actual[parent].children if c}
    resting=load_nif(folder/'reins_stowed.kf').roots[0]
    assert resting.name==b'DrvHorseReins_Stowed' and resting.num_controlled_blocks==4
    assert resting.start_time==0 and resting.stop_time==1 and resting.frequency==1 and resting.cycle_type==0
    assert {b.get_node_name() for b in resting.controlled_blocks}==expected
    assert [(k.time,k.value) for k in resting.text_keys.text_keys]==[(0,b'start'),(1,b'end')]
    for block in resting.controlled_blocks:
        assert block.priority==100 and block.controller_type==b'NiTransformController'
        track=block.interpolator.data
        assert [k.time for k in track.quaternion_keys]==[0,1]
        assert [k.time for k in track.translations.keys]==[0,1]
        assert track.quaternion_keys[0].value.get_hash()==track.quaternion_keys[1].value.get_hash()
        assert track.translations.keys[0].value.get_hash()==track.translations.keys[1].value.get_hash()
    report['skeleton']='four additive bones; original transforms, flags and parentage preserved'
    report['resting']='four constant priority-100 tracks; loop and binding contract checked'
    entries=json.loads((WORK/'reins/report.json').read_text())
    for gait,entry in entries.items():
        relative=Path('meshes/drivables/hap_horse')/entry['horse_clip']
        old=(WORK/'staged' if gait.startswith('Canter') else WORK/'shared-horse' if gait.startswith('Sprint') else SOURCE)/relative
        data,source=load_nif(WORK/'full-staged'/relative),load_nif(old)
        seq,baseline=data.roots[0],source.roots[0]
        assert seq.stop_time==baseline.stop_time and seq.cycle_type==baseline.cycle_type
        assert seq.text_keys.get_hash()==baseline.text_keys.get_hash()
        assert seq.num_controlled_blocks==baseline.num_controlled_blocks+4
        for a,b in zip(seq.controlled_blocks,baseline.controlled_blocks):assert a.get_hash()==b.get_hash()
        for block in list(seq.controlled_blocks)[baseline.num_controlled_blocks:]:
            assert block.get_node_name().startswith(b'DrvHorseRein') and block.priority==30
            track=block.interpolator.data
            assert len(track.quaternion_keys)==entry['samples']
            assert abs(track.quaternion_keys[-1].time-seq.stop_time)<1e-6
            for key in track.quaternion_keys:
                q=key.value
                assert abs(sum(v*v for v in (q.w,q.x,q.y,q.z))-1)<.001
        report['clips'][gait]='original tracks and events preserved; four normalized rein tracks'
    (WORK/'reins-native-contract.json').write_text(json.dumps(report,indent=2)+'\n')
    print('REIN NATIVE CONTRACT PASS',len(report['meshes']),'coats',len(report['clips']),'clips')


if __name__=='__main__':main()
