#!/usr/bin/env python3
"""Check the fleet's actual serialized skins, untouched assets and production poses."""

import argparse
import json
import math
import subprocess
from pathlib import Path

from pyffi.formats.nif import NifFormat
from build_fleet_punctures import SPECS, ROOT, selected
from build_truck_puncture import load, world_map, local_points, local_vectors, validate_wheel
from build_vehicle_onebody import body_summary
from validate_truck_puncture import blob, shader_flags


def keyed(root, cls):
    result = {}
    for block in root.tree():
        if not isinstance(block, cls):
            continue
        if block.name in result:
            raise ValueError(f'duplicate {cls.__name__} name {block.name!r}')
        result[block.name] = block
    return result


def node_paths(root):
    result = {}
    def visit(node, path):
        if not isinstance(node, NifFormat.NiNode):
            return
        path = path + (node.name,)
        assert path not in result, path
        result[path] = node
        for child in node.children:
            visit(child, path)
    visit(root, ())
    return result


def validate(vehicle, before_dir, harness):
    path = Path(f'mod/meshes/drivables/{vehicle}/{vehicle}_onebody.nif')
    before, after = load(before_dir / path), load(ROOT / path)
    oldroot, root = before.roots[0], after.roots[0]
    old_shapes = keyed(oldroot, NifFormat.NiTriShape)
    shapes = keyed(root, NifFormat.NiTriShape)
    assert old_shapes.keys() == shapes.keys()
    chosen = list(selected(root, vehicle))
    changed = {shape.name for _, shape, _, _ in chosen}
    for name, old in old_shapes.items():
        new = shapes[name]
        assert old.flags == new.flags and old.controller is None and new.controller is None, name
        if name not in changed:
            assert blob(old.data, before) == blob(new.data, after), name
            assert old.get_transform().as_list() == new.get_transform().as_list(), name
            assert shader_flags(old) == shader_flags(new), name
            if old.skin_instance:
                assert new.skin_instance
                assert [b.name for b in old.skin_instance.bones] == [b.name for b in new.skin_instance.bones], name
                assert blob(old.skin_instance.data, before) == blob(new.skin_instance.data, after), name
                assert blob(old.skin_instance.skin_partition, before) == blob(new.skin_instance.skin_partition, after), name
            else:
                assert not new.skin_instance, name
    old_nodes = node_paths(oldroot)
    new_nodes = node_paths(root)
    for name, old in old_nodes.items():
        new = new_nodes[name]
        assert old.get_transform().as_list() == new.get_transform().as_list(), name
        assert old.flags == new.flags, name
    assert body_summary(oldroot.collision_object.body) == body_summary(root.collision_object.body)
    if vehicle != 'truck_flatbed':
        assert not any(b.name == b'DrvTyreFLv1' for b in new_nodes.values())
    for wheel, *_ in chosen:
        rest = [c for c in wheel.children if getattr(c, 'name', None) == b'DrvWheelRest']
        assert len(rest) == 1
        assert rest[0].translation.as_tuple() == wheel.translation.as_tuple()
    oldworld = world_map(oldroot)
    report = []
    for wheel, shape, fraction, prefix, _flat in chosen:
        entry = validate_wheel(wheel, shape, prefix)
        radius, bead = entry['radius'], entry['bead']
        old = old_shapes[shape.name]
        oldwheel = next(b for b in old_nodes.values() if b.name == wheel.name)
        original = local_points(old, oldwheel, oldworld)
        bind, normals = shape.get_skin_deformation()
        error = max(math.dist(p, v.as_tuple()) for p, v in zip(original, bind))
        assert error < 0.001, (vehicle, wheel.name, error)
        expected_normals = local_vectors(old.data.normals, old, oldwheel, oldworld)
        normal_error = max((math.dist(p, v.as_tuple()) for p, v in zip(expected_normals, normals)), default=0)
        assert normal_error < 0.001, (vehicle, wheel.name, 'normals', normal_error)
        for attribute in ('tangents', 'bitangents'):
            expected = local_vectors(getattr(old.data, attribute), old, oldwheel, oldworld)
            assert max((math.dist(p, v.as_tuple()) for p, v in zip(expected, getattr(shape.data, attribute))), default=0) < 0.001
        assert list(old.data.get_triangles()) == list(shape.data.get_triangles())
        assert [[(v.u,v.v) for v in uv] for uv in old.data.uv_sets] == [[(v.u,v.v) for v in uv] for uv in shape.data.uv_sets]
        assert [(v.r,v.g,v.b,v.a) for v in old.data.vertex_colors] == [(v.r,v.g,v.b,v.a) for v in shape.data.vertex_colors]
        oldflags = []
        for prop in old.properties:
            if isinstance(prop, NifFormat.BSShaderPPLightingProperty):
                oldflags.append((prop, prop.shader_flags.sf_skinned))
                prop.shader_flags.sf_skinned = 1
        assert shader_flags(old) == shader_flags(shape), (vehicle, shape.name)
        for prop, flag in oldflags:
            prop.shader_flags.sf_skinned = flag
        fixed = [i for i, p in enumerate(original) if math.hypot(p[0], p[2]) <= bead]
        assert fixed
        pin_error, contact_error = 0, 0
        previews = []
        #quarter/half turns, mid-segment rotation, airborne, and repair after deformation
        poses = [(0,1,0),(0,1,1),(math.pi/8,1,1),(math.pi/2,1,1),(math.pi,1,1),(0,0,1),(1.3,1,0)]
        for angle, contact, flat in poses:
            output = subprocess.run([str(harness), str(radius), str(bead), str(angle), str(contact), str(flat)],
                                    text=True, capture_output=True, check=True)
            transforms = [tuple(map(float, line.split(','))) for line in output.stdout.splitlines()]
            assert len(transforms) == 16
            for bone, (x,z,scale) in zip(list(shape.skin_instance.bones)[1:], transforms):
                bone.translation.x, bone.translation.z, bone.scale = x,z,scale
            points, _ = shape.get_skin_deformation()
            points = [v.as_tuple() for v in points]
            pin_error = max(pin_error, max(math.dist(original[i], points[i]) for i in fixed))
            assert pin_error < 0.001, (vehicle, wheel.name, 'rim moved', pin_error)
            if flat == 0:
                assert max(math.dist(p, q) for p,q in zip(original,points)) < 0.001
            rotated = [(math.cos(angle)*x+math.sin(angle)*z,y,-math.sin(angle)*x+math.cos(angle)*z) for x,y,z in points]
            drop = float(output.stderr.strip().removeprefix('drop='))
            if flat and contact:
                contact_error = max(contact_error, max(0,-min(p[2] for p in rotated)-(radius-drop)))
                assert contact_error < 1.5, (vehicle, wheel.name, 'ground penetration', contact_error)
            previews.append((rotated,radius-drop))
        entry.update(bind_error=error, normal_error=normal_error, rim_pin_error=pin_error,
                     contact_error=contact_error, poses=len(poses), fixed_vertices=len(fixed))
        report.append(entry)
        if wheel.name == b'WheelFL':
            preview = (previews, list(shape.data.get_triangles()))
    return {'wheels': report, 'unchanged_other_shapes': len(shapes)-len(changed),
            'unchanged_existing_nodes': len(old_nodes), 'unchanged_physics': True}, preview


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--before', required=True, type=Path, help='snapshot directory with mod/meshes/...')
    parser.add_argument('--harness', required=True, type=Path)
    parser.add_argument('--output', required=True, type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    from PIL import Image, ImageDraw
    image = Image.new('RGB',(1350,len(SPECS)*250),'#eceef0')
    draw = ImageDraw.Draw(image)
    reports = {}
    for row, car in enumerate(SPECS):
        if not (args.before / f'mod/meshes/drivables/{car}/{car}_onebody.nif').exists():
            print(car, 'absent from the before snapshot, skipped', flush=True)
            continue
        report, (poses, triangles) = validate(car,args.before,args.harness)
        reports[car] = report
        radius = report['wheels'][0]['radius']
        for col,index in enumerate((0,1,5)):
            points, height = poses[index]
            left, top = 450*col, 250*row
            draw.text((left+12,top+10),car + (' / inflated',' / loaded puncture',' / unsupported puncture')[col],fill='black')
            scale = 85/radius
            ground = top+220
            draw.line((left+30,ground,left+420,ground),fill='#b58b21',width=2)
            for tri in sorted(triangles,key=lambda t:sum(points[i][1] for i in t),reverse=True):
                polygon=[(left+225+points[i][0]*scale,ground-(points[i][2]+height)*scale) for i in tri]
                fixed=all(math.hypot(points[i][0],points[i][2]) <= report['wheels'][0]['bead']+.001 for i in tri)
                draw.polygon(polygon,fill='#a5aab0' if fixed else '#3e4348',outline='#7e858c')
        print(car, len(report['wheels']), 'wheels validated', flush=True)
    image.save(args.output/'preview.png')
    (args.output/'validation.json').write_text(json.dumps(reports,indent=2)+'\n')


if __name__ == '__main__':
    main()
