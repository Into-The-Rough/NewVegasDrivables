"""Validate actual detached steel, hinge-to-centre alignment, collision and ESP record."""

import json
import math
import re
import struct
import sys
from pathlib import Path
import numpy as np

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from build_highwayman_boot_prop import MODEL, OUTPUT, PROP, MARKER
from build_vehicle_door_props import door_parts
from build_vehicle_onebody import load
from make_esp import manifest_records, build_esp, value_bytes
from pyffi.formats.nif import NifFormat as N

car,prop=load(MODEL),load(OUTPUT)
hinge,parts,_=door_parts(car,'HighwaymanBoot')
parts=[p for p in parts if not p.name.startswith(b'DrvDirt')]
offset=np.array([float(v) for v in re.search(r'kCenterOffset\[\] = \{([^}]+)',
    (ROOT/'drivables/HighwaymanBootProfile.h').read_text())[1].replace('f','').split(',')])
center=np.array(hinge)+offset
assert prop.roots[0].name==MARKER.encode()
steel=[c for c in prop.roots[0].children if not c.name.startswith(b'DrvDirt')]
assert [c.name for c in prop.roots[0].children if c.name.startswith(b'DrvDirt')]==[b'DrvDirtBoot']
assert len(parts)==len(steel)==4
for source,actual in zip(parts,steel):
    assert source.name==actual.name and not actual.skin_instance
    assert actual.rotation.is_identity() and actual.scale==1 and actual.translation.as_tuple()==(0,0,0)
    src=np.array([v.as_tuple() for v in source.data.vertices])
    dst=np.array([v.as_tuple() for v in actual.data.vertices])
    assert np.max(abs(src-dst-center))<.00003
    assert list(source.data.get_triangles())==list(actual.data.get_triangles())
    assert source.data.uv_sets.get_hash()==actual.data.uv_sets.get_hash()
    assert [p.get_hash() for p in source.properties]==[p.get_hash() for p in actual.properties]
    for angle in np.linspace(0,np.pi/3,61):
        c,s=np.cos(angle),np.sin(angle);rotation=np.array(((c,0,s),(0,1,0),(-s,0,c)))
        for yaw in (0,.7,1.57,3.14):
            c,s=np.cos(yaw),np.sin(yaw);axes=np.array(((c,-s,0),(s,c,0),(0,0,1)))
            attached=(src-hinge)@(axes@rotation).T+np.array(hinge)@axes.T
            detached=dst@(axes@rotation).T+offset@(axes@rotation).T+np.array(hinge)@axes.T
            assert np.max(abs(attached-detached))<.00003
body=prop.roots[0].collision_object.body
assert body.mass==20 and body.motion_system==4 and body.quality_type==3
assert body.havok_col_filter.layer==body.havok_col_filter_copy.layer==10
assert body.havok_col_filter.flags_and_part_number==body.havok_col_filter_copy.flags_and_part_number==0x40
assert prop.roots[0].collision_object.flags==13
assert abs(body.restitution-.04)<.000001 and abs(body.angular_damping-.25)<.000001
x,y,z=[getattr(body.shape.dimensions,a)*2 for a in 'xyz']
assert np.allclose([body.inertia.m_11,body.inertia.m_22,body.inertia.m_33],
    [20/12*(y*y+z*z),20/12*(x*x+z*z),20/12*(x*x+y*y)],atol=.0002)
assert next(e for e in prop.roots[0].extra_data_list if isinstance(e,N.BSXFlags)).integer_data==2|64|256
manifest=json.loads((ROOT/'tools/esp_manifest.json').read_text())
record=next(r for r in manifest_records(manifest) if int(r['form_id'],16)&0xffffff==PROP)
assert record['signature']=='MSTT' and record['editor_id']=='DrvHighwaymanBoot'
values={s['type']:value_bytes(s) for s in record['subrecords']}
assert values['MODL']==b'drivables\\highwayman\\highwayman_bootprop.nif\0'
bounds=struct.unpack('<6h',values['OBND'])
for shape in prop.roots[0].children:
    for vertex in shape.data.vertices:
        assert all(bounds[i]<=getattr(vertex,a)<=bounds[i+3] for i,a in enumerate('xyz'))
assert (ROOT/'dist/New Vegas Drivables.esm').read_bytes()==build_esp(manifest)
print('boot prop PASS: conserved steel/materials, all-angle pose correspondence, 20 kg dynamic collision/inertia, temporary no-collision flag, unique MSTT and model bounds')
