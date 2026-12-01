import argparse
from pathlib import Path

from PIL import Image, ImageChops, ImageEnhance, ImageOps


def resize(image, mode="RGB"):
	return image.convert(mode).resize((1024, 1024), Image.Resampling.LANCZOS)


def directx_normal(image, gloss):
	normal = resize(image)
	r, g, b = normal.split()
	normal = Image.merge("RGB", (r, ImageOps.invert(g), b))
	normal.putalpha(gloss)
	return normal


def wreck_diffuse(image):
	grey = ImageEnhance.Contrast(ImageOps.grayscale(image)).enhance(1.15)
	soot = ImageOps.colorize(grey, black=(8, 7, 6), white=(91, 67, 45))
	return Image.blend(image.convert("RGB"), soot, 0.74)


def constant_gloss(value):
	return Image.new("L", (1024, 1024), value)


def roughness_gloss(path):
	roughness = resize(Image.open(path), "L")
	return ImageEnhance.Contrast(ImageOps.invert(roughness)).enhance(0.85)


def save_material(output, prefix, name, diffuse, normal, gloss, manifest,
		diffuse_format="DXT1", opacity=None):
	diffuse = resize(diffuse)
	if opacity is not None:
		diffuse.putalpha(resize(opacity, "L"))
	diffuse_name = f"{prefix}_{name}_d.png"
	normal_name = f"{prefix}_{name}_n.png"
	hulk_name = f"{prefix}_{name}_hulk_d.png"
	diffuse.save(output / diffuse_name, optimize=True)
	directx_normal(normal, gloss).save(output / normal_name, optimize=True)
	wreck_diffuse(diffuse).save(output / hulk_name, optimize=True)
	manifest.extend((
		f"{diffuse_name}|{diffuse_format}|diffuse",
		f"{normal_name}|DXT5|normal",
		f"{hulk_name}|DXT1|diffuse",
	))


def apocalyptic(source, output):
	textures = source / "textures"
	flat = Image.new("RGB", (1024, 1024), (128, 128, 255))
	manifest = []
	specs = {
		"frame": ("ve_Buggy_A_03_Frame_D.png", "ve_Buggy_A_02_Frame_N.png", 82),
		"base": ("ve_Buggy_A_03_Base_D.png", "ve_Buggy_A_02_Base_N.png", 76),
		"fabric": ("ve_Buggy_A_02_Fabric_D.png", "ve_Buggy_A_02_Fabric_N.png", 24),
		"wheels": ("ve_Buggy_A_03_Wheel_D.png", "ve_Buggy_A_02_Wheel_N.png", 36),
	}
	for name, (diffuse, normal, gloss) in specs.items():
		save_material(output, "buggy", name, Image.open(textures / diffuse),
			Image.open(textures / normal), constant_gloss(gloss), manifest)
	lights = resize(Image.open(textures / "ve_buggy_lights_D.png"))
	emissive = resize(Image.open(textures / "ve_buggy_lights_Emmisive.png"))
	lights = ImageChops.screen(lights, ImageEnhance.Brightness(emissive).enhance(0.55))
	save_material(output, "buggy", "lights", lights, flat, constant_gloss(170), manifest)
	return manifest


def type736(source, output):
	textures = source / "textures"
	manifest = []
	specs = {
		"body": ("Body_Base_Color.png", "Body_Normal_OpenGL.png", "Body_Roughness.png"),
		"chassis": ("Chasis_Base_Color.png", "Chasis_Normal_OpenGL.png", "Chasis_Roughness.png"),
		"interior": ("interior_Base_Color.png", "interior_Normal_OpenGL.png", "interior_Roughness.png"),
	}
	for name, (diffuse, normal, roughness) in specs.items():
		save_material(output, "buggy736", name, Image.open(textures / diffuse),
			Image.open(textures / normal), roughness_gloss(textures / roughness), manifest)
	save_material(output, "buggy736", "glass",
		Image.open(textures / "Glass_Base_Color.png"),
		Image.open(textures / "Glass_Normal_OpenGL.png"),
		roughness_gloss(textures / "Glass_roughnes.png"), manifest,
		diffuse_format="DXT5", opacity=Image.open(textures / "glass_opacity.png"))
	return manifest


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--variant", choices=("apocalyptic", "type736"), required=True)
	parser.add_argument("--source", required=True)
	parser.add_argument("--output", required=True)
	args = parser.parse_args()
	source = Path(args.source)
	output = Path(args.output)
	output.mkdir(parents=True, exist_ok=True)
	manifest = apocalyptic(source, output) if args.variant == "apocalyptic" else type736(source, output)
	(output / "manifest.txt").write_text("\n".join(manifest) + "\n", encoding="utf-8")


if __name__ == "__main__":
	main()
