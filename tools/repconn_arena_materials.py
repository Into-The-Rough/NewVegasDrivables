"""Faded REPCONN texture recipe and visual UV mapping; geometry stays untouched."""
import argparse
import io
from pathlib import Path
import subprocess

import numpy as np

from bsa_archive import BSAReader

ROOT = Path(__file__).resolve().parents[1]
DATA = Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data')
TEXCONV = ROOT.parent/'concrete-barriers-fnv/tools/vendor/texconv.exe'
MATERIALS = ('asphalt', 'wall', 'steel', 'paint', 'stands', 'sign')


def mapped_uv(name, position, normal, uv):
    """Return Blender UVs from the original arena UVs, in game-unit coordinates."""
    if name in ('paint', 'sign'):
        return tuple(uv)
    if name == 'wall':
        return uv[0]*512*.24/70, uv[1]
    axis = max(range(3), key=lambda i: abs(normal[i]))
    a, b = ((1, 2), (0, 2), (0, 1))[axis]
    scale = dict(asphalt=.22, steel=.45, stands=.25)[name]/70
    return position[a]*scale, position[b]*scale


def linear(rgb):
    rgb = np.asarray(rgb, dtype=float)/255
    return np.where(rgb <= .04045, rgb/12.92, ((rgb+.055)/1.055)**2.4)


def encoded(rgb):
    rgb = np.clip(rgb, 0, 1)
    return np.uint8(np.rint(255*np.where(rgb <= .0031308, rgb*12.92, 1.055*rgb**(1/2.4)-.055)))


def noise(shape, seed, radius):
    from scipy.ndimage import gaussian_filter
    values = gaussian_filter(np.random.default_rng(seed).random(shape), radius, mode='wrap')
    return np.clip(.5+(values-values.mean())/(values.std()*6), 0, 1)


def build_textures(folder):
    from PIL import Image, ImageDraw, ImageFont
    from scipy.ndimage import gaussian_filter
    folder = Path(folder)
    folder.mkdir(parents=True, exist_ok=True)
    work = ROOT/'build/repconn_materials_apply/textures'
    work.mkdir(parents=True, exist_ok=True)
    archives = [BSAReader(str(DATA/('Fallout - '+key+'.bsa'))) for key in ('Textures', 'Textures2')]

    def source(path, crop=None):
        path = 'textures/'+path+'.dds'
        archive = next(a for a in archives if a.has_file(path))
        image = Image.open(io.BytesIO(archive.extract(path))).convert('RGB')
        if crop:
            image = image.crop((0, 0, image.width//crop[0], image.height//crop[1]))
        return linear(image.resize((512, 512), Image.Resampling.LANCZOS))

    asphalt = source('landscape/asphaltwasteland02')
    concrete = source('architecture/urban/concretequad01', (2, 2))
    steel = source('landscape/roads/guardrail', (1, 2))
    sign = Image.new('RGB', (2048, 256), '#123d3f')
    draw = ImageDraw.Draw(sign)
    draw.rectangle((8, 8, 2039, 247), outline='#ddba54', width=10)
    font = '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf'
    draw.text((1024, 90), 'THE REPCONN ARENA', font=ImageFont.truetype(font, 112), anchor='mm', fill='#f1df9c')
    draw.text((1024, 192), 'ROCKET EIGHT  /  KART RACING', font=ImageFont.truetype(font, 46), anchor='mm', fill='#c5d9d4')
    colours = dict(asphalt=asphalt, wall=concrete*(1, .95, .84), steel=steel*(.7, .73, .72),
                   stands=concrete.copy(), paint=np.full((512, 512, 3), (.68, .52, .21)), sign=linear(sign))
    weather = dict(asphalt=.1, wall=.18, steel=.32, stands=.25, paint=.3, sign=.14)
    for index, (name, colour) in enumerate(colours.items()):
        shape = colour.shape[:2]
        grain = noise(shape, 811+index, 4)
        colour *= (1-weather[name]+weather[name]*grain[..., None])
        height = colour @ np.array((.2126, .7152, .0722))
        if name == 'wall':
            #dds row zero corresponds to the top of the authored blender uv band
            band = np.arange(shape[0])[:, None] < shape[0]*.44
            chips = noise(shape, 830, 1.4) > .43
            mask = band & chips
            colour[mask] = np.array((.115, .23, .19))*(.93+.07*grain[mask, None])
            height += mask*.005
        Image.fromarray(encoded(colour)).save(work/(name+'.png'))
        height = gaussian_filter(height, .6, mode='wrap')
        dx = (np.roll(height, -1, 1)-np.roll(height, 1, 1))*.5
        dy = (np.roll(height, -1, 0)-np.roll(height, 1, 0))*.5
        strength = dict(asphalt=2.5, wall=2., steel=1.8, stands=2., paint=.3, sign=.1)[name]
        normal = np.stack((-dx*strength, dy*strength, np.ones_like(dx)), axis=-1)
        normal /= np.linalg.norm(normal, axis=-1, keepdims=True)
        rgba = np.zeros((*shape, 4), dtype=np.uint8)
        rgba[..., :3] = np.uint8(np.rint((normal+1)*127.5))
        Image.fromarray(rgba).save(work/(name+'_n.png'))
        for suffix, fmt in (('', 'BC1_UNORM'), ('_n', 'BC3_UNORM')):
            win = lambda p: subprocess.check_output(['wslpath', '-w', str(p)], text=True).strip()
            result = subprocess.run([str(TEXCONV), '-nologo', '-y', '-dx9', '-m', '0', '-f', fmt,
                                     '-sepalpha', '-o', win(folder), win(work/(name+suffix+'.png'))],
                                    capture_output=True, text=True, check=True)
            print(result.stdout.strip())
    return folder


def apply_materials(source, target):
    from pyffi.formats.nif import NifFormat as N
    data = N.Data()
    with Path(source).open('rb') as stream:
        data.read(stream)
    shapes = [b for b in data.get_global_iterator() if isinstance(b, N.NiTriShape)]
    for shape in shapes:
        name = shape.name.decode().rstrip('0123456789')
        if name not in MATERIALS:
            raise ValueError('unexpected arena shape: '+name)
        shader = next(p for p in shape.properties if isinstance(p, N.BSShaderPPLightingProperty))
        if shader.texture_set.textures[1].endswith((name+'_n.dds').encode()):
            raise ValueError('input already has Faded REPCONN UVs; use the original mesh')
        shader.texture_set.textures[1] = ('textures\\drivables\\repconn_arena\\'+name+'_n.dds').encode()
        mesh = shape.data
        for position, normal, uv in zip(mesh.vertices, mesh.normals, mesh.uv_sets[0]):
            u, v = mapped_uv(name, position.as_list(), normal.as_list(), (uv.u, 1-uv.v))
            uv.u, uv.v = u, 1-v
        #pyffi normalizes the source normals while rebuilding tangents
        normals = [n.as_list() for n in mesh.normals]
        shape.update_tangent_space()
        for normal, values in zip(mesh.normals, normals):
            normal.x, normal.y, normal.z = values
    with Path(target).open('wb') as stream:
        data.write(stream)
    print('Updated visual materials on', len(shapes), 'shapes:', target)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--textures', type=Path, required=True)
    parser.add_argument('--source-mesh', type=Path)
    parser.add_argument('--output-mesh', type=Path)
    args = parser.parse_args()
    if bool(args.source_mesh) != bool(args.output_mesh):
        parser.error('source-mesh and output-mesh must be supplied together')
    build_textures(args.textures)
    if args.source_mesh:
        apply_materials(args.source_mesh, args.output_mesh)


if __name__ == '__main__':
    main()
