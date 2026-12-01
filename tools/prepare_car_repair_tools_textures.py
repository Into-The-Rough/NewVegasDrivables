import argparse
from pathlib import Path

from PIL import Image, ImageChops, ImageOps


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument('--source', required=True)
	parser.add_argument('--output', required=True)
	parser.add_argument('--icon', action='store_true')
	args = parser.parse_args()
	source, output = Path(args.source), Path(args.output)
	output.mkdir(parents=True, exist_ok=True)
	if args.icon:
		image = Image.open(source).convert('RGBA')
		alpha = ImageChops.multiply(ImageOps.autocontrast(image.convert('L'), cutoff=1), image.getchannel('A'))
		alpha = alpha.crop(alpha.getbbox())
		alpha.thumbnail((112, 112), Image.Resampling.LANCZOS)
		canvas = Image.new('L', (128, 128), 0)
		canvas.paste(alpha, ((128-alpha.width)//2, (128-alpha.height)//2))
		icon = Image.new('RGBA', canvas.size, (255, 255, 255, 0))
		icon.putalpha(canvas)
		icon.save(output / 'car_repair_tools.png')
		return
	for name in ('toolbox', 'metal', 'latch'):
		size = 1024 if name == 'toolbox' else 512
		def read(kind, ext='jpg', mode='RGB'):
			return Image.open(source / f'{name}_{kind}.{ext}').convert(mode).resize((size, size), Image.Resampling.LANCZOS)
		diffuse = read('albedo')
		#fold light occlusion into diffuse; fnv has no separate pbr occlusion input
		ao = Image.blend(Image.new('RGB', diffuse.size, 'white'), read('AO'), 0.35)
		ImageChops.multiply(diffuse, ao).save(output / f'car_repair_tools_{name}_d.png')
		normal = read('normal', 'png')
		gloss = ImageOps.invert(read('roughness', mode='L')).point(lambda v: int(v * 0.65))
		normal.putalpha(gloss)
		normal.save(output / f'car_repair_tools_{name}_n.png')


if __name__ == '__main__':
	main()
