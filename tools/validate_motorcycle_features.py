"""Check the shipped mesh, debris records and rider reach without starting the game."""
import io
import json
import math
import sys
from pathlib import Path

import numpy as np
from author_motorcycle_mudguard import ROOT, TARGET, load, find, parent, points, validate, check_motion, LAMPS, SHAPE
from pyffi.formats.nif import NifFormat as N
from make_esp import DEFAULT_MANIFEST, manifest_records, build_esp
from validate_motorcycle_rider_kf import load_nif, animation_pose, vehicle_point


def main():
    model=load(TARGET)
    root=model.roots[0]
    validate(root)
    check_motion(root)
    rows=json.loads((ROOT/'docs/motorcycle-research/trim_geometry.json').read_text())
    records=list(manifest_records(json.loads(DEFAULT_MANIFEST.read_text())))
    for row in rows:
        node=find(root,row['node'].encode())
        shapes=list(node.children)
        expected = [SHAPE, *LAMPS] if row['label']=='Mudguard' else [b'Moto_Trunk_']
        assert [shape.name for shape in shapes] == expected
        assert all(not shape.skin_instance and not shape.controller for shape in shapes)
        assert node.get_transform().is_identity()
        vertices=np.concatenate([points(shape,root) for shape in shapes])
        assert np.allclose(vertices.min(0),row['minimum'],atol=.001)
        assert np.allclose(vertices.max(0),row['maximum'],atol=.001)
        prop=load(TARGET.with_name('motorcycle_'+row['label'].lower()+'_debris.nif'))
        debris=prop.roots[0]
        assert debris.name.decode()==row['marker']
        assert debris.collision_object.body.mass in (3,5)
        assert debris.collision_object.body.havok_col_filter.flags_and_part_number==0x40
        #native spawn uses the live wrapper's rotation and scaled centre, at unit debris scale
        transform=np.array(node.get_transform(root).as_list())
        scale=np.linalg.norm(transform[0,:3])
        rotation=transform[:3,:3]/scale
        center=np.array(row['offset'])@transform[:3,:3]+transform[3,:3]
        assert len(debris.children)==len(shapes)
        for attached, detached_shape in zip(shapes, debris.children):
            assert list(attached.data.get_triangles()) == list(detached_shape.data.get_triangles())
            assert attached.flags == detached_shape.flags
            assert [p.get_hash() for p in attached.properties] == [p.get_hash() for p in detached_shape.properties]
        detached=np.concatenate([points(shape,debris) for shape in debris.children])@rotation+center
        assert np.allclose(detached,vertices,atol=.002),row['label']
        record=next(r for r in records if int(r['form_id'],16)&0xffffff==row['prop'])
        assert record['signature']=='MSTT'
        assert any(s['type']=='MODL' and row['label'].lower()+'_debris.nif' in s['text'] for s in record['subrecords'])
    for state in ('Up','Down'):
        stand=find(root,('DrvMotorcycleStand'+state).encode())
        assert bool(stand.flags&1)==(state=='Down') and len(stand.children)==2
        for shape in stand.children:
            assert shape.data.num_triangles and shape.data.has_normals and shape.data.num_uv_sets==1
            assert any(isinstance(p,N.BSShaderPPLightingProperty) for p in shape.properties)
            assert np.isfinite(points(shape,root)).all()
    for side,kind in [(0,'Brake'),(1,'Reverse')]:
        suffix='L' if side==0 else 'R'
        find(root,('RearLamp'+kind+'Glow'+suffix).encode())
        assert find(root,(f'RearLampDead{side}'+kind).encode()).flags&1
        for layer in ('Lens','Glow'):
            assert bool(find(root,(f'RearLampIntact{side}'+layer).encode()).flags&1)==(layer=='Glow')
    #the convex shell covers the central frame. neither prop adds/removes collision lobes
    hull=np.array([v.as_list()[:3] for v in root.collision_object.body.shape.vertices])*7
    assert np.allclose(hull.min(0),[-50,-15,20],atol=.001)
    assert np.allclose(hull.max(0),[71,15,68],atol=.001)
    skeleton=load_nif(ROOT/'assets/work/wheelchair/rider_sources/vanilla_skeleton.nif')
    sequence=load_nif(ROOT/'mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvMotorcycleRider.kf').roots[0]
    evaluate=animation_pose(skeleton,sequence)
    #flat bind-pose boots have sole-up along local -x, not along ankle-to-toe
    raw_root=skeleton.roots[0]
    foot=find(raw_root,b'Bip01 L Foot')
    toe=find(raw_root,b'Bip01 L Toe0')
    foot_frame=np.array(foot.get_transform(raw_root).get_matrix_33().as_list())
    assert np.allclose(-foot_frame[0],[0,0,1],atol=.0001)
    toe_delta=np.array(toe.get_transform(raw_root).get_translation().as_list())-np.array(foot.get_transform(raw_root).get_translation().as_list())
    assert toe_delta[2]<-5 and abs(math.degrees(math.atan2(-toe_delta[2],np.linalg.norm(toe_delta[:2])))-26.64)<.1
    margins=[]
    for side in ('L','R'):
        for bones in (('Thigh','Calf','Foot'),('UpperArm','Forearm','Hand')):
            p=[np.array(vehicle_point(evaluate(('Bip01 '+side+' '+b).encode())[1]))+[0,0,4.5] for b in bones]
            reach=sum(math.dist(a,b) for a,b in zip(p,p[1:]))
            target=np.array([11,-27,12.2]) if side=='L' and bones[0]=='Thigh' else p[-1]
            for weight in np.linspace(0,1,31):
                shifted=p[0]+(np.array([0,-8,-8]) if bones[0]=='Thigh' else 0)
                endpoint=p[-1]+(target-p[-1])*weight
                margins.append(reach-math.dist(shifted,endpoint))
    assert min(margins)>.05, min(margins)
    assert build_esp(json.loads(DEFAULT_MANIFEST.read_text()))==(ROOT/'dist/New Vegas Drivables.esm').read_bytes()
    print(f'motorcycle assets: debris matches all mudguard/lamp/rack meshes and materials; stand shader, rear layers, ESP and historical reach fixture passed (margin {min(margins):.3f})')


if __name__=='__main__':
    main()
