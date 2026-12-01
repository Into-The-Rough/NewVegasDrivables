#!/usr/bin/env python3
"""Check closed-pose preservation, door ownership, fixed floor and single-side debris."""

import configparser
import io
import json
import math
import struct
import subprocess
import tempfile
from pathlib import Path
import numpy as np
from build_patrol_door import ROOT, MODEL, HINGE, author, N
from build_vehicle_onebody import load
from build_vehicle_door_props import door_parts, profile_line, collision_lateral_bounds
from repair_car_doors import name, same_surface
from split_truck_doors import area_moments
from validate_fleet_punctures import node_paths
from make_esp import manifest_records, value_bytes, build_esp

BASE='782e0b8'


def baseline():
    model=N.Data();model.read(io.BytesIO(subprocess.check_output(['git','show',
        f'{BASE}:mod/meshes/drivables/patrol_car/patrol_car_onebody.nif'],cwd=ROOT)))
    return model


def positions(shape,root):
    return np.array([(v*shape.get_transform(root)).as_tuple() for v in shape.data.vertices])


def validate_assets():
    original=baseline();car=load(MODEL);old,root=original.roots[0],car.roots[0]
    before={name(s):s for s in old.tree() if isinstance(s,N.NiTriShape)}
    after={name(s):s for s in root.tree() if isinstance(s,N.NiTriShape)}
    assert set(after)-set(before)=={'PatrolDoorPanel','PatrolDoorSill'}
    assert root.collision_object.get_hash()==old.collision_object.get_hash(),'chassis changed'
    for path,node in node_paths(old).items():
        current=node_paths(root)[path]
        assert node.get_transform().get_hash()==current.get_transform().get_hash() and node.flags==current.flags,path
    for key,source in before.items():
        current=after[key]
        if key not in ('PatrolCarBody','PatrolCarBadge'):assert current.get_hash()==source.get_hash(),key
        if key=='PatrolCarBadge':
            assert current.data.get_hash()==source.data.get_hash()
            assert np.max(abs(positions(current,root)-positions(source,old)))<.00002
        assert [p.get_hash() for p in source.properties]==[p.get_hash() for p in current.properties],key
    door=next(n for n in root.tree() if getattr(n,'name',b'')==b'DoorFL')
    body=next(n for n in root.tree() if getattr(n,'name',b'')==b'Body')
    assert door in body.children and door.rotation.is_identity() and door.scale==1 and not door.collision_object
    assert door.translation.as_tuple()==HINGE
    assert {name(s) for s in door.children}=={'PatrolDoorPanel','PatrolCarBadge'}
    assert not any(getattr(n,'name',b'')==b'DoorFR' for n in root.tree())
    panel=after['PatrolDoorPanel'];sill=after['PatrolDoorSill']
    assert sill in body.children and not sill.skin_instance and not panel.skin_instance
    moments=np.array(area_moments(after['PatrolCarBody'].data))+area_moments(panel.data)
    same_surface(area_moments(before['PatrolCarBody'].data),moments)
    points=positions(panel,root)
    assert points[:,1].min()>44.99 and points[:,2].min()>31.99
    assert points[:,2].max()>122 and points[:,0].min()<-28,'window frame omitted'
    assert not np.any((points[:,2]<39.99)&(points[:,1]<59.99)),'inner sill moves with door'
    triangles=np.array(list(panel.data.get_triangles()))
    tri=points[triangles];cross=np.cross(tri[:,1]-tri[:,0],tri[:,2]-tri[:,0])
    norms=np.linalg.norm(cross,axis=1);horizontal=abs(cross[:,2])>norms*.8
    assert not np.any(horizontal&(tri[:,:,2].max(axis=1)<40)&(tri[:,:,1].min(axis=1)<60)),'floor moves'
    fixed=positions(sill,root)
    assert fixed[:,0].min()<-29 and fixed[:,0].max()>54
    assert fixed[:,2].min()<32 and fixed[:,2].max()>40 and fixed[:,1].max()<67
    for degree in (25,65):
        angle=-math.radians(degree);rotation=np.array(((math.cos(angle),-math.sin(angle),0),(math.sin(angle),math.cos(angle),0),(0,0,1)))
        opened=(points-np.array(HINGE))@rotation.T+HINGE
        assert opened[points[:,0]<-25,1].min()>points[points[:,0]<-25,1].min()+25,'door opens inward'
    expected=baseline();author(expected);stream=io.BytesIO();expected.write(stream);stream.seek(0)
    replay=N.Data();replay.read(stream)
    for s in replay.roots[0].tree():
        if isinstance(s,N.NiTriShape):assert s.get_hash()==after[name(s)].get_hash(),('rebuild',name(s))
    author(car);stream=io.BytesIO();car.write(stream)
    assert stream.getvalue()==MODEL.read_bytes(),'door rebuild not deterministic'
    print('patrol door: original surfaces, badge, sill, outward hinge, cabin/glass/bonnet/tyres/chassis and deterministic rebuild PASS')


