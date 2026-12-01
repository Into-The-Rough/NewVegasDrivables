import argparse
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont
from scipy import ndimage

sys.path.insert(0, str(Path(__file__).resolve().parent))
from dae_mesh import read_dae


SIZE = 1024
SCALE = 17.0
LABEL_DENSITY = 24.0
BODY, SIDE, HANDLE, CAP = 1, 2, 3, 4

PAINT = np.array((246, 208, 18), np.float32)
STROKE = np.array((30, 37, 46), np.float32)
PANEL = np.array((21, 21, 23), np.float32)
STEEL = np.array((52, 49, 45), np.float32)
RUST = np.array((92, 56, 27), np.float32)
GRIME = np.array((34, 28, 20), np.float32)
BRASS = np.array((201, 158, 58), np.float32)
CHALK = np.array((226, 224, 214), np.float32)
ORANGE = np.array((236, 112, 22), np.float32)


def parse_args():
	parser = argparse.ArgumentParser()
	parser.add_argument("--dae", required=True)
	parser.add_argument("--albedo", required=True)
	parser.add_argument("--normal", required=True)
	parser.add_argument("--font", required=True)
	parser.add_argument("--diffuse-out", required=True)
	parser.add_argument("--normal-out", required=True)
	return parser.parse_args()


def load_triangles(path):
	positions, faces, _, corner_uvs = read_dae(path)
	vertices = np.array([(x * SCALE, -z * SCALE, (y + 1.0) * SCALE) for x, y, z in positions])
	triangles = []
	corner = 0
	for face in faces:
		points = vertices[list(face)]
		uvs = np.array(corner_uvs[corner:corner + len(face)])
		corner += len(face)
		normal = np.zeros(3)
		for index in range(len(points)):
			a, b = points[index], points[(index + 1) % len(points)]
			normal += np.cross(a, b)
		normal /= max(np.linalg.norm(normal), 1e-9)
		for index in range(1, len(face) - 1):
			fan = [0, index, index + 1]
			triangles.append((points[fan], uvs[fan], normal))
	return triangles


def classify(points, uvs, normal):
	u, v = uvs.mean(0)
	if 0.55 <= u <= 0.84 and 0.57 <= v <= 0.82:
		return HANDLE
	if 0.33 <= u <= 0.72 and 0.48 <= v <= 0.57:
		return CAP
	if abs(normal[0]) > 0.9 and abs(points[:, 0].mean()) > 10.4:
		return SIDE
	return BODY


def rasterize(triangles):
	position = np.zeros((SIZE, SIZE, 3), np.float32)
	normal = np.zeros((SIZE, SIZE, 3), np.float32)
	part = np.zeros((SIZE, SIZE), np.uint8)
	for points, uvs, face_normal in triangles:
		pixels = np.stack((uvs[:, 0] * SIZE - 0.5, (1.0 - uvs[:, 1]) * SIZE - 0.5), 1)
		x0, y0 = np.floor(pixels.min(0)).astype(int)
		x1, y1 = np.ceil(pixels.max(0)).astype(int)
		x0, y0 = max(x0, 0), max(y0, 0)
		x1, y1 = min(x1, SIZE - 1), min(y1, SIZE - 1)
		if x1 < x0 or y1 < y0:
			continue
		ys, xs = np.mgrid[y0:y1 + 1, x0:x1 + 1]
		a, b, c = pixels
		den = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1])
		if abs(den) < 1e-9:
			continue
		w0 = ((b[1] - c[1]) * (xs - c[0]) + (c[0] - b[0]) * (ys - c[1])) / den
		w1 = ((c[1] - a[1]) * (xs - c[0]) + (a[0] - c[0]) * (ys - c[1])) / den
		w2 = 1.0 - w0 - w1
		inside = (w0 >= -1e-4) & (w1 >= -1e-4) & (w2 >= -1e-4)
		if not inside.any():
			continue
		weights = np.stack((w0[inside], w1[inside], w2[inside]), 1)
		position[ys[inside], xs[inside]] = weights @ points
		normal[ys[inside], xs[inside]] = face_normal
		part[ys[inside], xs[inside]] = classify(points, uvs, face_normal)
	return position, normal, part


