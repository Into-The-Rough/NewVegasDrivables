#!/usr/bin/env python3
"""Check the promoted panel against the approved car and its actual detached prop."""

import io
import json
import math
import struct
import subprocess

import numpy as np
from pyffi.formats.nif import NifFormat as N
from build_corvega_bonnet import MODEL, PROP, ROOT, PANEL, BAY, panel_surface, ceiling
from build_vehicle_onebody import load
from build_vehicle_door_props import rigid_owner
from repair_car_doors import name
from validate_car_door_repairs import validate as validate_doors
from make_esp import build_esp, manifest_records, value_bytes
from update_corvega_bonnet_bounds import patch_esp, bounds


def visible_triangles(shape, exclude_hood=False):
    owners = rigid_owner(shape)
    return [(name(shape.skin_instance.bones[owners[t[0]]]),
             tuple(tuple(getattr(shape.data.vertices[v],a) for a in 'xyz') for v in t))
            for t in shape.data.get_triangles()
            if not exclude_hood or name(shape.skin_instance.bones[owners[t[0]]]) != 'Hood']


def front_protrusions(original, current):
    def projected(root, added):
        meshes=[]
        for s in root.tree():
            if not isinstance(s,N.NiTriShape) or s.flags&1: continue
            inner=s.name.startswith(b'CorvegaBay') or s.name==b'CorvegaInnerFrontShell'
            if inner!=added: continue
            matrix=s.get_transform(root)
            vertices=np.array([(v*matrix).as_tuple() for v in s.data.vertices])
            triangles=vertices[np.array(list(s.data.get_triangles()))]
            meshes.append(triangles[triangles[:,:,0].max(axis=1)>110])
        triangles=np.concatenate(meshes)
        a,b,c=(triangles[:,i] for i in range(3))
        det=(b[:,1]-c[:,1])*(a[:,2]-c[:,2])+(c[:,2]-b[:,2])*(a[:,1]-c[:,1])
        good=abs(det)>1e-8
        a,b,c,det=(v[good] for v in (a,b,c,det))
        def depth(y,z):
            u=((b[:,1]-c[:,1])*(z-c[:,2])+(c[:,2]-b[:,2])*(y-c[:,1]))/det
            v=((c[:,1]-a[:,1])*(z-c[:,2])+(a[:,2]-c[:,2])*(y-c[:,1]))/det
            valid=(u>=-1e-6)&(v>=-1e-6)&(u+v<=1.000001)
            x=u*a[:,0]+v*b[:,0]+(1-u-v)*c[:,0]
            return x[valid].max(initial=-math.inf)
        return depth
    exterior,interior=projected(original,False),projected(current,True)
    #closed-car front rays must see the original shell before any added bay surface
    failures=[]
    for y in range(-80,81,2):
        for z in range(18,89):
            before,after=exterior(y,z),interior(y,z)
            if after>before+.1: failures.append((y,z,float(after),float(before)))
    return failures


