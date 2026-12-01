#!/usr/bin/env python3
"""Check the bonnet asset against the pre-bonnet car and its opening sweep."""

import argparse
import io
import json
import math
import subprocess
from collections import Counter
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat
from build_highwayman_bonnet import ROOT, WORK, MODEL, NODE, BAY, HINGE, preview
from build_vehicle_onebody import load
from build_vehicle_door_props import rigid_owner
from validate_car_door_repairs import skin_contract, aperture
from validate_pedestrian_bonnet_collision import validate_bonnet_collision


def name(b):
    return b.name.decode() if getattr(b,'name',None) else ''


def door_surface(shape, owner):
    owners = rigid_owner(shape)
    index = next(i for i,b in enumerate(shape.skin_instance.bones) if b.name==owner)
    return sorted(tuple(tuple(getattr(shape.data.vertices[v],a) for a in 'xyz')
                        for v in triangle) for triangle in shape.data.get_triangles()
                  if all(owners[v]==index for v in triangle))


def intersections(segments, triangles):
    lo,hi = triangles.min(axis=1),triangles.max(axis=1)
    hits = []
    for edge_index,(start,end) in enumerate(segments):
        mask = ((hi>=np.minimum(start,end)-1e-5)&(lo<=np.maximum(start,end)+1e-5)).all(axis=1)
        indices = np.flatnonzero(mask)
        if not len(indices):
            continue
        a,b,c = triangles[indices].transpose(1,0,2)
        d,e1,e2 = end-start,b-a,c-a
        p = np.cross(np.broadcast_to(d,e2.shape),e2)
        det = np.einsum('ij,ij->i',e1,p)
        good = abs(det)>1e-8
        inverse = np.zeros_like(det)
        inverse[good]=1/det[good]
        tvec=start-a
        u=np.einsum('ij,ij->i',tvec,p)*inverse
        q=np.cross(tvec,e1)
        v=q@d*inverse
        t=np.einsum('ij,ij->i',e2,q)*inverse
        good &= (u>1e-5)&(v>1e-5)&(u+v<1-1e-5)&(t>1e-5)&(t<1-1e-5)
        for index in np.flatnonzero(good):
            hits.append((edge_index,int(indices[index]),(start+t[index]*d).tolist()))
    return hits


def edges(triangles):
    array = np.concatenate([triangles[:,[a,b]] for a,b in ((0,1),(1,2),(2,0))])
    result = {}
    for a,b in array:
        key = tuple(sorted((tuple(np.round(a,5)),tuple(np.round(b,5)))))
        result[key]=(a,b)
    return np.array(list(result.values()))


