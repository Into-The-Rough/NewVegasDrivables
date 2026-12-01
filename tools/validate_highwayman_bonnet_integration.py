#!/usr/bin/env python3
"""Validate detached geometry, physics, manifest and pilot scope without launching FNV."""

import configparser
import json
import math
import struct
import subprocess
import sys

import numpy as np
from pyffi.formats.nif import NifFormat
from build_highwayman_bonnet import ROOT, WORK, HINGE, NODE
from build_highwayman_bonnet_prop import MODEL, OUTPUT, HEADER, PROP_LOW
from build_vehicle_onebody import load
from build_vehicle_door_props import door_parts
from make_esp import manifest_records, build_esp, value_bytes
from validate_car_door_repairs import validate as validate_doors


def main():
    car, prop = load(MODEL), load(OUTPUT)
    _, parts, points = door_parts(car, NODE.decode())
    center = np.array([(min(p[a] for p in points)+max(p[a] for p in points))*.5 for a in range(3)])
    detached = list(prop.roots[0].children)
    assert len(parts) == len(detached) == 3
    assert prop.roots[0].name == b'HighwaymanBonnetDebris'
    for source, actual in zip(parts,detached):
        assert source.name == actual.name
        assert actual.rotation.is_identity() and actual.scale == 1
        assert actual.translation.as_tuple() == (0,0,0)
        assert not actual.skin_instance
        src = np.array([v.as_tuple() for v in source.data.vertices])
        dst = np.array([v.as_tuple() for v in actual.data.vertices])
        assert np.max(abs(src-dst-center)) < .00002
        assert list(source.data.get_triangles()) == list(actual.data.get_triangles())
        assert source.data.uv_sets.get_hash() == actual.data.uv_sets.get_hash()
        assert source.data.has_vertex_colors == actual.data.has_vertex_colors
        if source.data.has_vertex_colors:
            assert source.data.vertex_colors.get_hash() == actual.data.vertex_colors.get_hash()
        assert [p.get_hash() for p in source.properties] == [p.get_hash() for p in actual.properties]
        assert actual.data.num_vertices < 65536
        #the same center offset must reproduce every vertex across opening and car yaw
        for opening in (0,15,30,75):
            a=-math.radians(opening)
            hinge_rotation=np.array(((math.cos(a),0,math.sin(a)),(0,1,0),(-math.sin(a),0,math.cos(a))))
            for yaw in (0,90,153):
                y=math.radians(yaw)
                car_rotation=np.array(((math.cos(y),-math.sin(y),0),(math.sin(y),math.cos(y),0),(0,0,1)))
                rotation=car_rotation@hinge_rotation
                origin=car_rotation@np.array(HINGE)+np.array((100,-230,470))
                attached=(src-np.array(HINGE))@rotation.T+origin
                debris=dst@rotation.T+rotation@(center-np.array(HINGE))+origin
                assert np.max(abs(attached-debris)) < .00003
    collision=prop.roots[0].collision_object
    body=collision.body
    assert collision.flags==13 and collision.target is prop.roots[0]
    assert type(body) is NifFormat.bhkRigidBody
    assert body.mass==35 and body.motion_system==4 and body.quality_type==3
    assert abs(body.restitution-.04)<.000001 and abs(body.angular_damping-.2)<.000001
    x,y,z=(getattr(body.shape.dimensions,a)*2 for a in 'xyz')
    for actual,expected in ((body.inertia.m_11,35/12*(y*y+z*z)),
                            (body.inertia.m_22,35/12*(x*x+z*z)),
                            (body.inertia.m_33,35/12*(x*x+y*y))):
        assert abs(actual-expected)<.0002
    assert body.havok_col_filter.layer==body.havok_col_filter_copy.layer==10
    assert body.havok_col_filter.flags_and_part_number==body.havok_col_filter_copy.flags_and_part_number==0x40
    assert body.center.x==body.center.y==body.center.z==0
    assert body.inertia.m_11>0 and body.inertia.m_22>0 and body.inertia.m_33>0
    flags=next(e for e in prop.roots[0].extra_data_list if isinstance(e,NifFormat.BSXFlags))
    assert flags.integer_data & (2|64|256)==(2|64|256)
    manifest=json.loads((ROOT/'tools/esp_manifest.json').read_text())
    bonnet=next(r for r in manifest_records(manifest) if int(r['form_id'],16)&0xffffff==PROP_LOW)
    assert bonnet['signature']=='MSTT' and bonnet['editor_id']=='DrvHighwaymanBonnet'
    values={s['type']:value_bytes(s) for s in bonnet['subrecords']}
    assert values['MODL']==b'drivables\\highwayman\\highwayman_bonnetprop.nif\0'
    bounds=struct.unpack('<6h',values['OBND'])
    half_spans=np.array([(max(p[a] for p in points)-min(p[a] for p in points))*.5 for a in range(3)])
    assert np.linalg.norm(half_spans)<67  #flight test's enclosing radius
    for part in detached:
        for v in part.data.vertices:
            for a,f in enumerate('xyz'): assert bounds[a]<=getattr(v,f)<=bounds[a+3]
    assert (ROOT/'dist/New Vegas Drivables.esm').read_bytes()==build_esp(manifest)
    config=configparser.ConfigParser(strict=False,interpolation=None)
    config.read(ROOT/'config/NewVegasDrivables.ini')
    assert config['Damage']['bHoodDamage']=='0'
    assert config['Vehicle13']['sForm']=='New Vegas Drivables.esm|000B03'
    assert config['Vehicle13']['bHoodDamage']=='1'
    assert config['Vehicle10']['sForm']=='New Vegas Drivables.esm|000AFB'
    assert config['Vehicle10']['bHoodDamage']=='1'
    assert config['Vehicle7']['sForm']=='New Vegas Drivables.esm|000AF3'
    assert config['Vehicle7']['bHoodDamage']=='1'
    for section in config.sections():
        if section.startswith('Vehicle') and section not in ('Vehicle7','Vehicle10','Vehicle13'):
            assert config[section].get('bHoodDamage','0')=='0'
    from validate_corvega_bonnet import validate as validate_corvega
    validate_corvega()
    from validate_old_rusty_damage import validate as validate_rusty
    validate_rusty()
    code=(ROOT/'Drivables.cpp').read_text()
    subprocess.run([sys.executable, str(ROOT/'tests/test_bonnet_shots.py')], check=True)
    subprocess.run([sys.executable, str(ROOT/'tests/test_bonnet_shots.py'), '--vehicle', 'corvega'], check=True)
    subprocess.run([sys.executable, str(ROOT/'tests/test_bonnet_shots.py'), '--vehicle', 'old_rusty_car'], check=True)
    assert 'BonnetDebris::Reset();' in code[code.index('void OnSaveGame()'):]
    validate_doors('highwayman')
    print('bonnet geometry/pose continuity, dynamic debris, ESP and three-car scope PASS')


if __name__=='__main__':
    main()
