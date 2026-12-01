"""Package faction atlases while preserving the canopy's geometry and wind systems."""
import argparse
import io
from pathlib import Path
import subprocess

from build_vertibird_wash import N, read

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'assets/source/parachute-liveries'
MESHES = ROOT / 'mod/meshes/drivables/parachute'
TEXTURES = ROOT / 'mod/textures/drivables/parachute'
TEXCONV = Path('/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe')
FACTIONS = ('ncr', 'legion', 'brotherhood')
BASE_TEXTURE = b'textures\\drivables\\parachute_d.dds'


def windows(path):
    return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()


def write(data):
    stream = io.BytesIO()
    data.write(stream)
    return stream.getvalue()


def replace_texture(data, path):
    changed = 0
    for block in data.get_global_iterator():
        if isinstance(block, N.BSShaderTextureSet) and block.textures[0].lower() == BASE_TEXTURE:
            block.textures[0] = path
            changed += 1
    if changed != 1:
        raise ValueError(f'expected one canopy texture, found {changed}')


def validate():
    import struct
    from build_parachute_wind import validate as validate_wind

    original = write(read((MESHES / 'parachute.nif').read_bytes()))
    for faction in FACTIONS:
        path = f'textures\\drivables\\parachute\\{faction}.dds'.encode()
        data = read((MESHES / f'parachute_{faction}.nif').read_bytes())
        validate_wind(data)
        textures = [b for b in data.get_global_iterator()
                    if isinstance(b, N.BSShaderTextureSet) and b.textures[0] == path]
        assert len(textures) == 1, faction
        textures[0].textures[0] = BASE_TEXTURE
        assert write(data) == original, f'{faction}: non-texture model change'
        header = (TEXTURES / f'{faction}.dds').read_bytes()[:128]
        assert header[:4] == b'DDS ' and header[84:88] == b'DXT1', faction
        assert struct.unpack_from('<II', header, 12) == (1024, 2048), faction
        assert struct.unpack_from('<I', header, 28)[0] == 12, faction
    print('three faction canopies: geometry, UVs, wind, texture paths and mipmaps passed')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    if not args.check:
        TEXTURES.mkdir(parents=True, exist_ok=True)
        for faction in FACTIONS:
            subprocess.run([str(TEXCONV), '-nologo', '-y', '-dx9', '-m', '0',
                            '-f', 'BC1_UNORM', '-w', '2048', '-h', '1024',
                            '-o', windows(TEXTURES), windows(SOURCE / f'{faction}.png')],
                           check=True)
            data = read((MESHES / 'parachute.nif').read_bytes())
            replace_texture(data, f'textures\\drivables\\parachute\\{faction}.dds'.encode())
            (MESHES / f'parachute_{faction}.nif').write_bytes(write(data))
    validate()


if __name__ == '__main__':
    main()