def sweep(records):
    moving, fixed, labels = [],[],[]
    for record in records:
        triangles = np.array(record['vertices'])[np.array(record['triangles'])]
        if record['name']=='HighwaymanBonnetOuter':
            moving.extend(triangles)
        elif record['name'].startswith('HighwaymanBay_') or record['name']=='HighwaymanBody3':
            selected = triangles[(triangles[:,:,0].min(axis=1)>77)
                                 &(triangles[:,:,0].max(axis=1)<166)
                                 &(abs(triangles[:,:,1]).max(axis=1)<51)]
            fixed.extend(selected)
            labels.extend([record['name']]*len(selected))
    moving,fixed = np.array(moving),np.array(fixed)
    static_edges = edges(fixed)
    report = []
    for angle in (0,5,15,30,45,65,75):
        a=-math.radians(angle)
        rotation=np.array(((math.cos(a),0,math.sin(a)),(0,1,0),(-math.sin(a),0,math.cos(a))))
        transformed=(moving-np.array(HINGE))@rotation.T+np.array(HINGE)
        hits = intersections(edges(transformed),fixed)
        back = intersections(static_edges,transformed)
        report.append(dict(angle=angle, panel_edges=len(hits), machinery_edges=len(back),
                           examples=[(labels[i],p) for _,i,p in hits[:8]]+[("machinery",p) for _,_,p in back[:8]]))
        print('sweep',report[-1],flush=True)
    return report


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--model',type=Path,default=WORK/'highwayman_bonnet.nif')
    parser.add_argument('--baseline',type=Path)
    parser.add_argument('--sweep',action='store_true')
    args=parser.parse_args()
    if args.baseline:
        base=load(args.baseline)
    else:
        base=NifFormat.Data()
        base.read(io.BytesIO(subprocess.check_output(['git','show',
            'b15313e:mod/meshes/drivables/highwayman/highwayman_onebody.nif'],cwd=ROOT)))
    model=load(args.model)
    root=model.roots[0]
    before={name(b):b for b in base.roots[0].tree() if isinstance(b,NifFormat.NiAVObject)}
    after={name(b):b for b in root.tree() if isinstance(b,NifFormat.NiAVObject)}
    counts=[Counter(name(b) for b in r.tree() if isinstance(b,NifFormat.NiAVObject))
            for r in (base.roots[0],root)]
    for key,count in counts[1].items():
        assert count==counts[0].get(key,1),key
    validate_bonnet_collision(base,model,'HighwaymanBonnet')
    assert [b.get_hash() for b in root.extra_data_list]==[b.get_hash() for b in base.roots[0].extra_data_list]
    for key,original in before.items():
        actual=after[key]
        assert actual.get_transform().get_hash()==original.get_transform().get_hash(),key
        assert actual.flags==original.flags,key
        if isinstance(original,NifFormat.NiTriShape):
            assert [p.get_hash() for p in actual.properties]==[p.get_hash() for p in original.properties],key
            if key!='HighwaymanBody0':
                assert actual.get_hash()==original.get_hash(),key
    for key in ('HighwaymanBody0','HighwaymanBody1'):
        skin_contract(after[key],root)
        for door in (b'DoorFL',b'DoorFR'):
            assert door_surface(after[key],door)==door_surface(before[key],door),key
    aperture('highwayman',after)
    for key in ('WheelFL','WheelFR','WheelRL','WheelRR'):
        assert before[key].get_hash()==after[key].get_hash(),key
    assert 'Hood' not in after, 'must not opt into the Corvega prop runtime'
    assert after[NODE.decode()].translation.as_tuple()==HINGE
    assert after[NODE.decode()] in after['Body'].children
    assert after[BAY.decode()] in after['Body'].children
    assert len([b for b in model.get_global_iterator() if type(b).__name__.startswith('bhkRigidBody')])==1
    total=0
    for key,shape in after.items():
        if key in before or not isinstance(shape,NifFormat.NiTriShape):
            continue
        assert shape.skin_instance is None and shape.collision_object is None,key
        data=shape.data
        assert 0<data.num_vertices<65536 and 0<data.num_triangles<65536,key
        assert len(data.normals)==len(data.vertices)==len(data.uv_sets[0]),key
        points=np.array([v.as_tuple() for v in data.vertices])
        normals=np.array([v.as_tuple() for v in data.normals])
        assert np.isfinite(points).all() and np.isfinite(normals).all(),key
        assert np.max(abs(np.linalg.norm(normals,axis=1)-1))<.002,key
        assert np.max(np.linalg.norm(points-np.array(data.center.as_tuple()),axis=1))<=data.radius+.001,key
        assert not any(p.shader_flags.sf_skinned for p in shape.properties
                       if isinstance(p,NifFormat.BSShaderPPLightingProperty)),key
        for prop in shape.properties:
            if isinstance(prop,NifFormat.BSShaderPPLightingProperty):
                for texture in prop.texture_set.textures:
                    if texture:
                        assert (ROOT/'mod'/texture.decode().replace('\\','/')).is_file(),texture
        total+=data.num_triangles
    print('preservation, doors, wheel rigs, collision, bounds, normals, materials PASS;',total,'added-part triangles')
    if args.sweep:
        preview(model,WORK/'preview_geometry.json')
        report=sweep(json.loads((WORK/'preview_geometry.json').read_text())['meshes'])
        (WORK/'sweep_report.json').write_text(json.dumps(report,indent=2))
        assert not any(r['panel_edges'] or r['machinery_edges'] for r in report),'bonnet intersects machinery'


if __name__=='__main__':
    main()
