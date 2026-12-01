"""Convert the H1's separate paint and detail atlases to FNV diffuse/gloss maps."""
from pathlib import Path
import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'assets/work/hummer-h1-monster-truck'
SOURCE = WORK / 'source/textures'
OUT = WORK / 'textures_png'


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    manifest = []
    for key, source in (('paint', 'car_monster_hummer_h1_livery02_occ_Out.png'),
                        ('body', 'car_monster_hummer_h1_livery02_df_Out.png'),
                        ('tires', 'car_tires_df_Out.png')):
        diffuse = Image.open(SOURCE / source).convert('RGB')
        stem = 'hummer_' + key
        #make_hummer_liveries.py paints the body colour
        if key != 'paint':
            diffuse.save(OUT / (stem + '_d.png'))
            manifest.append(stem + '_d.png|BC1_UNORM|diffuse')
        if key == 'body':
            normal = Image.open(SOURCE / 'car_monster_hummer_h1_df_nm_Out.png').convert('RGBA')
        else:
            normal = Image.new('RGBA', (128, 128), (128, 128, 255, 0))
        normal.putalpha(45 if key == 'tires' else 90)
        normal.save(OUT / (stem + '_n.png'))
        manifest.append(stem + '_n.png|BC3_UNORM|normal')
        colour = np.asarray(diffuse).astype(float)
        grey = colour.mean(axis=2, keepdims=True)
        charred = (colour * .12 + grey * .10).clip(0, 255).astype('uint8')
        Image.fromarray(charred).save(OUT / (stem + '_wreck_d.png'))
        manifest.append(stem + '_wreck_d.png|BC1_UNORM|diffuse')
    (OUT / 'manifest.txt').write_text('\n'.join(manifest) + '\n')


if __name__ == '__main__':
    main()
