"""Fit scale decals and live needles inside the Corvega's original blank dials."""
import argparse
import math
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw, ImageFont
from build_corvega_controls import components
from build_boat02 import geometry
from build_small_plane_cockpit import face
from build_vertibird_onebody import load, find, make_node
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
MODEL = ROOT/'mod/meshes/drivables/corvega/corvega_onebody.nif'
TEXTURES = ROOT/'mod/textures/drivables/corvega_instruments'
DIALS = [('Speed', 1, 'MPH', [(i*5, str(i*20)) for i in range(7)]),
         ('Rpm', 3, 'RPM\nx1000', [(0, '0'), (10, '3'), (20, '6'), (30, '9')]),
         ('Fuel', 2, 'FUEL', [(0, 'E'), (15, '1/2'), (30, 'F')])]


def textures():
    TEXTURES.mkdir(parents=True, exist_ok=True)
    font = ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf', 18)
    small = ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf', 15)
    for name, _, label, marks in DIALS:
        image = Image.new('RGBA', (256, 256), (0, 0, 0, 0))
        draw = ImageDraw.Draw(image)
        ink = (218, 208, 172, 255)
        for tick in range(31):
            a = math.radians(-135+tick*9)
            def point(radius):
                return (128+radius*math.sin(a), 128-radius*math.cos(a))
            draw.line((point(111), point(96 if tick%5 == 0 else 104)), fill=ink, width=3)
        for tick, text in marks:
            a = math.radians(-135+tick*9)
            draw.text((128+72*math.sin(a), 128-72*math.cos(a)), text, font=font, anchor='mm', fill=ink)
        draw.text((128, 177), label, font=small, anchor='mm', fill=ink)
        draw.ellipse((122, 122, 134, 134), fill=(154, 150, 133, 255))
        image.save(TEXTURES/(name.lower()+'.dds'))
    Image.new('RGB', (4, 4), (210, 111, 65)).save(TEXTURES/'needle.dds')
    Image.new('RGBA', (4, 4), (128, 128, 255, 0)).save(TEXTURES/'flat_n.dds')


def properties(texture, decal):
    material = N.NiMaterialProperty()
    for colour in (material.ambient_color, material.diffuse_color):
        colour.r = colour.g = colour.b = 1
    material.alpha = 1
    shader = N.BSShaderPPLightingProperty()
    shader.shader_type = N.BSShaderType.SHADERDEFAULT
    shader.shader_flags.sf_z_buffer_test = 1
    shader.shader_flags_2.sf_2_z_buffer_write = int(not decal)
    shader.shader_flags.sf_alpha_texture = int(decal)
    shader.texture_clamp_mode = 3
    shader.texture_set = N.BSShaderTextureSet()
    shader.texture_set.num_textures = 6
    shader.texture_set.textures.update_size()
    shader.texture_set.textures[0] = ('textures\\drivables\\corvega_instruments\\'+texture+'.dds').encode()
    shader.texture_set.textures[1] = b'textures\\drivables\\corvega_instruments\\flat_n.dds'
    result = [material, shader]
    if decal:
        alpha = N.NiAlphaProperty()
        alpha.flags = 4845
        alpha.threshold = 0
        result.append(alpha)
    return result


def cap(source, component):
    hint = np.array([math.cos(math.radians(20)), 0, -math.sin(math.radians(20))])
    selected = []
    for triangle in component:
        p = np.array([source.data.vertices[i].as_list() for i in triangle])
        normal = np.cross(p[1]-p[0], p[2]-p[0])
        if normal@hint < -.99*np.linalg.norm(normal):
            selected.extend(triangle)
    assert len(selected) == 90, 'expected the original 32-sided front cap'
    points = np.array([source.data.vertices[i].as_list() for i in sorted(set(selected))])
    centre = points.mean(axis=0)
    _, _, axes = np.linalg.svd(points-centre, full_matrices=False)
    x = axes[-1]
    if x@hint < 0:
        x = -x
    assert np.max(np.abs((points-centre)@x)) < .001
    up = np.array([0, 0, 1])-x*x[2]
    up /= np.linalg.norm(up)
    left = np.cross(up, x)
    radius = np.linalg.norm(points-centre, axis=1).min()*.96
    return centre, np.array([x, left, up]), radius


def install(root):
    source = find(root, 'CorvegaInstruments')
    if source is None:
        return
    parent = next(n for n in root.tree() if isinstance(n, N.NiNode) and source in n.children)
    assert source.scale == 1 and source.rotation.is_identity() and source.translation.as_list() == [0, 0, 0]
    connected = components(source.data)
    for name, component, _, _ in DIALS:
        if find(root, 'CorvegaMount'+name):
            continue
        centre, basis, radius = cap(source, connected[component])
        mount = make_node('CorvegaMount'+name, centre-basis[0]*.03)
        for i in range(3):
            for j in range(3):
                setattr(mount.rotation, f'm_{i+1}{j+1}', basis[i, j])
        mount.add_child(face('CorvegaFace'+name, radius, properties(name.lower(), True)))
        pivot = make_node('CorvegaDial'+name, (0, 0, 0))
        pivot.flags |= 1
        pivot.add_child(geometry('CorvegaNeedle'+name,
            [(-.025, -radius*.025, -radius*.09), (-.025, 0, radius*.85), (-.025, radius*.025, -radius*.09)],
            [(0, 1, 2)], properties('needle', False)))
        mount.add_child(pivot)
        parent.add_child(mount)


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
