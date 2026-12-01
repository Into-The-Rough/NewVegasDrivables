"""Add live needles to the existing DeSoto faces, retaining their ring and ticks."""
import argparse
import math
from pathlib import Path
from texture_finish import finish
import numpy as np
from PIL import Image, ImageDraw, ImageFont
from build_boat02 import geometry, private_shader
from build_vertibird_onebody import load, find, make_node
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
MODEL = ROOT/'mod/meshes/drivables/desoto/desoto_onebody.nif'
TEXTURES = ROOT/'mod/textures/drivables/desoto'
DIALS = [('Speed', 33, 'MPH', [(i*5, str(i*20)) for i in range(7)]),
         ('Rpm', 46, 'RPM\nx1000', [(0, '0'), (10, '3'), (20, '6'), (30, '9')]),
         ('Fuel', 20, 'FUEL', [(0, 'E'), (15, '1/2'), (30, 'F')])]


def textures():
    TEXTURES.mkdir(parents=True, exist_ok=True)
    original = Image.open(ROOT/'mod/textures/drivables/desoto_instruments_d.dds').convert('RGB')
    font = ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf', 18)
    small = ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf', 15)
    for name, _, label, marks in DIALS:
        image = original.copy()
        draw = ImageDraw.Draw(image)
        #the baked needle and hub lie inside radius 88; all original ticks start at 97
        draw.ellipse((40, 40, 216, 216), fill=original.getpixel((128, 50)))
        for tick, text in marks:
            a = math.radians(135+tick*9)
            draw.text((128+72*math.cos(a), 128+72*math.sin(a)), text,
                      font=font, anchor='mm', fill=(218, 208, 172))
        draw.text((128, 177), label, font=small, anchor='mm', fill=(218, 208, 172))
        draw.ellipse((122, 122, 134, 134), fill=(154, 150, 133))
        image.save(TEXTURES/(name.lower()+'.dds'))
        finish(TEXTURES/(name.lower()+'.dds'), 'mips')
    Image.new('RGB', (4, 4), (210, 111, 65)).save(TEXTURES/'needle.dds')


def properties(source, texture):
    result = []
    for prop in source:
        if isinstance(prop, N.BSShaderPPLightingProperty):
            prop = private_shader(prop)
            original = prop.texture_set
            prop.texture_set = N.BSShaderTextureSet()
            prop.texture_set.deepcopy(original)
            prop.texture_set.textures[0] = ('textures\\drivables\\desoto\\'+texture+'.dds').encode()
        result.append(prop)
    return result


def install(root):
    for name, centre_y, _, _ in DIALS:
        if find(root, 'DeSotoDial'+name):
            continue
        face = find(root, 'DeSotoGauge'+str(centre_y))
        assert face is not None
        parent = next(n for n in root.tree() if isinstance(n, N.NiNode) and face in n.children)
        assert face.controller is None and face.collision_object is None
        assert np.allclose(face.rotation.as_list(), np.eye(3), atol=1e-6) and face.scale == 1
        #the old unlabelled face was mirrored when seen from the driver's side
        for uv in face.data.uv_sets[0]:
            uv.u = 1-uv.u
        face.update_tangent_space()
        props = properties(face.properties, name.lower())
        for i, prop in enumerate(props):
            face.properties[i] = prop
        centre = N.Vector3()
        centre.x, centre.y, centre.z = 42.3, centre_y, 79
        centre = centre*face.get_transform(parent)
        pivot = make_node('DeSotoDial'+name, centre.as_list())
        pivot.flags |= 1
        pivot.add_child(geometry('DeSotoNeedle'+name,
            [(-.08, -.09, -.35), (-.08, 0, 3.2), (-.08, .09, -.35)],
            [(0, 1, 2)], properties(face.properties, 'needle')))
        parent.add_child(pivot)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--source', type=Path, default=MODEL)
    parser.add_argument('--output', type=Path, default=MODEL)
    args = parser.parse_args()
    textures()
    data = load(args.source)
    install(data.roots[0])
    with args.output.open('wb') as stream:
        data.write(stream)


if __name__ == '__main__':
    main()
