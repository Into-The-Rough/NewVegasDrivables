"""Build collision-free race pickup and held-fuse models from vanilla dynamite."""
import io
import json
import struct
from pathlib import Path

from bsa_archive import BSAReader
from make_esp import update_metadata, build_esp
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
DATA = Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data')
OUT = ROOT / 'mod/meshes/drivables/race'


def model(archive, path):
    data = N.Data()
    data.read(io.BytesIO(archive.extract(path)))
    for block in list(data.get_global_iterator()):
        if isinstance(block, N.NiAVObject):
            block.collision_object = None
    return data


def main():
    archive = BSAReader(DATA / 'Fallout - Meshes.bsa')
    OUT.mkdir(parents=True, exist_ok=True)
    pickup = model(archive, r'meshes\weapons\1handgrenadethrow\dynamite.nif')
    root = pickup.roots[0]
    children = [c for c in root.children if isinstance(c, N.NiTriBasedGeom)]
    assert len(children) == 1 and children[0].name == b'Dynamite:0'
    root.num_children = 3 * len(children)
    root.children.update_size()
    for i in range(3):
        for j, child in enumerate(children):
            copy = type(child)()
            copy.deepcopy(child)
            copy.translation.x += (i - 1) * 7
            root.children[i * len(children) + j] = copy
    root.scale = 2.2
    for block in pickup.get_global_iterator():
        if isinstance(block, N.NiObjectNET):
            block.controller = None
        if isinstance(block, N.NiMaterialProperty):
            block.emissive_color.r = .28
            block.emissive_color.g = .13
            block.emissive_color.b = .025
            block.emit_multi = 2
    lit = model(archive, r'meshes\weapons\1handgrenadethrow\dynamitethrown.nif')
    for name, data in [('dynamite_pickup', pickup), ('dynamite_lit', lit)]:
        blocks = set(data.get_global_iterator())
        for block in blocks:
            if isinstance(block, N.NiPSysEmitter):
                assert block.emitter_object in blocks
        with (OUT / (name + '.nif')).open('wb') as stream:
            data.write(stream)
        assert not any(isinstance(b, N.bhkCollisionObject) for b in data.get_global_iterator())
    path = ROOT / 'tools/esp_manifest.json'
    manifest = json.loads(path.read_text())
    group = next(g for g in manifest['groups'] if g['signature'] == 'STAT')
    for low, name in [(0xC18, 'dynamite_pickup'), (0xC19, 'dynamite_lit')]:
        record = dict(signature='STAT', form_id=f'{0x01000000 | low:08X}', flags='00000000',
                      revision='00000000', version=15, unknown=0, subrecords=[
                          dict(type='EDID', text='DrvRace' + name.title().replace('_', '') + '\0'),
                          dict(type='OBND', hex=struct.pack('<6h', -24, -40, -12, 24, 40, 12).hex()),
                          dict(type='MODL', text='drivables\\race\\' + name + '.nif\0')])
        old = next((r for r in group['records'] if r['form_id'] == record['form_id']), None)
        if old:
            assert old['subrecords'][0] == record['subrecords'][0], 'form id collision'
            group['records'].remove(old)
        group['records'].append(record)
    update_metadata(manifest)
    path.write_text(json.dumps(manifest, indent='\t') + '\n')
    (ROOT / 'dist/New Vegas Drivables.esm').write_bytes(build_esp(manifest))
    print('race dynamite pickup and lit-hand models built; STAT 01000C18 / 01000C19')


if __name__ == '__main__':
    main()
