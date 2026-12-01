#!/usr/bin/env python3
"""Turn the Tandem Bicycle's metal/roughness atlas into one FNV diffuse and one normal+gloss sheet."""
import io
import subprocess
import zipfile
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'assets/source/tandem-bicycle/source.zip'
PREPARED = ROOT / 'assets/work/tandem-bicycle/textures_png'
OUT = ROOT / 'mod/textures/drivables/tandem'
TEXCONV = ROOT.parent / 'concrete-barriers-fnv/tools/vendor/texconv.exe'
PREFIX = 'textures/tandem_bicycle_low_cycle_'
#the frame fills the view, its normal detail never does
DIFFUSE_EDGE, NORMAL_EDGE = 2048, 1024


def win(path):
	return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()


def sheet(archive, kind, mode, edge):
	image = Image.open(io.BytesIO(archive.read(PREFIX + kind + '.png'))).convert(mode)
	return np.asarray(image.resize((edge, edge), Image.Resampling.LANCZOS), dtype=np.float32) / 255


def main():
	PREPARED.mkdir(parents=True, exist_ok=True)
	OUT.mkdir(parents=True, exist_ok=True)
	manifest = []
	with zipfile.ZipFile(SOURCE) as archive:
		albedo = sheet(archive, 'BaseColor', 'RGB', DIFFUSE_EDGE)
		metal_d = sheet(archive, 'Metallic', 'L', DIFFUSE_EDGE)
		metal = sheet(archive, 'Metallic', 'L', NORMAL_EDGE)
		rough = sheet(archive, 'Roughness', 'L', NORMAL_EDGE)
		normal = sheet(archive, 'Normal', 'RGB', NORMAL_EDGE)
	#chrome is white in the metal workflow, with no reflection to darken it the game draws it as paint
	diffuse = albedo * (1 - 0.4 * metal_d)[..., None]
	#a dull road bicycle, the source is lacquered to a showroom shine
	gloss = np.clip(0.04 + 0.22 * (1 - rough) ** 1.5 * (0.4 + 0.6 * metal), 0, 1)
	#the source maps are opengl, fnv reads directx
	normal[..., 1] = 1 - normal[..., 1]
	for suffix, pixels, mode, fmt, edge in (('d', diffuse, 'RGB', 'BC1_UNORM', DIFFUSE_EDGE),
			('n', np.concatenate((normal, gloss[..., None]), axis=-1), 'RGBA', 'BC3_UNORM', NORMAL_EDGE)):
		path = PREPARED / f'tandem_{suffix}.png'
		Image.fromarray((np.clip(pixels, 0, 1) * 255 + 0.5).astype(np.uint8), mode).save(path)
		subprocess.run([str(TEXCONV), '-nologo', '-y', '-dx9', '-m', '0', '-f', fmt, '-sepalpha',
			'-o', win(OUT), win(path)], check=True, stdout=subprocess.DEVNULL)
		manifest.append(f'{path.name}|{fmt}|{edge}')
	(PREPARED / 'manifest.txt').write_text('\n'.join(manifest) + '\n')
	print(len(manifest), 'sheets ->', OUT.relative_to(ROOT))


if __name__ == '__main__':
	main()
