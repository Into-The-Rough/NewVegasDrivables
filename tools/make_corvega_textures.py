import argparse
from pathlib import Path

from PIL import Image, ImageEnhance, ImageOps


def resize(image, mode):
	return image.convert(mode).resize((1024, 1024), Image.Resampling.LANCZOS)


def wreck_diffuse(image):
	grey = ImageEnhance.Contrast(ImageOps.grayscale(image)).enhance(1.16)
	soot = ImageOps.colorize(grey, black=(7, 7, 6), white=(86, 65, 45))
	return Image.blend(image.convert("RGB"), soot, 0.74)


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--source", required=True)
	parser.add_argument("--output", required=True)
	args = parser.parse_args()
	source = Path(args.source)
	output = Path(args.output)
	output.mkdir(parents=True, exist_ok=True)

	diffuse_source = Image.open(source / "Material _3_Base_Color.png")
	diffuse = resize(diffuse_source, "RGB")
	opacity = resize(diffuse_source.getchannel("A"), "L")
	normal = resize(Image.open(source / "Material _3_Normal_DirectX.png"), "RGB")
	roughness = resize(Image.open(source / "Material _3_Roughness.png"), "L")
	gloss = ImageEnhance.Contrast(ImageOps.invert(roughness)).enhance(0.85)
	normal.putalpha(gloss)

	body_diffuse = output / "corvega_body_d.png"
	body_normal = output / "corvega_body_n.png"
	body_hulk = output / "corvega_body_hulk_d.png"
	glass_diffuse = output / "corvega_glass_d.png"
	glass_normal = output / "corvega_glass_n.png"
	glass_hulk = output / "corvega_glass_hulk_d.png"
	diffuse.save(body_diffuse, optimize=True)
	normal.save(body_normal, optimize=True)
	wreck_diffuse(diffuse).save(body_hulk, optimize=True)
	glass = diffuse.copy()
	glass.putalpha(opacity)
	glass.save(glass_diffuse, optimize=True)
	normal.save(glass_normal, optimize=True)
	wreck_diffuse(diffuse).save(glass_hulk, optimize=True)

	manifest = (
		"corvega_body_d.png|DXT1|diffuse",
		"corvega_body_n.png|DXT5|normal",
		"corvega_body_hulk_d.png|DXT1|diffuse",
		"corvega_glass_d.png|DXT5|diffuse",
		"corvega_glass_n.png|DXT5|normal",
		"corvega_glass_hulk_d.png|DXT1|diffuse",
	)
	(output / "manifest.txt").write_text("\n".join(manifest) + "\n", encoding="utf-8")


if __name__ == "__main__":
	main()
