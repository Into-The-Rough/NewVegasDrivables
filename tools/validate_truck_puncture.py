#!/usr/bin/env python3
"""Check the shipped skin against production poses and render an offline preview."""

import argparse
import io
import json
import math
import subprocess
from pathlib import Path

from pyffi.formats.nif import NifFormat
from build_truck_puncture import MODEL, ROOT, RIG, unique, validate, local_points
from build_vehicle_onebody import load, world_map, body_summary


def blob(block, data):
    stream = io.BytesIO()
    block.write(stream, data)
    return stream.getvalue()


def shader_flags(shape):
    return [(type(prop).__name__, tuple(getattr(prop.shader_flags, a.name) for a in prop.shader_flags._attribute_list),
             tuple(getattr(prop.shader_flags_2, a.name) for a in prop.shader_flags_2._attribute_list),
             tuple(prop.texture_set.textures) if prop.texture_set else ())
            for prop in shape.properties if isinstance(prop, NifFormat.BSShaderPPLightingProperty)]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--before', required=True, type=Path)
    parser.add_argument('--harness', required=True, type=Path)
    parser.add_argument('--output', type=Path, default=ROOT / 'assets/work/truck-puncture')
    args = parser.parse_args()
    before, after = load(args.before), load(MODEL)
    root = after.roots[0]
    report = validate(root)
    shapes = {b.name: b for b in root.tree() if isinstance(b, NifFormat.NiTriShape)}
    before_shapes = {b.name: b for b in before.roots[0].tree() if isinstance(b, NifFormat.NiTriShape)}
    assert shapes.keys() == before_shapes.keys()
    unchanged = 0
    for name, old in before_shapes.items():
        if name.endswith(b'_Tire') and shapes[name].skin_instance:
            continue
        new = shapes[name]
        assert blob(old.data, before) == blob(new.data, after), name
        assert old.get_transform().as_list() == new.get_transform().as_list(), name
        assert shader_flags(old) == shader_flags(new), name
        unchanged += 1
    before_nodes = {b.name: b for b in before.roots[0].tree() if isinstance(b, NifFormat.NiNode)}
    for name, old in before_nodes.items():
        new = unique(root, name)
        assert old.get_transform().as_list() == new.get_transform().as_list(), name
    assert body_summary(before.roots[0].collision_object.body) == body_summary(root.collision_object.body)
    tyre = shapes[b'WheelFL_Tire']
    rig = unique(root, RIG)
    wheel = unique(root, b'WheelFL')
    radius, bead = report['radius'], report['bead']
    original = local_points(before_shapes[b'WheelFL_Tire'], before_nodes[b'WheelFL'],
                            world_map(before.roots[0]))
    bind, _ = tyre.get_skin_deformation()
    bind_error = max(math.dist(v, (b.x, b.y, b.z)) for v, b in zip(original, bind))
    assert bind_error < 0.001, bind_error
    inner = [i for i, point in enumerate(original) if math.hypot(point[0], point[2]) <= bead]
    assert inner
    poses = []
    worst_penetration = 0
    worst_pin = 0
    for angle, contact, flat in [(0, 1, 0), (0, 1, 1), (math.pi/8, 1, 1),
                                  (math.pi/2, 1, 1), (math.pi, 1, 1), (0, 0, 1), (1.3, 1, 0)]:
        output = subprocess.run([str(args.harness), str(radius), str(bead),
                                 str(angle), str(contact), str(flat)], text=True,
                                capture_output=True, check=True)
        transforms = [tuple(map(float, line.split(','))) for line in output.stdout.splitlines()]
        assert len(transforms) == 16
        for bone, (x, z, scale) in zip(list(tyre.skin_instance.bones)[1:], transforms):
            bone.translation.x, bone.translation.y, bone.translation.z = x, 0, z
            bone.scale = scale
        points, _ = tyre.get_skin_deformation()
        points = [(v.x, v.y, v.z) for v in points]
        pin = max(math.dist(original[i], points[i]) for i in inner)
        worst_pin = max(worst_pin, pin)
        assert pin < 0.001, pin
        if flat == 0:
            assert max(math.dist(a, b) for a, b in zip(original, points)) < 0.001
        cosine, sine = math.cos(angle), math.sin(angle)
        rotated = [(cosine*x+sine*z, y, -sine*x+cosine*z) for x, y, z in points]
        drop = float(output.stderr.strip().removeprefix('drop='))
        if contact and flat:
            penetration = max(0, -min(v[2] for v in rotated) - (radius-drop))
            worst_penetration = max(worst_penetration, penetration)
            assert penetration < 1.5, penetration
        poses.append((rotated, radius-drop))
    report.update({'unchanged_other_shapes': unchanged, 'unchanged_existing_nodes': len(before_nodes),
                   'bind_error': bind_error, 'bead_pin_error': worst_pin,
                   'max_contact_error': worst_penetration, 'poses_checked': len(poses)})
    args.output.mkdir(parents=True, exist_ok=True)
    (args.output/'validation.json').write_text(json.dumps(report, indent=2)+'\n')
    from PIL import Image, ImageDraw, ImageFont
    triangles = list(tyre.data.get_triangles())
    rim = shapes[b'WheelFL_Chassis']
    rim_points = local_points(rim, wheel, world_map(root))
    image = Image.new('RGB', (1500, 1000), '#f0f2f4')
    draw = ImageDraw.Draw(image)
    font = ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf', 17)
    draw.text((35, 18), 'Truck front-left tyre: exported NIF driven by the production bone poses', fill='#202830', font=font)
    draw.text((35, 45), 'Metal rim unchanged in size; rubber bead pinned to rim. Gold line = ground.', fill='#202830', font=font)
    for column, index in enumerate((0, 1, 2)):
        points, height = poses[index]
        angle = math.pi/8 if index == 2 else 0
        c, s = math.cos(angle), math.sin(angle)
        metal_points = [(c*x+s*z, y, -s*x+c*z) for x, y, z in rim_points]
        for row, horizontal in enumerate((0, 1)):
            left, top = column*500, 95+row*440
            title = ('Inflated', 'Punctured', 'Punctured, rotated 22.5 degrees')[column]
            draw.text((left+35, top), title, fill='#202830', font=font)
            draw.text((left+35, top+25), 'Side view' if row == 0 else 'Tread view', fill='#586570', font=font)
            ground = top+390
            draw.line((left+35, ground, left+465, ground), fill='#b18a28', width=3)
            polygons = []
            for verts, tris, colour in ((points, triangles, '#454b52'),
                                        (metal_points, rim.data.get_triangles(), '#b3b9bd')):
                for tri in tris:
                    screen = [(left+250+verts[i][horizontal]*3.3, ground-(verts[i][2]+height)*3.3) for i in tri]
                    depth = sum(verts[i][1-horizontal] for i in tri)/3
                    polygons.append((depth, screen, colour))
            for depth, screen, colour in sorted(polygons, key=lambda item: item[0]):
                draw.polygon(screen, fill=colour, outline='#75818a')
    image.save(args.output/'preview.png')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
