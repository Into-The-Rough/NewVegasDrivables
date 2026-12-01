#!/usr/bin/env python3
"""Ship the army jeep's Long 15 sheets under Drivables names, with the missing maps authored."""

import shutil
import subprocess
from pathlib import Path

import numpy as np
from PIL import Image
from scipy import ndimage

from make_motor_chariot_hulk_textures import char

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'assets/source/jeep_army/original/textures'
PNG = ROOT / 'assets/work/jeep_army/textures_png'
OUT = ROOT / 'mod/textures/drivables'
#donor diffuses already carry dx9 headers and full mip chains, so they ship byte for byte
COPIES = {
    'postpaintncr.dds': 'jeep_army_paint_d.dds', 'postpaintncr2.dds': 'jeep_army_paint_worn_d.dds',
    'postpartscar03ncr.dds': 'jeep_army_parts_d.dds', 'postpartscar03army.dds': 'jeep_army_parts_worn_d.dds',
    'truckncrdecal.dds': 'jeep_army_decal_d.dds',
}
HULKS = {'postpaintncr2.dds': 'jeep_army_paint_hulk_d', 'postpartscar03army.dds': 'jeep_army_parts_hulk_d'}
RELIEF = 2.2
GLOSS = (14, 46)


def parts_normal(diffuse):
    """the donor names a parts normal map its archive never shipped: relief from the diffuse's own shading"""
    rgba = np.asarray(diffuse.convert('RGBA'), dtype=np.float32) / 255
    height = ndimage.gaussian_filter(rgba[..., :3].mean(axis=2), 1.0, mode='wrap')
    dx = ndimage.sobel(height, axis=1, mode='wrap') * RELIEF
    dy = ndimage.sobel(height, axis=0, mode='wrap') * RELIEF
    normal = np.dstack((-dx, -dy, np.ones_like(height)))
    normal /= np.linalg.norm(normal, axis=2, keepdims=True)
    gloss = GLOSS[0] + (GLOSS[1] - GLOSS[0]) * ndimage.gaussian_filter(height, 2.0, mode='wrap')
    out = np.dstack(((normal * 0.5 + 0.5) * 255, gloss))
    return Image.fromarray(np.clip(out, 0, 255).astype(np.uint8), 'RGBA')


def main():
    PNG.mkdir(parents=True, exist_ok=True)
    OUT.mkdir(parents=True, exist_ok=True)
    for source, name in COPIES.items():
        shutil.copyfile(SOURCE / source, OUT / name)
    manifest = []
    Image.open(SOURCE / 'postpaint_n.dds').convert('RGBA').save(PNG / 'jeep_army_paint_n.png')
    manifest.append('jeep_army_paint_n.png|DXT5|normal')
    parts_normal(Image.open(SOURCE / 'postpartscar03ncr.dds')).save(PNG / 'jeep_army_parts_n.png')
    manifest.append('jeep_army_parts_n.png|DXT5|normal')
    for source, stem in HULKS.items():
        char(Image.open(SOURCE / source)).save(PNG / f'{stem}.png')
        manifest.append(f'{stem}.png|DXT5|diffuse')
    (PNG / 'manifest.txt').write_text('\n'.join(manifest) + '\n')
    subprocess.run(['bash', str(ROOT / 'tools/compile_texture_manifest.sh'), str(PNG)], check=True)


if __name__ == '__main__':
    main()
