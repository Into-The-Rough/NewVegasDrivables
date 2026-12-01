import argparse
from pathlib import Path
from PIL import Image, ImageOps, ImageEnhance
from make_corvega_textures import wreck_diffuse

SETS = {'tyres': 'T_Tire', 'lights': 'T_Lights', 'underbody': 'T_Underbody',
        'interior': 'T_Inside', 'exterior': 'T_Outside', 'trunk': 'T_Trunk'}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    manifest = []
    for key, prefix in SETS.items():
        def texture(*suffixes):
            for suffix in suffixes:
                hits = list(args.source.glob(prefix + '_' + suffix + '.*'))
                if hits:
                    return Image.open(hits[0])
            raise ValueError((prefix, suffixes))
        colour = texture('Base_Color', 'albedo').convert('RGB')
        normal = texture('Normal_DirectX', 'normal').convert('RGB')
        if not list(args.source.glob(prefix + '_Normal_DirectX.*')):
            red, green, blue = normal.split()
            normal = Image.merge('RGB', (red, ImageOps.invert(green), blue))
        gloss = ImageOps.invert(texture('Roughness', 'roughness').convert('L'))
        gloss = gloss.point(lambda p: int(p * .65))
        normal.putalpha(gloss)
        wreck = wreck_diffuse(colour)
        if key == 'lights':
            opacity = texture('opacity').convert('L')
            colour.putalpha(opacity)
            wreck.putalpha(opacity)
        for suffix, image, compression, usage in (
            ('d', colour, 'DXT5' if key == 'lights' else 'DXT1', 'diffuse'),
            ('n', normal, 'DXT5', 'normal'),
            ('hulk_d', wreck, 'DXT5' if key == 'lights' else 'DXT1', 'diffuse')):
            name = f'interceptor_{key}_{suffix}.png'
            image.save(args.output / name)
            manifest.append(f'{name}|{compression}|{usage}')
    (args.output / 'manifest.txt').write_text('\n'.join(manifest) + '\n')


if __name__ == '__main__':
    main()