def validate():
    original = N.Data()
    original.read(io.BytesIO(subprocess.check_output(['git','show',
        'c839ca9:mod/meshes/drivables/corvega/corvega_onebody.nif'],cwd=ROOT)))
    car, prop = load(MODEL), load(PROP)
    old, root, debris = original.roots[0], car.roots[0], prop.roots[0]
    before = {name(n):n for n in old.tree() if isinstance(n,N.NiAVObject)}
    after = {name(n):n for n in root.tree() if isinstance(n,N.NiAVObject)}
    assert before.keys() <= after.keys()
    assert root.collision_object.get_hash() == old.collision_object.get_hash()
    for key,a in before.items():
        b = after[key]
        assert a.translation.get_hash() == b.translation.get_hash(), key
        assert a.rotation.get_hash() == b.rotation.get_hash() and a.scale == b.scale and a.flags == b.flags, key
        if isinstance(a,N.NiTriShape):
            assert [p.get_hash() for p in a.properties] == [p.get_hash() for p in b.properties], key
            if key != 'CorvegaBodyBody':
                assert a.get_hash() == b.get_hash(), key
            else:
                assert visible_triangles(a,True) == visible_triangles(b), key
    hood, panel, bay = after['Hood'], after[PANEL.decode()], after[BAY.decode()]
    assert list(hood.children) == [panel] and not panel.skin_instance
    assert not next(p for p in panel.properties if isinstance(p,N.BSShaderPPLightingProperty)).shader_flags.sf_skinned
    assert panel.data.num_triangles == 656 and len(bay.children) == 8
    assert debris.name == b'CorvegaHoodProp' and len(debris.children) == 1
    detached = debris.children[0]
    assert not detached.skin_instance and detached.rotation.is_identity() and detached.scale == 1
    assert detached.translation.as_tuple() == (0,0,0)
    assert list(panel.data.get_triangles()) == list(detached.data.get_triangles())
    assert panel.data.uv_sets.get_hash() == detached.data.uv_sets.get_hash()
    assert [p.get_hash() for p in panel.properties] == [p.get_hash() for p in detached.properties]
    src = np.array([v.as_tuple() for v in panel.data.vertices])
    dst = np.array([v.as_tuple() for v in detached.data.vertices])
    offset = (src.min(axis=0)+src.max(axis=0))*.5
    assert np.max(abs(src-dst-offset)) < .00002
    assert np.linalg.norm((dst.max(axis=0)-dst.min(axis=0))*.5) < 88
    for opening in (0,15,30,75):
        a=-math.radians(opening)
        rot=np.array(((math.cos(a),0,math.sin(a)),(0,1,0),(-math.sin(a),0,math.cos(a))))
        for yaw in (0,90,153):
            y=math.radians(yaw)
            world=np.array(((math.cos(y),-math.sin(y),0),(math.sin(y),math.cos(y),0),(0,0,1)))@rot
            assert np.max(abs(src@world.T-(dst@world.T+world@offset))) < .00003
    low_hood = min(v.z+hood.translation.z for v in panel.data.vertices)
    surface, triangles = panel_surface(panel,hood.translation.as_tuple())
    machinery = [s for s in bay.children if s.name.startswith(b'CorvegaBay_')]
    assert len(machinery)==6
    assert max(v.z for s in machinery for v in s.data.vertices)>75
    for s in machinery:
        for v in s.data.vertices:
            cap = ceiling(surface,triangles,v.x,v.y)
            assert v.z <= (cap if cap is not None else low_hood)-2.99, (s.name,v.as_tuple(),cap)
        for t in s.data.get_triangles():
            point = [sum(getattr(s.data.vertices[i],a) for i in t)/3 for a in 'xyz']
            cap = ceiling(surface,triangles,*point[:2])
            if cap is not None: assert point[2]<cap-.5, (s.name,point,cap)
    enclosure = after['CorvegaBayEnclosure']
    liner = after['CorvegaInnerFrontShell']
    assert not enclosure.skin_instance and not liner.skin_instance
    assert enclosure in bay.children and liner in bay.children
    protrusions=front_protrusions(old,root)
    assert not protrusions, ('engine bay protrudes through original front',protrusions[:10])
    #rays from the bay centre must meet real enclosure faces before the cabin/ground
    vertices=np.array([v.as_tuple() for v in enclosure.data.vertices])
    faces=np.array(list(enclosure.data.get_triangles()))
    def hit(origin,direction,triangles=vertices[faces]):
        a,b,c=(triangles[:,i] for i in range(3))
        u,v=b-a,c-a
        p=np.cross(direction,v);det=np.sum(u*p,axis=1)
        good=abs(det)>1e-8
        inv=np.zeros(len(det));inv[good]=1/det[good]
        s=np.array(origin)-a
        x=np.sum(s*p,axis=1)*inv
        q=np.cross(s,u);y=np.sum(direction*q,axis=1)*inv
        d=np.sum(v*q,axis=1)*inv
        valid=good&(x>=-1e-5)&(y>=-1e-5)&(x+y<=1.00001)&(d>0)
        return d[valid].min() if any(valid) else math.inf
    for z in (35,50,65):
        for direction in ((-1,0,0),(0,-1,0),(0,1,0),(0,0,-1)):
            assert hit((165,0,z),direction)<90, (z,direction,'open bay')
    front=np.concatenate([np.array([v.as_tuple() for v in s.data.vertices])[
        np.array(list(s.data.get_triangles()))] for s in (liner,after['CorvegaBay_bay'])])
    #above the low front lip the open bonnet bay intentionally has no wall
    for z in (35,50):
        assert hit((165,0,z),(1,0,0),front)<50, (z,'open front below grille')
    for s in bay.children:
        assert not s.skin_instance
        for p in s.properties:
            if isinstance(p,N.BSShaderPPLightingProperty):
                for texture in p.texture_set.textures:
                    if texture: assert (ROOT/'mod'/texture.decode().replace('\\','/')).is_file()
    co = debris.collision_object
    body = co.body
    assert co.target is debris and co.flags == 13 and type(body) is N.bhkRigidBody
    assert body.mass == 45 and body.motion_system == 4 and body.quality_type == 3
    assert abs(body.restitution-.04)<1e-6 and abs(body.angular_damping-.2)<1e-6
    assert body.center.x == body.center.y == body.center.z == 0
    assert body.havok_col_filter.flags_and_part_number == body.havok_col_filter_copy.flags_and_part_number == 0x40
    assert body.havok_col_filter.layer == body.havok_col_filter_copy.layer == 10
    spans = np.array([getattr(body.shape.dimensions,a)*2 for a in 'xyz'])
    assert max(abs(spans*7-(dst.max(axis=0)-dst.min(axis=0)))) < .001
    for axis,inertia in enumerate((body.inertia.m_11,body.inertia.m_22,body.inertia.m_33)):
        assert abs(inertia-45/12*sum(spans[i]**2 for i in range(3) if i!=axis)) < .0003
    manifest = json.loads((ROOT/'tools/esp_manifest.json').read_text())
    record = next(r for r in manifest_records(manifest) if r.get('editor_id') == 'DrvCorvegaHood')
    assert record['signature'] == 'CONT' and record['form_id'] == '01000B24'
    fields = {s['type']:value_bytes(s) for s in record['subrecords']}
    assert fields['MODL'] == b'drivables\\corvega\\corvega_hoodprop.nif\0'
    assert fields['OBND'] == bounds()
    esp = (ROOT/'dist/New Vegas Drivables.esm').read_bytes()
    assert esp == build_esp(manifest) and patch_esp(esp,bounds()) == esp
    validate_doors('corvega')
    print('Corvega panel/prop continuity, 45kg inertia, bay clearance, ESP, doors, glass, tyres and chassis PASS')
    for block in car.get_global_iterator():
        if isinstance(block,N.bhkConvexVerticesShape):
            print('Corvega collision GU bounds:',[(min(getattr(v,a)*7 for v in block.vertices),
                  max(getattr(v,a)*7 for v in block.vertices)) for a in 'xyz'])


if __name__ == '__main__': validate()
