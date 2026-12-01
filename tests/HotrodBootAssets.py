"""Check the lined boot, its hinged lid and the debris prop."""

import json
import re
import struct
import sys
from collections import Counter
from pathlib import Path
import numpy as np

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from build_hotrod_boot import MODEL,NODE,HINGE
from build_hotrod_boot_prop import OUTPUT,PROP,MARKER
from build_vehicle_onebody import load
from build_vehicle_door_props import door_parts
from make_esp import manifest_records,build_esp,value_bytes
from pyffi.formats.nif import NifFormat as N

car,prop=load(MODEL),load(OUTPUT)
def shapes(model):return {n.name:n for n in model.roots[0].tree() if isinstance(n,N.NiTriShape)}
def vertices(shape):return np.array([v.as_tuple() for v in shape.data.vertices])
new=shapes(car)
nodes={n.name:n for n in car.roots[0].tree() if isinstance(n,N.NiNode)}
assert nodes[NODE] in list(nodes[b'Body'].children) and nodes[NODE].rotation.is_identity()
assert np.allclose(nodes[NODE].translation.as_list(),HINGE,atol=.00001)
for name,shape in new.items():
    if not name.startswith(b'HotrodBoot'):continue
    assert not shape.skin_instance and shape.data.num_triangles
    assert np.isfinite(vertices(shape)).all()
    assert all(abs(np.linalg.norm(n.as_list())-1)<.02 for n in shape.data.normals)
    assert all(max(t)<shape.data.num_vertices for t in shape.data.get_triangles())
    assert all(not p.shader_flags.sf_skinned for p in shape.properties if isinstance(p,N.BSShaderPPLightingProperty))
panel=np.concatenate([vertices(p) for p in nodes[NODE].children if not p.name.startswith(b'DrvDirt')]);closed=panel+HINGE
for angle in np.linspace(0,np.pi/3,61):
    c,s=np.cos(angle),np.sin(angle);rotation=np.array(((c,0,s),(0,1,0),(-s,0,c)))
    opened=panel@rotation.T+HINGE
    assert opened[:,0].max()<=-63+.00001,'bench clearance'
    assert opened[:,2].min()>=closed[:,2].min()-.00001,'lid lowered into tub'

def edges(parts):
    result=Counter()
    for shape in parts:
        for t in shape.data.get_triangles():
            points=[tuple(np.round(shape.data.vertices[i].as_list(),3)) for i in t]
            for a,b in zip(points,points[1:]+points[:1]):
                if a!=b:result[tuple(sorted((a,b)))]+=1
    return result
assert set(edges([new[b'HotrodBootOuter'],new[b'HotrodBootInner']]).values())=={2},'unclosed lid underside'
tub=new[b'HotrodBootTubInner'];joins=edges([tub])
assert max(joins.values())==2
assert all(min(a[2],b[2])>63 for (a,b),count in joins.items() if count==1),'tub gap below rim'
assert vertices(tub)[:,2].min()==47.5,'floor must cover the existing z=46 cabin pan'

hinge,parts,_=door_parts(car,'HotrodBoot')
offset=np.array([float(v) for v in re.search(r'kCenterOffset\[\] = \{([^}]+)',
    (ROOT/'drivables/HotrodBootProfile.h').read_text())[1].replace('f','').split(',')])
steel=[c for c in prop.roots[0].children if not c.name.startswith(b'DrvDirt')]
assert [c.name for c in prop.roots[0].children if c.name.startswith(b'DrvDirt')]==[b'DrvDirtHotrodBootOuter']
assert prop.roots[0].name==MARKER.encode() and len(parts)==len(steel)==3
for source,actual in zip(parts,steel):
    assert source.name==actual.name and not actual.skin_instance
    src,dst=vertices(source),vertices(actual)
    assert np.max(abs(src-dst-np.array(hinge)-offset))<.00003
    assert list(source.data.get_triangles())==list(actual.data.get_triangles())
    assert source.data.uv_sets.get_hash()==actual.data.uv_sets.get_hash()
    assert [p.get_hash() for p in source.properties]==[p.get_hash() for p in actual.properties]
    for angle in np.linspace(0,np.pi/3,61):
        c,s=np.cos(angle),np.sin(angle);rotation=np.array(((c,0,s),(0,1,0),(-s,0,c)))
        for yaw in (0,.7,1.57,3.14):
            c,s=np.cos(yaw),np.sin(yaw);axes=np.array(((c,-s,0),(s,c,0),(0,0,1)))
            for scale in (.7,1,1.3):
                attached=(src-hinge)@(axes@rotation).T*scale+np.array(hinge)@axes.T*scale
                detached=(dst+offset)@(axes@rotation).T*scale+np.array(hinge)@axes.T*scale
                assert np.max(abs(attached-detached))<.00004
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
records=[r for r in manifest_records(manifest) if int(r['form_id'],16)&0xffffff==PROP]
assert len(records)==1 and records[0]['signature']=='MSTT' and records[0]['editor_id']=='DrvHotrodBoot'
values={s['type']:value_bytes(s) for s in records[0]['subrecords']}
assert values['MODL']==b'drivables\\hotrod\\hotrod_bootprop.nif\0'
bounds=struct.unpack('<6h',values['OBND'])
for shape in prop.roots[0].children:
    for vertex in shape.data.vertices:
        assert all(bounds[i]<=getattr(vertex,a)<=bounds[i+3] for i,a in enumerate('xyz'))
assert (ROOT/'dist/New Vegas Drivables.esm').read_bytes()==build_esp(manifest)
print('hotrod boot assets PASS: closed lid and tub, 61-angle clearance, debris matches angles/headings/scales, 20 kg physics and unique MSTT')
