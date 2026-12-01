"""Build detached boot steel from the approved hinged lid, leaving the car untouched."""

import copy
import json
import math
import struct
from pathlib import Path

from build_vehicle_bumpers import save
from build_vehicle_door_props import door_parts, box_body
from build_vehicle_onebody import load, set_bound
from make_esp import DEFAULT_MANIFEST, manifest_records, update_metadata, write_atomic
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
PROP = 0x000BAF
MODEL = ROOT/'mod/meshes/drivables/highwayman/highwayman_onebody.nif'
OUTPUT = MODEL.with_name('highwayman_bootprop.nif')
MARKER = 'HighwaymanBootDebris'


def add_record(manifest, prop=PROP, output=OUTPUT, name='HighwaymanBoot'):
    records = list(manifest_records(manifest))
    record = copy.deepcopy(next(r for r in records if r.get('editor_id') == 'DrvHighwaymanBonnet'))
    model = load(output)
    points = [v for shape in model.roots[0].children for v in shape.data.vertices]
    bounds = [math.floor(min(getattr(v,a) for v in points)) for a in 'xyz']
    bounds += [math.ceil(max(getattr(v,a) for v in points)) for a in 'xyz']
    record.update(form_id=f'{0x01000000|prop:08X}', editor_id='Drv'+name)
    record['subrecords'] = [{'type':'EDID','text':'Drv'+name+'\0'},
        {'type':'OBND','hex':struct.pack('<6h',*bounds).hex()},
        {'type':'MODL','text':str(output.relative_to(ROOT/'mod/meshes')).replace('/','\\')+'\0'},
        {'type':'DATA','text':'\0'}]
    existing = next((r for r in records if r['form_id'] == record['form_id']),None)
    if existing:
        assert existing.get('editor_id') == record['editor_id'], 'boot prop FormID already owned'
        existing.update(record)
    else:
        group = next(g for g in manifest['groups'] if g['signature'] == 'MSTT')
        group['records'].append(record)
        group['records'].sort(key=lambda r:int(r['form_id'],16))
    update_metadata(manifest)


def build(model_path=MODEL, output=OUTPUT, prop=PROP, name='HighwaymanBoot'):
    original = model_path.read_bytes()
    model = load(model_path)
    hinge,parts,_ = door_parts(model,name)
    parts = [p for p in parts if not p.name.startswith(b'DrvDirt')]
    points = [v for p in parts for v in p.data.vertices]
    low = [min(getattr(v,a) for v in points) for a in 'xyz']
    high = [max(getattr(v,a) for v in points) for a in 'xyz']
    center = [(a+b)*.5 for a,b in zip(low,high)]
    marker=name+'Debris'
    root = N.BSFadeNode();root.name=marker.encode();root.flags=14;root.scale=1;root.rotation.set_identity()
    flags = N.BSXFlags();flags.name=b'BSX';flags.integer_data=2|64|256;root.add_extra_data(flags)
    for part in parts:
        for v in part.data.vertices:
            v.x-=center[0];v.y-=center[1];v.z-=center[2]
        set_bound(part.data);part.update_tangent_space();root.add_child(part)
    donor = load(ROOT/'mod/meshes/drivables/clutter/jerry_can.nif')
    collision = N.bhkCollisionObject();collision.target=root;collision.flags=13
    collision.body = box_body(donor.roots[0].collision_object.body,20,[b-a for a,b in zip(low,high)])
    collision.body.restitution=.04;collision.body.angular_damping=.25
    collision.body.havok_col_filter.flags_and_part_number=0x40
    collision.body.havok_col_filter_copy.flags_and_part_number=0x40
    root.collision_object=collision;model.roots=[root];save(model,output)
    offset = ', '.join(f'{center[i]-hinge[i]:.6f}f' for i in range(3))
    header = (f'#pragma once\n\nnamespace Drivables::{name}\n{{\n'
        f'\tconstexpr unsigned kProp = 0x{prop:06X};\n'
        f'\tconstexpr char kMarker[] = "{marker}";\n'
        f'\tconstexpr float kCenterOffset[] = {{{offset}}};\n}}\n')
    write_atomic(ROOT/f'drivables/{name}Profile.h',header.encode())
    before = DEFAULT_MANIFEST.read_bytes();manifest=json.loads(before);add_record(manifest,prop,output,name)
    assert DEFAULT_MANIFEST.read_bytes() == before, 'manifest changed; retry'
    write_atomic(DEFAULT_MANIFEST,(json.dumps(manifest,indent='\t')+'\n').encode())
    assert model_path.read_bytes() == original, 'intact car changed'
    print(f'boot debris: {len(parts)} shapes, 20 kg, centre {center}, hinge {hinge}, form {prop:06X}')


if __name__ == '__main__':
    build()
