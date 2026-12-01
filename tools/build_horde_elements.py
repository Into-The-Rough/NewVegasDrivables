"""Author native timed Horde spells and an impostor effect atlas from stock Fallout art."""
import io
import json
import struct
from pathlib import Path

from PIL import Image
from bsa_archive import BSAReader
from build_horde_arena import Source, load_tooling
from export_esp_manifest import subrecords
from make_esp import ROOT, manifest_records, update_metadata, write_atomic

DATA = Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data')


def spells():
    load_tooling(ROOT.parent/'esp-mcp-server')
    source = Source(DATA/'FalloutNV.esm')
    path = ROOT/'tools/esp_manifest.json'
    original = path.read_bytes()
    manifest = json.loads(original)
    records = {r.get('editor_id'): r for r in manifest_records(manifest)}
    next_id = max(int(r['form_id'], 16) for r in records.values()) + 1
    #the manifest allocator also accounts for records embedded in world blobs.
    header = next(s for s in manifest['header']['subrecords'] if s['type'] == 'HEDR')
    next_id = max(next_id, 0x01000000 | struct.unpack('<fII', bytes.fromhex(header['hex']))[2])

    def emit(kind, name, fields):
        nonlocal next_id
        if name in records:
            fid = int(records[name]['form_id'], 16)
        else:
            fid = next_id
            next_id += 1
        raw = b''.join(k.encode()+struct.pack('<H', len(v))+v for k, v in [('EDID', (name+'\0').encode()), *fields])
        record = dict(signature=kind, form_id=f'{fid:08X}', flags='00000000', revision='00000000', version=15,
                      unknown=0, editor_id=name, subrecords=subrecords(raw))
        group = next((g for g in manifest['groups'] if g['signature'] == kind), None)
        if group is None:
            group = dict(signature=kind, header_hex=(kind.encode()+bytes(12)).hex(), records=[])
            manifest['groups'].append(group)
        if name in records:
            group['records'][group['records'].index(records[name])] = record
        else:
            group['records'].append(record)
        return fid

    #LifeDetected's membrane shader; no particle emitter or addon meshes.
    frost = bytearray(source.values(0x146)['DATA'])
    frost[0] = 8
    frost[16:20] = frost[56:60] = bytes((150, 205, 255, 0))
    for offset, value in {20: .2, 24: 0, 28: .4, 32: .35, 60: .2, 64: 0, 68: .4, 72: .7, 84: .35, 88: .8}.items():
        struct.pack_into('<f', frost, offset, value)
    shader = emit('EFSH', 'DrvHordeFrostShader', [('ICON', b'DLC05\\Effects\\DLC05FrostTiling01.dds\0'),
                   ('ICO2', b'\0'), ('DATA', frost)])

    fire = bytearray(source.values(0x5F9B6)['DATA'])
    #addon models clone animated fireball meshes onto the particle nodes
    struct.pack_into('<I', fire, 0xF4, 0)
    pyro_shader = emit('EFSH', 'DrvHordePyroShader', [
        (kind, fire if kind == 'DATA' else value)
        for kind, value in source.fields(0x5F9B6) if kind != 'EDID'
    ])

    for name, donor, flags, shader_id, magnitude, duration, av in [
        ('Cryo', 0x31D7A, 0x416, shader, 80, 8, 21),
        ('Pyro', 0xBD474, 0x414, pyro_shader, 40, 6, 16),
    ]:
        effect = bytearray(source.values(donor)['DATA'])
        #self, detrimental, FX persist; Cryo recovers its AV delta on expiry. Pyro never heals.
        struct.pack_into('<I', effect, 0, flags)
        struct.pack_into('<i', effect, 16, -1)
        struct.pack_into('<I', effect, 32, shader_id)
        effect[40:56] = bytes(16)
        base = emit('MGEF', 'DrvHorde'+name+'Effect', [('FULL', (name+'\0').encode()), ('DESC', b'\0'), ('DATA', effect)])
        emit('SPEL', 'DrvHorde'+name+'Spell', [('FULL', (name+'\0').encode()),
             ('SPIT', struct.pack('<4I', 0, 0, 0, 0x41)), ('EFID', struct.pack('<I', base)),
             ('EFIT', struct.pack('<5I', magnitude, 0, duration, 0, av))])
    update_metadata(manifest)
    if path.read_bytes() != original:
        raise RuntimeError('manifest changed during authoring; retry against current content')
    write_atomic(path, (json.dumps(manifest, indent='\t')+'\n').encode())


def atlas():
    sources = [
        ('Fallout - Textures2.bsa', 'textures/effects/fxflamesmallsub02.dds', 4, 2, (255, 105, 30), 0),
        ('Fallout - Textures.bsa', 'textures/dlc05/effects/dlc05frostparticlessub.dds', 4, 4, (155, 210, 255), 8),
    ]
    atlas = Image.new('RGBA', (256, 512))
    for archive, path, columns, rows, color, first in sources:
        image = Image.open(io.BytesIO(BSAReader(str(DATA/archive)).extract(path))).convert('RGBA')
        width, height = image.width//columns, image.height//rows
        for i in range(columns*rows):
            x, y = i % columns * width, i // columns * height
            alpha = image.getchannel('A').crop((x, y, x+width, y+height)).resize((60, 60), Image.Resampling.LANCZOS)
            cell = Image.new('RGBA', (60, 60), (*color, 0))
            cell.putalpha(alpha)
            at = first+i
            atlas.paste(cell, (at % 4 * 64+2, at // 4 * 64+2))
    destination = ROOT/'mod/textures/drivables/horde'
    atlas.save(destination/'elements.dds')
    Image.new('RGBA', atlas.size, (128, 128, 255, 255)).save(destination/'elements_n.dds')
    layout = ROOT/'tools/horde_elements_layout.json'
    layout.write_text(json.dumps(dict(cell_width_px=64, cell_height_px=64, atlas_width=256, atlas_height=512), indent=2)+'\n')
    from author_ghoul_sprite_batch import main
    output = ROOT/'mod/meshes/drivables/horde/elements.nif'
    main(['--output', str(output), '--layout', str(layout), '--quads', '6000', '--blend',
          '--diffuse', r'textures\drivables\horde\elements.dds', '--normal', r'textures\drivables\horde\elements_n.dds',
          '--root-name', 'DrvHordeElements', '--shape-name', 'HordeElements'])


if __name__ == '__main__':
    spells()
    atlas()
