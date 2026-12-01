#!/usr/bin/env python3
"""Check Old Rusty's shipped damage assets against its previously calibrated model."""

import configparser
import io
import json
import math
import struct
import subprocess
import tempfile
from pathlib import Path
import numpy as np
from pyffi.formats.nif import NifFormat as N
from build_old_rusty_bonnet import ROOT, MODEL, PROP, HINGE, MASS, bonnet_triangles, cut_data
from build_vehicle_onebody import load
from build_vehicle_door_props import rigid_owner
from build_fleet_punctures import selected
from build_truck_puncture import validate_wheel
from validate_fleet_punctures import node_paths
from repair_car_doors import name
from make_esp import manifest_records, value_bytes, build_esp


def validate():
    original=N.Data()
    original.read(io.BytesIO(subprocess.check_output(['git','show',
        'f397aa2:mod/meshes/drivables/old_rusty_car/old_rusty_car_onebody.nif'],cwd=ROOT)))
    car=load(MODEL);prop=load(PROP)
    old,root,debris=original.roots[0],car.roots[0],prop.roots[0]
    before={name(s):s for s in old.tree() if isinstance(s,N.NiTriShape)}
    after={name(s):s for s in root.tree() if isinstance(s,N.NiTriShape)}
    assert before.keys()<=after.keys()
    oldnodes,newnodes=node_paths(old),node_paths(root)
    for path,a in oldnodes.items():
        b=newnodes[path]
        assert a.get_transform().get_hash()==b.get_transform().get_hash() and a.flags==b.flags,path
    assert root.collision_object.get_hash()==old.collision_object.get_hash(), 'chassis collision changed'
    body=before['OldRustyCarBody'];newbody=after['OldRustyCarBody']
    moved=set(bonnet_triangles(body.data))
    owners=rigid_owner(body)
    for i,bone in enumerate(body.skin_instance.bones):
        part=after['OldRustyCarBody' if name(bone)=='Body' else 'OldRustyCarBody_'+name(bone)]
        assert not part.skin_instance
        parent=next(n for n in root.tree() if isinstance(n,N.NiNode) and part in n.children)
        assert name(parent)==name(bone)
        expected=[t for t in body.data.get_triangles() if t not in moved and owners[t[0]]==i]
        actual=list(part.data.get_triangles())
        assert len(expected)==len(actual)
        src=[v for t in expected for v in t];dst=[v for t in actual for v in t]
        for attr in ('normals','vertex_colors'):
            if not len(getattr(body.data,attr)):continue
            assert [getattr(body.data,attr)[v].get_hash() for v in src]==[getattr(part.data,attr)[v].get_hash() for v in dst]
        assert [body.data.uv_sets[0][v].get_hash() for v in src]==[part.data.uv_sets[0][v].get_hash() for v in dst]
        original_rotation=bone.rotation.get_copy();new_rotation=parent.rotation.get_copy()
        for angle in (0,30,65,90):
            radians=math.radians(angle)
            for node in (bone,parent):
                node.rotation.set_identity()
                node.rotation.m_11=node.rotation.m_22=math.cos(radians)
                node.rotation.m_12=math.sin(radians);node.rotation.m_21=-math.sin(radians)
            bind=body.skin_instance.data.bone_list[i].skin_transform.get_transform()
            source_transform=bind*bone.get_transform(old);dest_transform=part.get_transform(root)
            a=np.array([(body.data.vertices[v]*source_transform).as_tuple() for v in src])
            b=np.array([(part.data.vertices[v]*dest_transform).as_tuple() for v in dst])
            assert np.max(abs(a-b))<.00003, ('rigid surface moved',name(bone),angle)
        bone.rotation=original_rotation;parent.rotation=new_rotation
        for p in part.properties:
            if isinstance(p,N.BSShaderPPLightingProperty):p.shader_flags.sf_skinned=True
        assert [p.get_hash() for p in body.properties]==[p.get_hash() for p in part.properties]
        for p in part.properties:
            if isinstance(p,N.BSShaderPPLightingProperty):p.shader_flags.sf_skinned=False
    for key,a in before.items():
        b=after[key]
        if key=='OldRustyCarBody':continue
        assert a.get_hash()==b.get_hash(),key
        assert [p.get_hash() for p in a.properties]==[p.get_hash() for p in b.properties],key
    hood=next(n for n in root.tree() if getattr(n,'name',b'')==b'Hood')
    assert hood.rotation.is_identity() and hood.scale==1
    assert max(abs(a-b) for a,b in zip(hood.translation.as_tuple(),HINGE))<.00001
    panel=after['OldRustyBonnetPanel'];inner=after['OldRustyBonnetInner']
    assert list(hood.children)==[panel,inner] and panel.data.num_triangles==510 and inner.data.num_triangles==492
    expected=cut_data(body.data,bonnet_triangles(body.data))
    assert expected.uv_sets.get_hash()==panel.data.uv_sets.get_hash()
    assert expected.normals.get_hash()==panel.data.normals.get_hash()
    a=np.array([v.as_tuple() for v in expected.vertices])
    b=np.array([(v*panel.get_transform(root)).as_tuple() for v in panel.data.vertices])
    assert np.max(abs(a-b))<.00002, 'closed bonnet moved'
    assert list(expected.get_triangles())==list(panel.data.get_triangles())
    assert debris.name==b'OldRustyBonnetDebris' and len(debris.children)==2
    for source,detached in zip(hood.children,debris.children):
        assert not source.skin_instance and not detached.skin_instance
        assert [p.get_hash() for p in source.properties]==[p.get_hash() for p in detached.properties]
        assert source.data.uv_sets.get_hash()==detached.data.uv_sets.get_hash()
        assert list(source.data.get_triangles())==list(detached.data.get_triangles())
        assert not next(p for p in source.properties if isinstance(p,N.BSShaderPPLightingProperty)).shader_flags.sf_skinned
        src=np.array([v.as_tuple() for v in source.data.vertices]);dst=np.array([v.as_tuple() for v in detached.data.vertices])
        offset=(src-dst)[0]
        assert np.max(abs(src-dst-offset))<.00002
        for angle in (0,15,30,75):
            a=-math.radians(angle);r=np.array(((math.cos(a),0,math.sin(a)),(0,1,0),(-math.sin(a),0,math.cos(a))))
            for yaw in (0,90,153):
                y=math.radians(yaw);rotation=np.array(((math.cos(y),-math.sin(y),0),(math.sin(y),math.cos(y),0),(0,0,1)))@r
                assert np.max(abs(src@rotation.T-(dst@rotation.T+rotation@offset)))<.00003
    collision=debris.collision_object;rb=collision.body
    assert collision.flags==13 and collision.target is debris and type(rb) is N.bhkRigidBody
    assert rb.mass==MASS and rb.motion_system==4 and rb.quality_type==3
    assert abs(rb.restitution-.04)<1e-6 and abs(rb.angular_damping-.2)<1e-6
    assert rb.havok_col_filter.layer==rb.havok_col_filter_copy.layer==10
    assert rb.havok_col_filter.flags_and_part_number==rb.havok_col_filter_copy.flags_and_part_number==0x40
    points=np.array([v.as_tuple() for s in debris.children for v in s.data.vertices])
    assert np.max(abs(points.min(axis=0)+points.max(axis=0)))<.00003
    spans=np.array([getattr(rb.shape.dimensions,a)*2 for a in 'xyz'])
    assert max(abs(spans*7-(points.max(axis=0)-points.min(axis=0))))<.001
    for axis,value in enumerate((rb.inertia.m_11,rb.inertia.m_22,rb.inertia.m_33)):
        assert abs(value-MASS/12*sum(spans[i]**2 for i in range(3) if i!=axis))<.0003
    manifest=json.loads((ROOT/'tools/esp_manifest.json').read_text())
    record=next(r for r in manifest_records(manifest) if r.get('editor_id')=='DrvOldRustyBonnet')
    assert record['signature']=='MSTT' and record['form_id']=='01000B99'
    fields={s['type']:value_bytes(s) for s in record['subrecords']}
    bounds=struct.unpack('<6h',fields['OBND'])
    assert fields['MODL']==b'drivables\\old_rusty_car\\old_rusty_car_bonnetprop.nif\0'
    assert all(bounds[a]<=p[a]<=bounds[a+3] for p in points for a in range(3))
    assert (ROOT/'dist/New Vegas Drivables.esm').read_bytes()==build_esp(manifest)
    config=configparser.ConfigParser(strict=False,interpolation=None);config.read(ROOT/'config/NewVegasDrivables.ini')
    assert all(config['Vehicle7'][key]=='1' for key in ('bHoodDamage','bGlassShatter','bTyrePop'))
    with tempfile.TemporaryDirectory(prefix='old-rusty-tyres-') as temp:
        binary=Path(temp)/'tyres'
        subprocess.run(['g++','-std=c++17','-O2',str(ROOT/'tests/TyreDeformationHarness.cpp'),'-o',str(binary)],check=True)
        for wheel,s,_,prefix in selected(root,'old_rusty_car'):
            entry=validate_wheel(wheel,s,prefix);radius,bead=entry['radius'],entry['bead']
            base=[v.as_tuple() for v in s.get_skin_deformation()[0]]
            fixed=[i for i,p in enumerate(base) if math.hypot(p[0],p[2])<=bead]
            assert fixed
            for angle,contact,flat in ((0,1,0),(0,1,1),(math.pi/8,1,1),(math.pi/2,1,1),(math.pi,1,1),(0,0,1),(1.3,1,0)):
                result=subprocess.run([str(binary),str(radius),str(bead),str(angle),str(contact),str(flat)],check=True,text=True,capture_output=True)
                poses=[tuple(map(float,line.split(','))) for line in result.stdout.splitlines()]
                assert len(poses)==16
                for bone,(x,z,scale) in zip(list(s.skin_instance.bones)[1:],poses):
                    bone.translation.x,bone.translation.z,bone.scale=x,z,scale
                deformed=[v.as_tuple() for v in s.get_skin_deformation()[0]]
                assert max(math.dist(base[i],deformed[i]) for i in fixed)<.001,'rim moved'
                if not flat:assert max(math.dist(p,q) for p,q in zip(base,deformed))<.001,'repair pose changed'
                if flat and contact:
                    drop=float(result.stderr.strip().removeprefix('drop='))
                    bottom=min(-math.sin(angle)*p[0]+math.cos(angle)*p[2] for p in deformed)
                    assert max(0,-bottom-(radius-drop))<1.5,'tyre ground penetration'
            print(wheel.name.decode(),'puncture, rotation, unsupported, rigid rim and repair PASS')
    print('Old Rusty bonnet/badge, original engine bay, doors, windscreen, chassis and four tyres PASS')


if __name__=='__main__':validate()
