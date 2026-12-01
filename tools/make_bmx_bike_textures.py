#!/usr/bin/env python3
"""Turn the BMX Bike's five metal/roughness texture sets into FNV diffuse and normal+gloss sheets."""
import io
import subprocess
import zipfile
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'assets/source/bmx-bike/source.zip'
PREPARED = ROOT / 'assets/work/bmx-bike/textures_png'
OUT = ROOT / 'mod/textures/drivables/bmx'
TEXCONV = ROOT.parent / 'concrete-barriers-fnv/tools/vendor/texconv.exe'
#source prefix and shipped edge, the frame and wheels fill the view, the small parts never do
SHEETS = {'base': ('Base', 1024), 'wheels': ('wheels', 1024), 'saddle': ('chair', 512),
	'chain': ('chain', 512), 'pedals': ('pedals', 512)}


def win(path):
	return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()


def sheet(archive, prefix, kind, mode, edge):
	name = f'textures/{prefix}_{kind}.' + ('png' if kind == 'normal' else 'jpeg')
	image = Image.open(io.BytesIO(archive.read(name))).convert(mode)
	return np.asarray(image.resize((edge, edge), Image.Resampling.LANCZOS), dtype=np.float32) / 255


def main():
	PREPARED.mkdir(parents=True, exist_ok=True)
	OUT.mkdir(parents=True, exist_ok=True)
	manifest = []
	with zipfile.ZipFile(SOURCE) as archive:
		for name, (prefix, edge) in SHEETS.items():
			albedo = sheet(archive, prefix, 'albedo', 'RGB', edge)
			occlusion = sheet(archive, prefix, 'AO', 'L', edge)
			metal = sheet(archive, prefix, 'metallic', 'L', edge)
			rough = sheet(archive, prefix, 'roughness', 'L', edge)
			normal = sheet(archive, prefix, 'normal', 'RGB', edge)
			#the source rubber is pure black and its occlusion is baked for an environment-lit viewer
			dark = np.clip(1 - albedo.mean(axis=-1) / 0.25, 0, 1)
			diffuse = (albedo + 0.12 * (dark * dark)[..., None]) * (1 - 0.35 * (1 - occlusion))[..., None] * 1.15
			sheen = 0.08 + 0.45 * (1 - rough) ** 1.5
			gloss = np.clip(sheen * (0.45 + 0.55 * metal) + 0.15 * metal, 0, 1)
			#the source maps are opengl, fnv reads directx
			normal[..., 1] = 1 - normal[..., 1]
			for suffix, pixels, mode, fmt in (('d', diffuse, 'RGB', 'BC1_UNORM'),
					('n', np.concatenate((normal, gloss[..., None]), axis=-1), 'RGBA', 'BC3_UNORM')):
				path = PREPARED / f'bmx_{name}_{suffix}.png'
				Image.fromarray((np.clip(pixels, 0, 1) * 255 + 0.5).astype(np.uint8), mode).save(path)
				subprocess.run([str(TEXCONV), '-nologo', '-y', '-dx9', '-m', '0', '-f', fmt, '-sepalpha',
					'-o', win(OUT), win(path)], check=True, stdout=subprocess.DEVNULL)
				manifest.append(f'{path.name}|{fmt}|{edge}')
	(PREPARED / 'manifest.txt').write_text('\n'.join(manifest) + '\n')
	print(len(manifest), 'sheets ->', OUT.relative_to(ROOT))


if __name__ == '__main__':
	main()
