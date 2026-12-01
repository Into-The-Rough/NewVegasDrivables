"""Convert the M8A1 trailer's Unreal PBR sheets to FNV diffuse and normal/gloss maps."""
from pathlib import Path
import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'assets/work/m8a1_trailer'
SOURCE = WORK / 'export'
OUT = WORK / 'textures_png'
SIZE = 2048


def main():
	OUT.mkdir(parents=True, exist_ok=True)
	albedo = Image.open(SOURCE / 'T_M8A1_Trailer_BC.tga').convert('RGB').resize((SIZE, SIZE), Image.LANCZOS)
	aorm = np.asarray(Image.open(SOURCE / 'T_M8A1_Trailer_AORM.tga').convert('RGB').resize((SIZE, SIZE), Image.LANCZOS)).astype(float) / 255
	ao, rough, metal = aorm[..., 0], aorm[..., 1], aorm[..., 2]
	colour = np.asarray(albedo).astype(float) / 255
	#half-strength ambient occlusion, fnv has no ao term of its own
	colour *= (0.5 + 0.5 * ao)[..., None]
	Image.fromarray((colour.clip(0, 1) * 255).astype('uint8')).save(OUT / 'trailer_m8a1_d.png')
	normal = Image.open(SOURCE / 'T_M8A1Trailer_N.png').convert('RGB').resize((SIZE, SIZE), Image.LANCZOS)
	#unreal normals are already directx (green down), the alpha carries gloss
	gloss = (1 - rough) * (0.55 + 0.45 * metal) * 0.85
	normal = normal.convert('RGBA')
	normal.putalpha(Image.fromarray((gloss.clip(0, 1) * 255).astype('uint8')))
	normal.save(OUT / 'trailer_m8a1_n.png')
	(OUT / 'manifest.txt').write_text('trailer_m8a1_d.png|BC1_UNORM|diffuse\ntrailer_m8a1_n.png|BC3_UNORM|normal\n')
	print('ao mean %.2f rough mean %.2f metal mean %.2f gloss mean %.2f' % (ao.mean(), rough.mean(), metal.mean(), gloss.mean()))


if __name__ == '__main__':
	main()
