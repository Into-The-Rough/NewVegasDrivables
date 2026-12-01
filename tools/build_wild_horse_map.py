"""Build the offline herd picker from the game's chart and exterior markers."""
import argparse
import base64
import io
import json
import struct
import sys
from pathlib import Path

from bsa_archive import BSAReader
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
GAME = Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data')
TEMPLATE = ROOT / 'tools/wild_horse_map'


def build(game):
    sys.path.insert(0, '/mnt/d/plugins/dialogue-editor')
    from esp_parser import PluginFile
    plugin = PluginFile(str(game / 'FalloutNV.esm'))
    _, subs = plugin.read_record(0xDA726)
    world = {s.type: s.data for s in subs}
    _, _, west, north, east, south = struct.unpack('<IIhhhh', world['MNAM'])
    assert struct.unpack('<3f', world['ONAM']) == (1, 0, 0)
    texture = 'textures\\' + world['ICON'].rstrip(b'\0').decode('ascii')
    archive = BSAReader(game / 'Fallout - Textures2.bsa')
    image_bytes = archive.extract(texture)
    if image_bytes is None:
        raise ValueError(f'Map texture missing: {texture}')
    png = io.BytesIO()
    Image.open(io.BytesIO(image_bytes)).save(png, format='PNG', optimize=True)
    cells = plugin.worldspace_cells[0xDA726]
    children = {fid for cell in cells for fid in plugin.cell_children[cell]}
    landmarks = []
    for fid in sorted(children):
        record = plugin.records[fid]
        if record.type != 'REFR' or not record.full_name or record.flags & 0x20:
            continue
        _, subs = plugin.read_record(fid)
        fields = {s.type: s.data for s in subs}
        if 'XMRK' not in fields or 'TNAM' not in fields or 'DATA' not in fields:
            continue
        x, y, z, *_ = struct.unpack('<6f', fields['DATA'])
        landmarks.append({'name': record.full_name, 'id': f'{fid:08X}',
                          'x': round(x, 2), 'y': round(y, 2), 'z': round(z, 2)})
    data = {'world': 'WastelandNV', 'worldID': '000DA726',
            'bounds': {'west': west * 4096, 'north': (north + 1) * 4096,
                       'east': (east + 1) * 4096, 'south': south * 4096},
            'border': 0.1015625, 'area': 0.796875, 'landmarks': landmarks}
    page = (TEMPLATE / 'page.html').read_text()
    page = page.replace('%%STYLE%%', (TEMPLATE / 'style.css').read_text())
    page = page.replace('%%SCRIPT%%', (TEMPLATE / 'map.js').read_text())
    page = page.replace('%%DATA%%', json.dumps(data, ensure_ascii=True).replace('<', '\\u003c'))
    page = page.replace('%%MAP%%', base64.b64encode(png.getvalue()).decode('ascii'))
    output = ROOT / 'docs/WILD_HORSE_MAP.html'
    output.write_text(page)
    print(f'{output}: {len(landmarks)} landmarks; {output.stat().st_size:,} bytes')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--game-data', type=Path, default=GAME)
    build(parser.parse_args().game_data)