def value_noise(points, frequency, seed, octaves=4):
	rng = np.random.default_rng(seed)
	lattice = rng.random((64, 64, 64), np.float32)
	total = np.zeros(len(points), np.float32)
	amplitude, norm = 1.0, 0.0
	for octave in range(octaves):
		p = points * frequency * (2 ** octave) + octave * 17.31
		base = np.floor(p).astype(np.int64)
		f = p - base
		f = f * f * (3.0 - 2.0 * f)
		value = np.zeros(len(points), np.float32)
		for corner in range(8):
			offset = np.array(((corner >> 0) & 1, (corner >> 1) & 1, (corner >> 2) & 1))
			index = (base + offset) % 64
			weight = np.prod(np.where(offset, f, 1.0 - f), 1)
			value += weight * lattice[index[:, 0], index[:, 1], index[:, 2]]
		total += amplitude * value
		norm += amplitude
		amplitude *= 0.5
	return total / norm


def smoothstep(edge0, edge1, value):
	t = np.clip((value - edge0) / (edge1 - edge0), 0.0, 1.0)
	return t * t * (3.0 - 2.0 * t)


def mix(a, b, t):
	return a + (b - a) * t[..., None]


def chalk_text(draw, origin, text, font_big, font_small, fill):
	x, y = origin
	for word_index, word in enumerate(text.split()):
		if word_index:
			x += font_small.getlength(" ")
		draw.text((x, y), word[0], font=font_big, fill=fill, anchor="ls")
		x += font_big.getlength(word[0])
		draw.text((x, y), word[1:].upper(), font=font_small, fill=fill, anchor="ls")
		x += font_small.getlength(word[1:].upper())


def draw_emblem(radius):
	size = int(radius * 2 + 8)
	image = Image.new("RGBA", (size, size), (0, 0, 0, 0))
	draw = ImageDraw.Draw(image)
	c = size / 2
	outer = (c - radius, c - radius, c + radius, c + radius)
	white, orange, black = (tuple(int(v) for v in color) + (255,) for color in (CHALK, ORANGE, PANEL))
	ring = max(2, int(radius * 0.12))
	draw.ellipse(outer, fill=white)
	face = radius - ring
	inner = (c - face, c - face, c + face, c + face)
	for index in range(5):
		draw.pieslice(inner, index * 36, index * 36 + 36, fill=orange if index % 2 == 0 else black)
	dome = radius * 0.5
	draw.pieslice((c - dome, c - dome, c + dome, c + dome), 180, 360, fill=black)
	draw.line((c - face, c, c + face, c), fill=black, width=max(2, int(radius * 0.08)))
	return image


def render_label(width_units, height_units, font_path, seed):
	width = int(round(width_units * LABEL_DENSITY))
	height = int(round(height_units * LABEL_DENSITY))
	label = Image.new("RGBA", (width, height), (0, 0, 0, 0))
	radius = width * 0.3
	emblem = draw_emblem(radius)
	label.alpha_composite(emblem, (int(width * 0.5 - emblem.width / 2), int(width * 0.16)))

	top = int(width * 0.86)
	length = height - top - int(width * 0.12)
	white = tuple(int(v) for v in CHALK) + (255,)
	fit = 1.0
	for _ in range(8):
		small = ImageFont.truetype(font_path, int(width * 0.17 * fit))
		big = ImageFont.truetype(font_path, int(width * 0.23 * fit))
		toxic = ImageFont.truetype(font_path, int(width * 0.38 * fit))
		words = "Reactor Coolant".split()
		coolant = sum(big.getlength(w[0]) + small.getlength(w[1:].upper()) for w in words) + small.getlength(" ")
		needed = max(coolant, toxic.getlength("TOXIC")) + width * 0.1
		if needed <= length:
			break
		fit *= length / needed
	strip = Image.new("RGBA", (length, width), (0, 0, 0, 0))
	draw = ImageDraw.Draw(strip)
	chalk_text(draw, (int(width * 0.06), int(width * 0.32)), "Reactor Coolant", big, small, white)
	draw.text((int(width * 0.06 + (length - width * 0.12 - toxic.getlength("TOXIC")) * 0.35), int(width * 0.8)), "TOXIC", font=toxic, fill=white, anchor="ls")
	label.alpha_composite(strip.transpose(Image.Transpose.ROTATE_270), (0, top))

	alpha = np.asarray(label.getchannel("A"), np.float32) / 255.0
	rng = np.random.default_rng(seed)
	grain = ndimage.gaussian_filter(rng.random(alpha.shape).astype(np.float32), 1.1)
	grain = (grain - grain.min()) / (grain.max() - grain.min())
	alpha *= smoothstep(0.3, 0.55, grain)
	rgb = np.asarray(label.convert("RGB"), np.float32)
	return rgb, alpha