def validate():
    validate_assets();car=load(MODEL);root=car.roots[0]
    prop=load(MODEL.with_name('patrol_car_door_left.nif'));debris=prop.roots[0]
    hinge,pieces,points=door_parts(car,'DoorFL');points=np.array(points)
    low,high=points.min(axis=0),points.max(axis=0);center=(low+high)*.5
    assert len(debris.children)==len(pieces)==2
    for source,detached in zip(pieces,debris.children):
        assert detached.get_transform().is_identity() and not detached.skin_instance
        assert list(source.data.get_triangles())==list(detached.data.get_triangles())
        assert source.data.uv_sets.get_hash()==detached.data.uv_sets.get_hash()
        assert [p.get_hash() for p in source.properties]==[p.get_hash() for p in detached.properties]
        src=np.array([v.as_tuple() for v in source.data.vertices])-HINGE
        dst=np.array([v.as_tuple() for v in detached.data.vertices]);offset=center-HINGE
        for degree in (0,25,65):
            for yaw in (0,90,153):
                angle=math.radians(yaw-degree);r=np.array(((math.cos(angle),-math.sin(angle),0),(math.sin(angle),math.cos(angle),0),(0,0,1)))
                assert np.max(abs(src@r.T-(dst@r.T+r@offset)))<.00003,'prop launch pose moved'
    rb=debris.collision_object.body
    assert rb.mass==45 and rb.motion_system==4 and rb.quality_type==3
    assert rb.havok_col_filter.layer==rb.havok_col_filter_copy.layer==10
    assert type(rb) is N.bhkRigidBody and type(rb.shape) is N.bhkBoxShape
    assert abs(rb.restitution-.08)<1e-6
    spans=np.array([getattr(rb.shape.dimensions,a)*2 for a in 'xyz'])
    assert np.max(abs(spans*7-(high-low)))<.0001
    for a,value in enumerate((rb.inertia.m_11,rb.inertia.m_22,rb.inertia.m_33)):
        assert abs(value-45/12*sum(spans[i]**2 for i in range(3) if i!=a))<.0001
    maximum=high+6;maximum[1]=max(maximum[1],collision_lateral_bounds(car)[1]+2)
    metadata={'hit_minimum':low-6,'hit_maximum':maximum,'center_offset':center-HINGE}
    header=ROOT/'drivables/GeneratedDoorProfiles.h';line=profile_line('patrol_car',[metadata,None])
    assert line in header.read_text()
    import build_vehicle_door_props as builder
    saved=builder.OUTPUT_HEADER
    with tempfile.TemporaryDirectory(prefix='patrol-header-') as temp:
        try:
            builder.OUTPUT_HEADER=Path(temp)/'header.h';before=header.read_text()
            builder.OUTPUT_HEADER.write_text(before.replace(line+'\n',''))
            builder.write_header({'patrol_car':[metadata,None]})
            assert builder.OUTPUT_HEADER.read_text()==before
            builder.write_header({'patrol_car':[metadata,None]})
            assert builder.OUTPUT_HEADER.read_text()==before
        finally:builder.OUTPUT_HEADER=saved
    manifest=json.loads((ROOT/'tools/esp_manifest.json').read_text())
    record=next(r for r in manifest_records(manifest) if r.get('editor_id')=='DrvPatrolDoorLeft')
    assert record['form_id']=='01000B9B' and record['signature']=='MSTT'
    assert not any(r.get('editor_id')=='DrvPatrolDoorRight' for r in manifest_records(manifest))
    fields={s['type']:value_bytes(s) for s in record['subrecords']};bounds=struct.unpack('<6h',fields['OBND'])
    assert fields['MODL']==b'drivables\\patrol_car\\patrol_car_door_left.nif\0'
    assert all(bounds[a]<=getattr(v,axis)<=bounds[a+3]
        for s in debris.children for v in s.data.vertices for a,axis in enumerate('xyz'))
    assert (ROOT/'dist/New Vegas Drivables.esm').read_bytes()==build_esp(manifest)
    config=configparser.ConfigParser(strict=False,interpolation=None);config.read(ROOT/'config/NewVegasDrivables.ini')
    current=config['Vehicle14'];base=configparser.ConfigParser(strict=False,interpolation=None)
    base.read_string(subprocess.check_output(['git','show',f'{BASE}:config/NewVegasDrivables.ini'],cwd=ROOT,text=True))
    supply=('fFuelCap','fFuelBase','bFuel','bFuelCells','bReactorCoolant')
    assert all(current[k]==v for k,v in base['Vehicle14'].items() if k not in supply),'calibration changed'
    assert current['bAnimatedDoors']=='1' and current['sDoorLeftID']=='000B9B' and current['sDoorRightID']=='0'
    assert float(current['fDoorHealth'])==45
    print('patrol door: centered dynamic prop, rotated release, single-side hit metadata, scoped regeneration, ESP and config PASS')


if __name__=='__main__':validate()
