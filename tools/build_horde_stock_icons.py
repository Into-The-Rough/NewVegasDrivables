"""Extract stock Fallout UI drawings unchanged for the local Horde preview."""
import argparse
import hashlib
import io
import json
from pathlib import Path

from PIL import Image, ImageOps
from bsa_archive import BSAReader

ROOT = Path(__file__).resolve().parents[1]
DATA = Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data')
OUT = ROOT/'docs/horde-pickups/stock'
SOURCES = {
    'repair': ('item_repair_kit', 'NVRepairKit', '00140A68'),
    'boost': ('item_turbo', 'NVTurbo', '00120D81'),
    'wipeout': ('items_fatman_round', 'AmmoFatMans', '00020799'),
    'mini-nuke-alternate': ('items_mini_nuke', None, None),
    'cryo': ('textures/dlc05/interface/icons/weapons_cryogrenade.dds', None, None),
    'pyro': ('textures/interface/icons/pipboyimages/perks/perk_pyromaniac.dds', None, None),
}


def game_textures():
    destination = ROOT/'mod/textures/interface/drivables/horde'
    destination.mkdir(parents=True, exist_ok=True)
    for name, source in [('repair', 'repair'), ('boost', 'boost'), ('wipeout', 'mini-nuke-alternate'), ('cryo', 'cryo'), ('pyro', 'pyro')]:
        with Image.open(OUT/(source+'.png')) as image:
            alpha = image.getchannel('A')
            left, top, right, bottom = alpha.getbbox()
            alpha = alpha.point(lambda value: min(255, round(value*1.8)))
            alpha = alpha.crop((left-4, top-4, right+4, bottom+4))
            alpha = ImageOps.pad(alpha, (256, 256), method=Image.Resampling.LANCZOS, color=0)
            texture = Image.new('RGBA', (256, 256), (255, 255, 255, 0))
            texture.putalpha(alpha)
            texture.save(destination/(name+'.dds'))
            with Image.open(destination/(name+'.dds')) as saved:
                assert saved.mode == 'RGBA' and saved.size == (256, 256)
                assert saved.tobytes() == texture.tobytes()
                assert saved.getchannel('A').getextrema() == (0, 255)
                assert saved.getpixel((0, 0))[3] == 0
    print('prepared five white RGBA masks; render tint supplies usage colours')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--game', action='store_true', help='also prepare the approved Horde textures')
    args = parser.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    archive = BSAReader(str(DATA/'Fallout - Textures2.bsa'))
    sources = []
    for name, (filename, edid, form) in SOURCES.items():
        source = filename if '/' in filename else 'textures/interface/icons/pipboyimages/items/'+filename+'.dds'
        source_archive = BSAReader(str(DATA/'Fallout - Textures.bsa')) if name == 'cryo' else archive
        data = source_archive.extract(source)
        if data is None:
            raise FileNotFoundError(source)
        image = Image.open(io.BytesIO(data))
        image.save(OUT/(name+'.png'))
        sources.append({
            'preview': name+'.png', 'archive': Path(source_archive.filepath).name,
            'source': source, 'item_edid': edid, 'item_form_id': form,
            'dds_sha256': hashlib.sha256(data).hexdigest(),
            'size': image.size, 'alpha_bounds': image.getchannel('A').getbbox(),
            'conversion': 'DDS decoded to PNG; no drawing, recolouring, resizing or pixel edits.',
        })
    (OUT/'sources.json').write_text(json.dumps(sources, indent=2)+'\n')
    print(json.dumps({x['preview']: x['alpha_bounds'] for x in sources}))
    if args.game:
        game_textures()


if __name__ == '__main__':
    main()
