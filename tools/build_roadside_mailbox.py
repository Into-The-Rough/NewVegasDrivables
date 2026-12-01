"""Build a collapsed mailbox and a private native destruction-data template."""
import argparse
import io
import json
import math
import os
import struct
import sys
from pathlib import Path

if os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable, [sys.executable]+sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

from build_roadside_burst import BSA, BSAReader, N, read
from build_vehicle_onebody import load
from build_vehicle_door_props import box_body
from build_dynamic_wrecks import shape_for
from make_esp import DEFAULT_MANIFEST, manifest_records, update_metadata, write_atomic
import numpy as np
from scipy.spatial import ConvexHull

ROOT = Path(__file__).resolve().parents[1]
MODEL = 'drivables\\roadside\\MailboxCollapsed.nif'
OUTPUT = ROOT/'mod/meshes/drivables/roadside/MailboxCollapsed.nif'


def build():
    data = read(BSAReader(str(BSA)).extract('meshes/clutter/mailbox/mailboxdestroyed01.nif'))
    root = data.roots[0]
    visual = {obj.name: obj.data.get_hash() for obj in data.get_global_iterator() if isinstance(obj, N.NiGeometry)}
    for obj in data.get_global_iterator():
        if isinstance(obj, N.NiAVObject):
            obj.collision_object = None
    pose = N.NiNode()
    pose.name = b'MailboxCollapsedPose'
    pose.flags = 14
    angle = math.radians(88)
    pose.rotation.m_11 = pose.rotation.m_33 = math.cos(angle)
    pose.rotation.m_13 = -math.sin(angle)
    pose.rotation.m_31 = math.sin(angle)
    pose.rotation.m_22 = 1
    children = list(root.children)
    pose.num_children = len(children)
    pose.children.update_size()
    for i, child in enumerate(children):
        pose.children[i] = child
    root.num_children = 1
    root.children.update_size()
    root.children[0] = pose
    root.name = b'DrvRoadsideMailboxCollapsed'
    def points():
        return np.array([(v*obj.get_transform(root)).as_tuple()
            for obj in data.get_global_iterator() if isinstance(obj, N.NiGeometry) for v in obj.data.vertices])
    ps = points()
    pose.translation.z = 1.0 - ps[:, 2].min()
    ps = points()
    shape = N.bhkListShape()
    shape.material.material = N.Fallout3HavokMaterial.MATSHEETMETAL
    shape.num_sub_shapes = shape.num_unknown_ints = 1
    shape.sub_shapes.update_size()
    shape.unknown_ints.update_size()
    part = ps/7
    vertices = part[ConvexHull(part).vertices]
    shape.sub_shapes[0] = shape_for(vertices, ConvexHull(vertices), N.Fallout3HavokMaterial.MATSHEETMETAL)
    donor = load(ROOT/'mod/meshes/drivables/clutter/jerry_can.nif')
    body = box_body(donor.roots[0].collision_object.body, 0, (1,1,1))
    body.motion_system = 7
    body.quality_type = 1
    body.havok_col_filter.layer = body.havok_col_filter_copy.layer = 1
    body.shape = shape
    collision = N.bhkCollisionObject()
    collision.target = root
    collision.flags = 1
    collision.body = body
    root.collision_object = collision
    stream = io.BytesIO()
    data.write(stream)
    blob = stream.getvalue()
    check = read(blob)
    assert {obj.name: obj.data.get_hash() for obj in check.get_global_iterator() if isinstance(obj,N.NiGeometry)} == visual
    assert ps[:, 2].min() >= .99 and ps[:, 2].max() < 60
    assert check.roots[0].collision_object.body.motion_system == 7
    bounds = [math.floor(ps[:, i].min()) for i in range(3)]+[math.ceil(ps[:, i].max()) for i in range(3)]
    return blob, bounds


def add_record(manifest, bounds):
    #the native component is copied at runtime; never override a winning CONT record's inventory.
    record = dict(signature='MSTT', form_id='01000C06', flags='01000000', revision='00000000',
        version=15, unknown=0, editor_id='DrvRoadsideMailboxDamage', subrecords=[
            dict(type='EDID', text='DrvRoadsideMailboxDamage\0'),
            dict(type='OBND', hex=struct.pack('<6h', *bounds).hex()),
            dict(type='MODL', text=MODEL+'\0'),
            dict(type='DEST', hex=struct.pack('<IBBH',100,1,0,0).hex()),
            dict(type='DSTD', hex=struct.pack('<4B4I',50,0,0,1,0,0,0,0).hex()),
            dict(type='DMDL', text=MODEL+'\0'),
            dict(type='DSTF', hex=''),
            dict(type='DATA', text='\0')])
    existing = next((r for r in manifest_records(manifest) if r['form_id'] == record['form_id']), None)
    if existing:
        assert existing['editor_id'] == record['editor_id'], 'FormID already owned'
        existing.update(record)
    else:
        group = next(g for g in manifest['groups'] if g['signature'] == 'MSTT')
        group['records'].append(record)
        group['records'].sort(key=lambda r:int(r['form_id'],16))
    update_metadata(manifest)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    parser.add_argument('--records', action='store_true')
    args = parser.parse_args()
    blob, bounds = build()
    if args.check:
        assert OUTPUT.read_bytes() == blob, 'mailbox model is stale'
    else:
        write_atomic(OUTPUT, blob)
    if args.records:
        before = DEFAULT_MANIFEST.read_bytes()
        manifest = json.loads(before)
        add_record(manifest, bounds)
        if args.check:
            assert manifest == json.loads(before), 'mailbox template is stale'
        else:
            assert DEFAULT_MANIFEST.read_bytes() == before, 'manifest changed; retry'
            write_atomic(DEFAULT_MANIFEST, (json.dumps(manifest,indent='\t')+'\n').encode())
    print('mailbox: collapsed original visuals and native capped stage; no CONT, loot, disable or delete overrides', bounds)
