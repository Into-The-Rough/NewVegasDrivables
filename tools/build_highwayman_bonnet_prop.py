#!/usr/bin/env python3
"""Build the Highwayman's matching rigid bonnet debris and hit metadata."""

import argparse
import io
import json
from pathlib import Path

from pyffi.formats.nif import NifFormat
from build_highwayman_bonnet import ROOT, NODE, HINGE
from build_vehicle_onebody import load, set_bound
from build_vehicle_door_props import door_parts, box_body
from make_esp import write_atomic

PROP_LOW = 0x000B98
MASS = 35
MODEL = ROOT / 'mod/meshes/drivables/highwayman/highwayman_onebody.nif'
OUTPUT = MODEL.with_name('highwayman_bonnetprop.nif')
HEADER = ROOT / 'drivables/HighwaymanBonnetProfile.h'


def build(path, output):
    model = load(path)
    hinge, parts, points = door_parts(model, NODE.decode())
    assert hinge == HINGE and len(parts) == 3
    low = [min(p[a] for p in points) for a in range(3)]
    high = [max(p[a] for p in points) for a in range(3)]
    center = [(a+b)*.5 for a,b in zip(low, high)]
    spans = [b-a for a,b in zip(low, high)]
    for part in parts:
        for vertex in part.data.vertices:
            vertex.x -= center[0]
            vertex.y -= center[1]
            vertex.z -= center[2]
        set_bound(part.data)
        part.update_tangent_space()
    root = NifFormat.BSFadeNode()
    root.name = b'HighwaymanBonnetDebris'
    root.flags = 14
    root.rotation.set_identity()
    root.scale = 1
    flags = NifFormat.BSXFlags()
    flags.name = b'BSX'
    flags.integer_data = 2 | 64 | 256
    root.add_extra_data(flags)
    for part in parts:
        root.add_child(part)
    donor = load(ROOT / 'mod/meshes/drivables/clutter/jerry_can.nif')
    collision = NifFormat.bhkCollisionObject()
    collision.target = root
    collision.flags = 13
    collision.body = box_body(donor.roots[0].collision_object.body, MASS, spans)
    collision.body.restitution = 0.04
    collision.body.angular_damping = 0.2
    #keep the panel out of its parent car until the launch has cleared the bay
    collision.body.havok_col_filter.flags_and_part_number = 0x40
    collision.body.havok_col_filter_copy.flags_and_part_number = 0x40
    root.collision_object = collision
    model.roots = [root]
    stream = io.BytesIO()
    model.write(stream)
    check = NifFormat.Data()
    check.read(io.BytesIO(stream.getvalue()))
    body = check.roots[0].collision_object.body
    assert body.mass == MASS and body.motion_system == 4 and body.quality_type == 3
    assert body.collision_response == 1 and body.havok_col_filter.layer == 10
    assert all(not p.skin_instance for p in check.roots[0].children)
    assert sum(p.data.num_triangles for p in parts) == sum(
        p.data.num_triangles for p in check.roots[0].children)
    write_atomic(output, stream.getvalue())
    #the intact shell is the projectile collider; include its top surface, not its sides
    hull_top = max(v.z*7 for b in load(path).get_global_iterator()
                   if isinstance(b, NifFormat.bhkConvexVerticesShape) for v in b.vertices)
    hit_low = [low[0]-4, low[1]-4, low[2]-6]
    hit_high = [high[0]+4, high[1]+4, max(high[2], hull_top)+4]
    offset = [center[a]-hinge[a] for a in range(3)]
    vec = lambda values: '{' + ', '.join(f'{v:.6f}f' for v in values) + '}'
    header = '\n'.join(('#pragma once', '', 'namespace Drivables::HighwaymanBonnet', '{',
        '\tconstexpr unsigned int kProfileLow = 0x000B03;',
        f'\tconstexpr unsigned int kPropLow = 0x{PROP_LOW:06X};',
        '\tconstexpr char kNode[] = "HighwaymanBonnet";',
        f'\tconstexpr float kCenterOffset[3] = {vec(offset)};',
        f'\tconstexpr float kHitMinimum[3] = {vec(hit_low)};',
        f'\tconstexpr float kHitMaximum[3] = {vec(hit_high)};', '}', ''))
    write_atomic(HEADER, header.encode('ascii'))
    result = dict(minimum=low, maximum=high, center=center, center_offset=offset,
                  hit_minimum=hit_low, hit_maximum=hit_high, mass=MASS,
                  triangles=sum(p.data.num_triangles for p in parts))
    print(json.dumps(result, indent=2))
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--model', type=Path, default=MODEL)
    parser.add_argument('--output', type=Path, default=OUTPUT)
    args = parser.parse_args()
    build(args.model, args.output)
