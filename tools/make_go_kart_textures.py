"""Plain paint, unmarked trim and the source tyre maps."""
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
COLOURS = {'red': (205, 30, 35), 'blue': (25, 90, 215), 'yellow': (250, 205, 20),
           'green': (35, 175, 65), 'orange': (245, 105, 15), 'purple': (140, 55, 200),
           'white': (225, 230, 232), 'black': (24, 27, 31)}


def main():
    from PIL import Image
    out = ROOT / 'assets/work/go_kart/textures_png'; out.mkdir(parents=True, exist_ok=True)
    materials = dict(COLOURS, rubber=(25, 26, 28), metal=(100, 106, 112), engine=(65, 69, 74),
                     lamp=(235, 232, 205), tail=(165, 8, 5))
    manifest = []
    for name, colour in materials.items():
        filename = 'kart_' + name + '_d.png'; Image.new('RGB', (64, 64), colour).save(out / filename)
        manifest.append(filename + '|DXT1|diffuse')
    Image.new('RGBA', (64, 64), (128, 128, 255, 45)).save(out / 'kart_flat_n.png')
    manifest.append('kart_flat_n.png|DXT5|normal')
    source = ROOT / 'assets/source/go-kart/textures'
    for name, source_name, mode, fmt in [('d', 'albedo', 'RGB', 'DXT1'), ('n', 'normal', 'RGBA', 'DXT5')]:
        im = Image.open(source / ('wheels_msh_' + source_name + '.jpg')).convert(mode)
        im.thumbnail((1024, 1024))
        if name == 'n': im.putalpha(25)
        filename = 'kart_wheels_' + name + '.png'; im.save(out / filename)
        manifest.append(filename + '|' + fmt + '|' + ('normal' if name == 'n' else 'diffuse'))
    (out / 'manifest.txt').write_text('\n'.join(manifest) + '\n')


if __name__ == '__main__': main()