def sample(image, rows, cols):
	coords = np.stack((rows, cols))
	if image.ndim == 2:
		return ndimage.map_coordinates(image, coords, order=1, mode="nearest")
	return np.stack([ndimage.map_coordinates(image[..., i], coords, order=1, mode="nearest") for i in range(image.shape[2])], -1)


def paint_sides(color, alpha_out, position, part, font_path):
	for sign, seed in ((1.0, 11), (-1.0, 12)):
		mask = (part == SIDE) & (np.sign(position[..., 0]) == sign)
		if not mask.any():
			continue
		y, z = position[mask, 1], position[mask, 2]
		y0, y1, z0, z1 = y.min(), y.max(), z.min(), z.max()
		rgb, alpha = render_label(y1 - y0, z1 - z0, font_path, seed)
		across = (y - y0) if sign > 0 else (y1 - y)
		rows = (z1 - z) * LABEL_DENSITY
		cols = across * LABEL_DENSITY
		alpha_out[mask] = sample(alpha, rows, cols)
		color[mask] = sample(rgb, rows, cols)


def main():
	args = parse_args()
	triangles = load_triangles(args.dae)
	position, normal, part = rasterize(triangles)
	covered = part > 0

	albedo = np.asarray(Image.open(args.albedo).convert("RGB").resize((SIZE, SIZE), Image.Resampling.LANCZOS), np.float32)
	luma = albedo @ np.array((0.299, 0.587, 0.114), np.float32)
	detail = luma / np.maximum(ndimage.gaussian_filter(luma, 24), 1.0)
	rust_source = smoothstep(0.78, 0.45, detail)

	tangent = Image.open(args.normal).convert("RGB").resize((SIZE, SIZE), Image.Resampling.LANCZOS)
	tangent = np.asarray(tangent, np.float32) / 127.5 - 1.0
	relief = np.hypot(tangent[..., 0], tangent[..., 1])
	edge_distance = ndimage.distance_transform_edt(covered)

	points = position[covered]
	n_fine = value_noise(points, 0.9, 1)
	n_mid = value_noise(points, 0.28, 2)
	n_wear = value_noise(points, 0.55, 3, 5)
	n_grime = value_noise(points, 0.2, 4)
	n_brush = value_noise(points * np.array((1.0, 1.0, 0.35)), 1.6, 5, 3)

	cpart = part[covered]
	z = points[:, 2]
	body_like = (cpart == BODY) | (cpart == SIDE)
	face_y = np.abs(normal[covered][:, 1]) > 0.9

	paint = PAINT * (0.9 + 0.2 * n_mid)[:, None]
	paint *= np.clip(detail[covered], 0.82, 1.12)[:, None]

	ridges = np.zeros((SIZE, SIZE), np.float32)
	big_faces = covered & (np.abs(normal[..., 1]) > 0.9) & (edge_distance > 14)
	big_faces &= (position[..., 2] > 1.5) & (position[..., 2] < 29.0) & (np.abs(position[..., 0]) < 11.0)
	smooth_relief = ndimage.gaussian_filter(relief, 3.0)
	ridges[big_faces] = smoothstep(0.35, 0.6, smooth_relief[big_faces])
	ridges = ndimage.grey_dilation(ridges, size=(11, 11))
	ridges = ndimage.gaussian_filter(ridges, 4.0)
	stroke = smoothstep(0.2, 0.45, ridges[covered] + 0.35 * (n_brush - 0.5)) * face_y
	stroke_color = mix(STROKE[None], STROKE * 2.1, smoothstep(0.55, 0.85, n_brush))
	color = mix(paint, stroke_color, stroke)

	panel = PANEL * (0.8 + 0.5 * n_mid)[:, None]
	panel = mix(panel, PANEL * 2.4, smoothstep(0.72, 0.9, n_fine) * 0.6)
	color[cpart == SIDE] = panel[cpart == SIDE]

	label_rgb = np.zeros((SIZE, SIZE, 3), np.float32)
	label_alpha = np.zeros((SIZE, SIZE), np.float32)
	paint_sides(label_rgb, label_alpha, position, part, args.font)
	color = mix(color, label_rgb[covered], label_alpha[covered])

	brass = BRASS * (0.62 + 0.5 * n_mid + 0.18 * n_fine)[:, None]
	color[cpart == HANDLE] = brass[cpart == HANDLE]
	cap = PANEL * (0.9 + 0.6 * n_fine)[:, None]
	color[cpart == CAP] = cap[cpart == CAP]

	wear_band = 7.0 + 12.0 * n_wear
	wear = smoothstep(wear_band, wear_band * 0.35, edge_distance[covered]) * smoothstep(0.42, 0.6, n_wear)
	wear += smoothstep(0.76, 0.84, n_wear) * 0.9
	wear = np.clip(wear, 0.0, 1.0) * body_like
	metal = mix(STEEL[None] * (0.8 + 0.4 * n_fine)[:, None], RUST[None], smoothstep(0.45, 0.75, n_grime))
	color = mix(color, metal, wear)

	rust = rust_source[covered] * smoothstep(0.5, 0.8, n_grime) * 0.65 * body_like
	color = mix(color, RUST * (0.7 + 0.5 * n_fine)[:, None], rust)

	cavity = smoothstep(0.1, 0.4, ndimage.gaussian_filter(relief, 2.0)[covered]) * 0.35
	grime = np.clip(smoothstep(4.5, 0.0, z) * (0.6 + 0.6 * n_grime) + cavity, 0.0, 0.92)
	grime += smoothstep(3.5, 1.0, edge_distance[covered]) * 0.5
	color = mix(color, GRIME * (0.8 + 0.4 * n_fine)[:, None], np.clip(grime, 0.0, 0.95))

	gloss = np.full(len(points), 0.34, np.float32)
	gloss[cpart == SIDE] = 0.24
	gloss[cpart == HANDLE] = 0.72
	gloss[cpart == CAP] = 0.3
	gloss = gloss * (1.0 - 0.5 * stroke)
	gloss = gloss + (0.55 - gloss) * wear
	gloss *= 1.0 - 0.85 * np.clip(rust + grime, 0.0, 1.0)
	gloss *= 0.8 + 0.4 * n_fine

	out_color = np.zeros((SIZE, SIZE, 3), np.float32)
	out_gloss = np.zeros((SIZE, SIZE), np.float32)
	out_color[covered] = color
	out_gloss[covered] = gloss
	_, nearest = ndimage.distance_transform_edt(~covered, return_indices=True)
	out_color = out_color[nearest[0], nearest[1]]
	out_gloss = out_gloss[nearest[0], nearest[1]]

	diffuse = Image.fromarray(np.clip(out_color, 0, 255).astype(np.uint8), "RGB")
	diffuse.save(args.diffuse_out, optimize=True)
	normal_image = Image.open(args.normal).convert("RGB").resize((SIZE, SIZE), Image.Resampling.LANCZOS)
	normal_image.putalpha(Image.fromarray(np.clip(out_gloss * 255, 0, 255).astype(np.uint8), "L"))
	normal_image.save(args.normal_out, optimize=True)
	print(f"coolant can textures: {int(covered.sum())} painted texels -> {args.diffuse_out}")


if __name__ == "__main__":
	main()
