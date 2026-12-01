#!/usr/bin/env python3
"""Prove patrol damage assets preserve the calibrated car and its exterior."""

import configparser
import io
import json
import math
import struct
import subprocess
import tempfile
from pathlib import Path
import numpy as np
from build_patrol_bonnet import ROOT, MODEL, PROP, HINGE, MASS, bonnet_triangles, cut_data, N, ceiling
from build_vehicle_onebody import load
from build_fleet_punctures import selected
from build_truck_puncture import validate_wheel
from validate_fleet_punctures import node_paths
from repair_car_doors import name
from make_esp import manifest_records, value_bytes, build_esp

BASE='4472330'


def validate():
    original=N.Data()
    original.read(io.BytesIO(subprocess.check_output(['git','show',
        f'{BASE}:mod/meshes/drivables/patrol_car/patrol_car_onebody.nif'],cwd=ROOT)))
    car=load(MODEL);prop=load(PROP)
    old,root,debris=original.roots[0],car.roots[0],prop.roots[0]
    before={name(s):s for s in old.tree() if isinstance(s,N.NiTriShape)}
    after={name(s):s for s in root.tree() if isinstance(s,N.NiTriShape)}
    for path,a in node_paths(old).items():
        b=node_paths(root)[path]
        assert a.get_transform().get_hash()==b.get_transform().get_hash() and a.flags==b.flags,path
    assert root.collision_object.get_hash()==old.collision_object.get_hash(),'chassis changed'
    body=before['PatrolCarBody'];moved=set(bonnet_triangles(body.data))
    expected=cut_data(body.data,[t for t in body.data.get_triangles() if t not in moved])
    has_door=any(getattr(n,'name',b'')==b'DoorFL' for n in root.tree())
    if has_door:
        from validate_patrol_door import validate_assets
        validate_assets()
    else:assert expected.get_hash()==after['PatrolCarBody'].data.get_hash(),'remaining body changed'
    for key,a in before.items():
        b=after[key]
        if key!='PatrolCarBody' and not (has_door and key=='PatrolCarBadge'):assert a.get_hash()==b.get_hash(),key
        if has_door and key=='PatrolCarBadge':
            assert a.data.get_hash()==b.data.get_hash(),key
            assert np.max(abs(np.array([(v*a.get_transform(old)).as_tuple() for v in a.data.vertices])
                -np.array([(v*b.get_transform(root)).as_tuple() for v in b.data.vertices])))<.00003,key
        else:assert a.get_transform().get_hash()==b.get_transform().get_hash(),key
        assert [p.get_hash() for p in a.properties]==[p.get_hash() for p in b.properties],key
    assert not after['PatrolCarGlass'].skin_instance
    assert after['PatrolCarGlass'].data.num_triangles==64
    assert any(isinstance(p,N.NiAlphaProperty) for p in after['PatrolCarGlass'].properties)
    #the badge proves which side has the authored door; the opposite side stays open
    badge=after['PatrolCarBadge'];assert min((v*badge.get_transform(root)).y for v in badge.data.vertices)>0
    hood=next(n for n in root.tree() if getattr(n,'name',b'')==b'Hood')
    assert hood.rotation.is_identity() and hood.scale==1
    assert max(abs(a-b) for a,b in zip(hood.translation.as_tuple(),HINGE))<.00001
    panel,inner=list(hood.children)
    assert panel.data.num_triangles==286 and inner.data.num_triangles==238
    expected=cut_data(body.data,bonnet_triangles(body.data))
    assert expected.uv_sets.get_hash()==panel.data.uv_sets.get_hash()
    assert expected.normals.get_hash()==panel.data.normals.get_hash()
    assert expected.vertex_colors.get_hash()==panel.data.vertex_colors.get_hash()
    assert list(expected.get_triangles())==list(panel.data.get_triangles())
    a=np.array([(v*body.get_transform(old)).as_tuple() for v in expected.vertices])
    b=np.array([(v*panel.get_transform(root)).as_tuple() for v in panel.data.vertices])
    assert np.max(abs(a-b))<.00003,'closed exterior moved'
    bay=next(n for n in root.tree() if getattr(n,'name',b'')==b'PatrolEngineBay')
    surface=[(v*panel.get_transform(root)).as_tuple() for v in panel.data.vertices]
    for s in bay.children:
        assert not s.skin_instance
        for v in s.data.vertices:
            point=v*s.get_transform(root)
            cap=ceiling(surface,list(panel.data.get_triangles()),point.x,point.y)
            assert cap is not None and point.z<=cap-2.99,'bay penetrates bonnet'
            assert 69.99<=point.x<=163.01 and -40.01<=point.y<=34.01 and point.z>=50.99
    assert debris.name==b'PatrolBonnetDebris' and len(debris.children)==2
    points=np.array([v.as_tuple() for s in debris.children for v in s.data.vertices])
    assert np.max(abs(points.min(axis=0)+points.max(axis=0)))<.00003
    for source,detached in zip(hood.children,debris.children):
        assert not source.skin_instance and not detached.skin_instance
        assert detached.get_transform().is_identity()
        assert [p.get_hash() for p in source.properties]==[p.get_hash() for p in detached.properties]
        assert source.data.uv_sets.get_hash()==detached.data.uv_sets.get_hash()
        assert list(source.data.get_triangles())==list(detached.data.get_triangles())
        src=np.array([(v*source.get_transform(hood)).as_tuple() for v in source.data.vertices])
        dst=np.array([v.as_tuple() for v in detached.data.vertices]);offset=(src-dst)[0]
        assert np.max(abs(src-dst-offset))<.00003
        for angle in (0,15,30,75):
            a=-math.radians(angle);r=np.array(((math.cos(a),0,math.sin(a)),(0,1,0),(-math.sin(a),0,math.cos(a))))
            for yaw in (0,90,153):
                y=math.radians(yaw);rotation=np.array(((math.cos(y),-math.sin(y),0),(math.sin(y),math.cos(y),0),(0,0,1)))@r
                assert np.max(abs(src@rotation.T-(dst@rotation.T+rotation@offset)))<.00004
    co=debris.collision_object;rb=co.body
    assert co.flags==13 and co.target is debris and type(rb) is N.bhkRigidBody
    assert rb.mass==MASS and rb.motion_system==4 and rb.quality_type==3
    assert abs(rb.restitution-.04)<1e-6 and abs(rb.angular_damping-.2)<1e-6
    assert rb.havok_col_filter.layer==rb.havok_col_filter_copy.layer==10
    assert rb.havok_col_filter.flags_and_part_number==rb.havok_col_filter_copy.flags_and_part_number==0x40
    spans=np.array([getattr(rb.shape.dimensions,a)*2 for a in 'xyz'])
    assert max(abs(spans*7-(points.max(axis=0)-points.min(axis=0))))<.001
    for axis,value in enumerate((rb.inertia.m_11,rb.inertia.m_22,rb.inertia.m_33)):
        assert abs(value-MASS/12*sum(spans[i]**2 for i in range(3) if i!=axis))<.0003
    manifest=json.loads((ROOT/'tools/esp_manifest.json').read_text())
    record=next(r for r in manifest_records(manifest) if r.get('editor_id')=='DrvPatrolBonnet')
    assert record['signature']=='MSTT' and record['form_id']=='01000B9A'
    fields={s['type']:value_bytes(s) for s in record['subrecords']};bounds=struct.unpack('<6h',fields['OBND'])
    assert fields['MODL']==b'drivables\\patrol_car\\patrol_car_bonnetprop.nif\0'
    assert all(bounds[a]<=p[a]<=bounds[a+3] for p in points for a in range(3))
    assert (ROOT/'dist/New Vegas Drivables.esm').read_bytes()==build_esp(manifest)
    config=configparser.ConfigParser(strict=False,interpolation=None);config.read(ROOT/'config/NewVegasDrivables.ini')
    assert all(config['Vehicle14'][key]=='1' for key in ('bHoodDamage','bGlassShatter','bTyrePop'))
    baseline=configparser.ConfigParser(strict=False,interpolation=None)
    baseline.read_string(subprocess.check_output(['git','show',f'{BASE}:config/NewVegasDrivables.ini'],cwd=ROOT,text=True))
    supply=('fFuelCap','fFuelBase','bFuel','bFuelCells','bReactorCoolant')
    assert all(config['Vehicle14'][k]==v for k,v in baseline['Vehicle14'].items() if k not in supply),'patrol calibration changed'
    with tempfile.TemporaryDirectory(prefix='patrol-tyres-') as temp:
        binary=Path(temp)/'tyres'
        subprocess.run(['g++','-std=c++17','-O2',str(ROOT/'tests/TyreDeformationHarness.cpp'),'-o',str(binary)],check=True)
        count=0
        for wheel,s,_,prefix in selected(root,'patrol_car'):
            count+=1;entry=validate_wheel(wheel,s,prefix);radius,bead=entry['radius'],entry['bead']
            base=[v.as_tuple() for v in s.get_skin_deformation()[0]]
            fixed=[i for i,p in enumerate(base) if math.hypot(p[0],p[2])<=bead];assert fixed
            for angle,contact,flat in ((0,1,0),(0,1,1),(math.pi/8,1,1),(math.pi/2,1,1),(math.pi,1,1),(0,0,1),(1.3,1,0)):
                result=subprocess.run([str(binary),str(radius),str(bead),str(angle),str(contact),str(flat)],check=True,text=True,capture_output=True)
                poses=[tuple(map(float,line.split(','))) for line in result.stdout.splitlines()];assert len(poses)==16
                for bone,(x,z,scale) in zip(list(s.skin_instance.bones)[1:],poses):bone.translation.x,bone.translation.z,bone.scale=x,z,scale
                deformed=[v.as_tuple() for v in s.get_skin_deformation()[0]]
                assert max(math.dist(base[i],deformed[i]) for i in fixed)<.001,'rim moved'
                if not flat:assert max(math.dist(p,q) for p,q in zip(base,deformed))<.001,'repair changed'
                if flat and contact:
                    drop=float(result.stderr.strip().removeprefix('drop='))
                    bottom=min(-math.sin(angle)*p[0]+math.cos(angle)*p[2] for p in deformed)
                    assert max(0,-bottom-(radius-drop))<1.5,'tyre penetration'
            print(name(wheel),'puncture, rotation, unsupported, rim and repair PASS')
        assert count==4
    print('Patrol bonnet, engine bay, prop, exterior, existing glass, chassis and calibration PASS')


if __name__=='__main__':validate()
