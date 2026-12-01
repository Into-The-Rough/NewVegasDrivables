"""Lay the vanilla brahmin cart's plank over the wooden cart's sheet as an FNV diffuse and normal/gloss map."""
import io
from pathlib import Path
import numpy as np
from PIL import Image, ImageFilter
from bsa_archive import BSAReader
from remap_cart_body import SIZE, BOARD_WIDTH, carried_shade

ROOT = Path(__file__).resolve().parents[1]
BSA = Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Textures2.bsa')
PLANK = 'textures\\vehicles\\nv_woodcart.dds'
#the one long plank on the vanilla sheet
PLANK_BOX = (0, 334, 512, 380)
OUT = ROOT / 'assets/work/wooden_cart/textures_png'
#a board is as wide as the body's layout takes it and this long
BOARD_LENGTH = 300
SEAM = 0.78
BLEND = 48
RELIEF = 3.0
GLOSS = 19


def loop(strip):
	"""wrap the plank end to end by crossfading its ends"""
	length = strip.shape[0] - BLEND
	ramp = np.linspace(0, 1, BLEND)[:, None, None]
	out = strip[:length].copy()
	out[:BLEND] = strip[:BLEND] * ramp + strip[length:] * (1 - ramp)
	return out


def boards(plank):
	"""columns of the plank, each rolled, flipped and shaded a little differently"""
	rng = np.random.default_rng(7)
	plank = Image.fromarray(loop(plank).astype('uint8')).resize((BOARD_WIDTH, BOARD_LENGTH), Image.LANCZOS)
	plank = np.asarray(plank).astype(float)
	repeats = -(-SIZE // BOARD_LENGTH)
	edge = np.ones(BOARD_WIDTH)
	edge[0] = edge[-1] = SEAM
	sheet = np.zeros((SIZE, SIZE, 3))
	for x in range(0, SIZE, BOARD_WIDTH):
		column = np.concatenate([plank[::(1 if rng.random() < 0.5 else -1)] for _ in range(repeats)])
		column = np.roll(column, int(rng.integers(0, len(column))), axis=0)[:SIZE]
		if rng.random() < 0.5:
			column = column[:, ::-1]
		column = column * rng.uniform(0.88, 1.1) * edge[None, :, None]
		width = min(BOARD_WIDTH, SIZE - x)
		sheet[:, x:x + width] = column[:, :width]
	return sheet


def normal_map(diffuse):
	height = np.asarray(diffuse.convert('L').filter(ImageFilter.GaussianBlur(0.8))).astype(float) / 255
	dx = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) * RELIEF
	dy = (np.roll(height, -1, 0) - np.roll(height, 1, 0)) * RELIEF
	#directx green down, the image's y already runs down
	normal = np.dstack((-dx, -dy, np.ones_like(height)))
	normal /= np.linalg.norm(normal, axis=2, keepdims=True)
	out = Image.fromarray((normal * 127.5 + 127.5).round().astype('uint8')).convert('RGBA')
	out.putalpha(GLOSS)
	return out


def main():
	OUT.mkdir(parents=True, exist_ok=True)
	sheet = Image.open(io.BytesIO(BSAReader(str(BSA)).extract(PLANK))).convert('RGB')
	plank = np.asarray(sheet.crop(PLANK_BOX).transpose(Image.ROTATE_90)).astype(float)
	#the baked shade's 0..255 is a gain of 0.8..1.3
	gain = 0.8 + carried_shade() / 255 * 0.5
	diffuse = Image.fromarray(np.clip(boards(plank) * gain[..., None], 0, 255).astype('uint8'))
	diffuse.save(OUT / 'cart_wooden_d.png')
	normal_map(diffuse).save(OUT / 'cart_wooden_n.png')
	(OUT / 'manifest.txt').write_text('cart_wooden_d.png|BC1_UNORM|diffuse\ncart_wooden_n.png|BC3_UNORM|normal\n')
	print('diffuse mean %s' % np.asarray(diffuse).reshape(-1, 3).mean(0).round(1))


if __name__ == '__main__':
	main()
