"""Bake the tow hitch's tiling steel sheet from the Poly Haven rusty metal (CC0)."""
from pathlib import Path
import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'assets/source/polyhaven-rusty-metal-02/rusty_metal_02_diff_2k.jpg'
OUT = ROOT / 'assets/work/tow_hitch/textures_png'
SIZE = 512


def main():
	OUT.mkdir(parents=True, exist_ok=True)
	diffuse = Image.open(SOURCE).convert('RGB').resize((SIZE, SIZE), Image.LANCZOS)
	colour = np.asarray(diffuse).astype(float)
	#darker and greyer than the sheet, a painted drawbar rather than bare rust
	grey = colour.mean(axis=2, keepdims=True)
	colour = (colour * 0.45 + grey * 0.25).clip(0, 255).astype('uint8')
	Image.fromarray(colour).save(OUT / 'tow_hitch_d.png')
	normal = Image.new('RGBA', (SIZE, SIZE), (128, 128, 255, 70))
	normal.save(OUT / 'tow_hitch_n.png')
	(OUT / 'manifest.txt').write_text('tow_hitch_d.png|BC1_UNORM|diffuse\ntow_hitch_n.png|BC3_UNORM|normal\n')


if __name__ == '__main__':
	main()
