import argparse

from PIL import Image, ImageChops, ImageEnhance


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--albedo", required=True)
	parser.add_argument("--ao", required=True)
	parser.add_argument("--normal", required=True)
	parser.add_argument("--roughness", required=True)
	parser.add_argument("--diffuse", required=True)
	parser.add_argument("--normal-gloss", required=True)
	args = parser.parse_args()
	size = (1024, 1024)
	base = Image.open(args.albedo).convert("RGB").resize(size, Image.Resampling.LANCZOS)
	ao = Image.open(args.ao).convert("L").resize(size, Image.Resampling.LANCZOS)
	normal = Image.open(args.normal).convert("RGB").resize(size, Image.Resampling.LANCZOS)
	roughness = Image.open(args.roughness).convert("L").resize(size, Image.Resampling.LANCZOS)
	softened_ao = ImageEnhance.Contrast(ao).enhance(0.45)
	diffuse = ImageChops.multiply(base, Image.merge("RGB", (softened_ao,) * 3))
	diffuse.save(args.diffuse, optimize=True)
	normal.putalpha(ImageChops.invert(roughness))
	normal.save(args.normal_gloss, optimize=True)


if __name__ == "__main__":
	main()
