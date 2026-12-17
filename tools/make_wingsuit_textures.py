"""Paint retro-military wingsuit canvas, harness, normal map and Pip-Boy icon textures.

usage: python3 tools/make_wingsuit_textures.py --output assets/work/wingsuit/textures_png
then:  bash tools/compile_texture_manifest.sh assets/work/wingsuit/textures_png

For the inventory icon alone, run from the project root in WSL
    python3 tools/make_wingsuit_textures.py --icon-only
    /mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe -nologo -y -dx9 -m 0 -f BC3_UNORM -sepalpha -o "$(wslpath -w "$PWD/mod/textures/drivables/interface/icons")" "$(wslpath -w "$PWD/assets/work/wingsuit/textures_png/interface/icons/wingsuit.png")" < /dev/null
"""
import argparse
import subprocess
import math
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

SEED = 7731
SIZE = 1024


def noise(shape, scale, rng):
	small = rng.random((max(2, shape[0] // scale), max(2, shape[1] // scale)))
	return np.asarray(Image.fromarray((small * 255).astype(np.uint8)).resize(shape[::-1], Image.BICUBIC), float) / 255.0


def height_to_normal(height, strength=3.0, spec=None):
	gx = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * 0.5 * strength
	gy = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * 0.5 * strength
	nx, ny, nz = -gx, -gy, np.ones_like(height)
	ln = np.sqrt(nx * nx + ny * ny + nz * nz)
	rgba = np.zeros((*height.shape, 4), np.uint8)
	rgba[..., 0] = np.clip((nx / ln * 0.5 + 0.5) * 255.0, 0, 255).astype(np.uint8)
	rgba[..., 1] = np.clip((ny / ln * 0.5 + 0.5) * 255.0, 0, 255).astype(np.uint8)
	rgba[..., 2] = np.clip((nz / ln * 0.5 + 0.5) * 255.0, 0, 255).astype(np.uint8)
	rgba[..., 3] = np.clip((spec if spec is not None else np.full_like(height, 0.25)) * 255.0, 0, 255).astype(np.uint8)
	return Image.fromarray(rgba, "RGBA")


def paint_sheet(out_dir: Path):
	"""UV layout (1024x1024):
	- Left half  (u 0.00..0.50, v 0.00..1.00): quilted olive-drab ram-air wing canvas (6 pressure cells, leading-edge tape, orange-amber warning stripe, stencil)
	- Right-top  (u 0.50..1.00, v 0.00..0.50): heavy canvas backpack shell & folded wing-sleeve casing + riveted stencil
	- Right-bot  (u 0.50..1.00, v 0.50..1.00): dark oiled leather harness straps, webbed ripcord & aged brass buckles
	"""
	rng = np.random.default_rng(SEED)
	yy, xx = np.mgrid[0:SIZE, 0:SIZE]
	u = xx / SIZE
	v = yy / SIZE

	weave = (np.sin(xx * 1.15) * np.sin(yy * 1.15)) * 0.5 + 0.5
	fine = noise((SIZE, SIZE), 6, rng)
	grime = noise((SIZE, SIZE), 48, rng)
	blotch = noise((SIZE, SIZE), 140, rng)

	rgb = np.zeros((SIZE, SIZE, 3), float)
	height = np.full((SIZE, SIZE), 0.5, float)
	spec = np.full((SIZE, SIZE), 0.14, float)

	# --- Left half: ram-air wing fabric (olive drab ripstop + 6 inflated cell baffles) ---
	wing = u < 0.5
	wu = np.clip(u / 0.5, 0.0, 1.0)
	cell_pos = (wu * 6.0) % 1.0
	cell_idx = np.floor(wu * 6.0).astype(int)
	puff = np.sin(cell_pos * math.pi)
	seam = np.exp(-((np.minimum(cell_pos, 1.0 - cell_pos)) / 0.025) ** 2)

	olive_a = np.array([66.0, 74.0, 50.0])
	olive_b = np.array([76.0, 82.0, 56.0])
	base = np.where((cell_idx % 2 == 0)[..., None], olive_a, olive_b)
	#subtle desert dust & sun fade toward trailing edge
	sun = 0.90 + 0.16 * (1.0 - v) + 0.10 * (blotch - 0.5)
	shade = 0.88 + 0.18 * puff - 0.18 * seam
	wing_rgb = base * (sun * shade)[..., None] + (weave - 0.5)[..., None] * 6.0 + (fine - 0.5)[..., None] * 10.0

	#reinforced charcoal leading-edge hem (v < 0.09) and trailing hem (v > 0.93)
	lead = (v < 0.095) & wing
	trail = (v > 0.935) & wing
	hem_col = np.array([44.0, 46.0, 38.0])
	wing_rgb = np.where((lead | trail)[..., None], hem_col + (fine - 0.5)[..., None] * 8.0, wing_rgb)

	#high-vis weathered rust-orange + cream identification band across v = 0.16..0.24
	stripe_o = (v >= 0.16) & (v <= 0.215) & wing
	stripe_c = (v > 0.215) & (v <= 0.245) & wing
	wear = 0.85 + 0.25 * grime
	wing_rgb = np.where(stripe_o[..., None], np.array([154.0, 74.0, 34.0]) * wear[..., None], wing_rgb)
	wing_rgb = np.where(stripe_c[..., None], np.array([178.0, 168.0, 136.0]) * wear[..., None], wing_rgb)

	#ripstop crosshatch normal & inflated baffle dome
	wing_h = 0.45 + 0.22 * puff - 0.18 * seam + 0.04 * weave + 0.03 * fine
	wing_s = 0.14 + 0.06 * puff

	rgb = np.where(wing[..., None], wing_rgb, rgb)
	height = np.where(wing, wing_h, height)
	spec = np.where(wing, wing_s, spec)

	# --- Right-top: surplus canvas backpack container shell ---
	pack = (u >= 0.5) & (v < 0.5)
	pu = np.clip((u - 0.5) / 0.5, 0.0, 1.0)
	pv = np.clip(v / 0.5, 0.0, 1.0)
	pack_col = np.array([78.0, 80.0, 58.0]) * (0.86 + 0.22 * grime - 0.12 * blotch)[..., None]
	pack_col += (weave - 0.5)[..., None] * 9.0 + (fine - 0.5)[..., None] * 10.0
	#stitched border & flap seam across pv = 0.32
	flap = np.exp(-((pv - 0.32) / 0.014) ** 2)
	edge = (pu < 0.05) | (pu > 0.95) | (pv < 0.05) | (pv > 0.95)
	pack_col = np.where(edge[..., None], pack_col * 0.72, pack_col * (1.0 - 0.24 * flap)[..., None])
	#vertical webbing straps over pack shell at pu = 0.24, 0.76
	strap_band = (np.abs(pu - 0.24) < 0.055) | (np.abs(pu - 0.76) < 0.055)
	pack_col = np.where(strap_band[..., None], np.array([54.0, 50.0, 40.0]) + (weave - 0.5)[..., None] * 7.0, pack_col)
	pack_h = 0.48 + 0.10 * strap_band - 0.16 * flap + 0.05 * weave + 0.03 * fine
	pack_s = np.where(strap_band, 0.24, 0.16)

	rgb = np.where(pack[..., None], pack_col, rgb)
	height = np.where(pack, pack_h, height)
	spec = np.where(pack, pack_s, spec)

	# --- Right-bottom: dark leather harness straps (v 0.50..0.78) + riveted brass/steel hardware (v 0.78..1.00) ---
	leather = (u >= 0.5) & (v >= 0.5) & (v < 0.78)
	metal = (u >= 0.5) & (v >= 0.78)
	l_col = np.array([56.0, 40.0, 28.0]) * (0.85 + 0.28 * fine)[..., None]
	l_col += (grime - 0.5)[..., None] * 14.0
	l_h = 0.52 + 0.09 * fine + 0.05 * grime
	l_s = 0.38

	m_col = np.array([138.0, 120.0, 74.0]) * (0.78 + 0.32 * fine)[..., None]
	#dark gunmetal stripe on right quarter for steel D-rings & clips
	steel = metal & (u >= 0.75)
	m_col = np.where(steel[..., None], np.array([86.0, 88.0, 84.0]) * (0.82 + 0.28 * fine)[..., None], m_col)
	m_h = 0.62 + 0.06 * fine
	m_s = 0.78

	rgb = np.where(leather[..., None], l_col, rgb)
	height = np.where(leather, l_h, height)
	spec = np.where(leather, l_s, spec)
	rgb = np.where(metal[..., None], m_col, rgb)
	height = np.where(metal, m_h, height)
	spec = np.where(metal, m_s, spec)

	img = Image.fromarray(np.clip(rgb, 0, 255).astype(np.uint8), "RGB")
	draw = ImageDraw.Draw(img)
	#stenciled military markings on wing & pack
	try:
		font_lg = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 34)
		font_sm = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 22)
	except Exception:
		font_lg = ImageFont.load_default()
		font_sm = font_lg
	stencil_col = (188, 180, 146)
	draw.text((88, 340), "WS-04", fill=stencil_col, font=font_lg)
	draw.text((82, 384), "USAF AIRBORNE", fill=(166, 158, 128), font=font_sm)
	draw.text((640, 210), "WS-04", fill=stencil_col, font=font_lg)
	draw.text((606, 256), "WINGSUIT RIG", fill=(162, 154, 124), font=font_sm)
	#crisp stitching dashes along the 6 cell baffles
	for ci in range(1, 6):
		sx = int(ci * (SIZE * 0.5) / 6.0)
		for sy in range(100, SIZE - 60, 14):
			draw.line([(sx - 2, sy), (sx - 2, sy + 6)], fill=(124, 118, 94), width=1)
			draw.line([(sx + 2, sy + 3), (sx + 2, sy + 9)], fill=(124, 118, 94), width=1)

	out_dir.mkdir(parents=True, exist_ok=True)
	img.save(out_dir / "wingsuit_d.png")
	height_to_normal(height, strength=3.4, spec=spec).save(out_dir / "wingsuit_n.png")


def paint_icon(out_dir: Path):
	icon_dir = out_dir / "interface/icons"
	icon_dir.mkdir(parents=True, exist_ok=True)
	source = Path(__file__).resolve().parents[1] / "assets/source/pipboy-icons/wingsuit.svg"
	subprocess.run([
		"convert", "-background", "black", str(source), "-filter", "Lanczos",
		"-resize", "160x160", "-gravity", "center", "-extent", "256x256",
		"-alpha", "copy", "-channel", "RGB", "-evaluate", "set", "100%", "+channel",
		"-strip", "-depth", "8", "PNG32:" + str(icon_dir / "wingsuit.png"),
	], check=True)


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("--output", type=Path, default=Path("assets/work/wingsuit/textures_png"))
	parser.add_argument("--icon-only", action="store_true")
	args = parser.parse_args()
	paint_icon(args.output)
	if args.icon_only:
		return
	paint_sheet(args.output)
	(args.output / "manifest.txt").write_text(
		"wingsuit_d.png|DXT1|diffuse\n"
		"wingsuit_n.png|DXT5|normal\n",
		encoding="utf-8",
	)
	print(f"wrote wingsuit textures and manifest.txt to {args.output}")


if __name__ == "__main__":
	main()
