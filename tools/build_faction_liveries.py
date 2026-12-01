"""Package alternate vehicle meshes without changing their original models or rigs."""
import argparse
from collections import Counter
import io
import json
import math
from pathlib import Path
import struct
import subprocess

from build_vertibird_onebody import load, find
from build_vehicle_onebody import copy_vertex_data, new_shape
from build_alien_craft import own_property
from bsa_archive import BSAReader
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'assets/work/faction-liveries'
TEXTURES = ROOT / 'mod/textures/drivables/faction_liveries'
TEXCONV = Path('/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe')
MODELS = {
    'trailer': ('trailer_m8a1/trailer_m8a1.nif', 'trailer_m8a1/trailer_m8a1_ncr.nif'),
    'vertibird': ('vertibird/vertibird_onebody.nif', 'vertibird/vertibird_brotherhood.nif'),
}


def windows(path):
    return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()


def mesh_path(relative):
    return ROOT / 'mod/meshes/drivables' / relative


def write(data):
    stream = io.BytesIO()
    data.write(stream)
    return stream.getvalue()


def block_bytes(block):
    data = N.Data(version=0x14020007, user_version=11, user_version_2=34)
    data.roots = [block]
    return write(data)


def dds(stem, normal=False):
    if normal:
        subprocess.run(['convert', str(WORK / (stem + '_n.png')),
                        str(WORK / (stem + '_g.png')), '-alpha', 'off', '-compose',
                        'CopyOpacity', '-composite', str(WORK / (stem + '_normal.png'))], check=True)
        source = WORK / (stem + '_normal.png')
    else:
        source = WORK / (stem + '_d.png')
    TEXTURES.mkdir(parents=True, exist_ok=True)
    subprocess.run([str(TEXCONV), '-nologo', '-y', '-dx9', '-m', '0',
                    '-f', 'BC3_UNORM' if normal else 'BC1_UNORM',
                    *([] if normal else ['-srgb']),
                    '-o', windows(TEXTURES), windows(source)], check=True)


def repaint_shape(root, spec, stem):
    source = find(root, spec['source'])
    assert source and not source.skin_instance and not source.controller
    parent = next(b for b in root.tree() if isinstance(b, N.NiNode) and source in b.children)
    data = copy_vertex_data(source.data, spec['vertices'], spec['triangles'])
    for uv, value in zip(data.uv_sets[0], spec['uvs']):
        uv.u, uv.v = value
    painted = new_shape(source, source.name.decode() + '_Livery', data)
    painted.set_transform(source.get_transform())
    for index, prop in enumerate(source.properties):
        painted.properties[index] = own_property(prop)
        if isinstance(painted.properties[index], N.BSShaderPPLightingProperty):
            shader = painted.properties[index]
            shader.texture_set.textures[0] = f'textures\\drivables\\faction_liveries\\{stem}_d.dds'.encode()
            shader.texture_set.textures[1] = f'textures\\drivables\\faction_liveries\\{stem}_normal.dds'.encode()
    painted.update_tangent_space()
    removed = set(spec['faces'])
    remaining = [t for i, t in enumerate(source.data.get_triangles()) if i not in removed]
    if remaining:
        source.data.set_triangles(remaining)
        parent.add_child(painted)
    else:
        painted.name = source.name
        for index, child in enumerate(parent.children):
            if child is source:
                parent.children[index] = painted
                break


def package(vehicle):
    original, alternate = MODELS[vehicle]
    data = load(mesh_path(original))
    assert not find(data.roots[0], 'VertibirdBay'), 'the repaint indexes the donor hull, it runs before the bay is cut'
    if vehicle == 'trailer':
        stems = ('trailer_ncr',)
    else:
        stems = ('vertibird_bos_0', 'vertibird_bos_1')
        for letter in ('a', 'b'):
            dds('vertibird_bos_' + letter)
        for block in data.get_global_iterator():
            if isinstance(block, N.BSShaderTextureSet):
                for letter in ('a', 'b'):
                    if block.textures[0].lower() == f'textures\\vehicles\\vertibird{letter}.dds'.encode():
                        block.textures[0] = f'textures\\drivables\\faction_liveries\\vertibird_bos_{letter}_d.dds'.encode()
    for stem in stems:
        dds(stem)
        dds(stem, True)
        repaint_shape(data.roots[0], json.loads((WORK / (stem + '.json')).read_text()), stem)
    mesh_path(alternate).write_bytes(write(data))
    validate(vehicle)


def shape_triangles(root):
    triangles = Counter()
    for shape in root.tree():
        if not isinstance(shape, (N.NiTriShape, N.NiTriStrips)) or not shape.data:
            continue
        matrix = shape.get_transform(root)
        vertices = [(v * matrix).as_list() for v in shape.data.vertices]
        for triangle in shape.data.get_triangles():
            points = tuple(tuple(round(c, 4) for c in vertices[i]) for i in triangle)
            triangles[min(points[i:] + points[:i] for i in range(3))] += 1
    return triangles


def rig(root):
    return [(b.name, b.flags, b.get_transform().as_list()) for b in root.tree() if isinstance(b, N.NiNode)]


def validate(vehicle):
    original, alternate = (load(mesh_path(p)) for p in MODELS[vehicle])
    a, b = original.roots[0], alternate.roots[0]
    assert rig(a) == rig(b), vehicle + ': rig transforms changed'
    assert block_bytes(a.collision_object.body) == block_bytes(b.collision_object.body), vehicle + ': collision changed'
    assert shape_triangles(a) == shape_triangles(b), vehicle + ': surface or winding changed'
    types = (N.NiControllerSequence, N.NiControllerManager, N.NiTransformController,
             N.NiTransformData, N.NiTextKeyExtraData)
    for kind in types:
        before = [x for x in original.get_global_iterator() if isinstance(x, kind)]
        after = [x for x in alternate.get_global_iterator() if isinstance(x, kind)]
        assert len(before) == len(after), (vehicle, kind.__name__)
        if kind in (N.NiTransformData, N.NiTextKeyExtraData):
            assert sorted(block_bytes(x) for x in before) == sorted(block_bytes(x) for x in after)
    for shape in b.tree():
        if isinstance(shape, (N.NiTriShape, N.NiTriStrips)) and shape.data and shape.data.uv_sets:
            assert all(0 <= i < shape.data.num_vertices for t in shape.data.get_triangles() for i in t)
            assert all(math.isfinite(x) for v in shape.data.vertices for x in v.as_list())
            assert all(math.isfinite(x) for uv in shape.data.uv_sets[0] for x in (uv.u, uv.v))
            shader = next((p for p in shape.properties if isinstance(p, N.BSShaderPPLightingProperty)), None)
            if shader and b'faction_liveries' in shader.texture_set.textures[0]:
                assert all(math.isfinite(x) for v in shape.data.normals for x in v.as_list())
                for path in list(shader.texture_set.textures)[:2]:
                    if b'faction_liveries' not in path:
                        continue
                    header = (ROOT / 'mod' / path.decode().replace('\\', '/')).read_bytes()[:128]
                    assert header[:4] == b'DDS ' and header[84:88] in (b'DXT1', b'DXT5')
                    height, width = struct.unpack_from('<II', header, 12)
                    assert struct.unpack_from('<I', header, 28)[0] == max(width, height).bit_length()
    print(vehicle + ': geometry/winding, rig, collision and animation data preserved')


def export(vehicle, final=False):
    data = load(mesh_path(MODELS[vehicle][int(final)]))
    root = data.roots[0]
    archives = [BSAReader(Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data') / name)
                for name in ('Fallout - Textures.bsa', 'Fallout - Textures2.bsa')]
    geometry = []
    converted = set()
    for shape in root.tree():
        if not isinstance(shape, N.NiGeometry) or not shape.data or not shape.data.uv_sets:
            continue
        shader = next((p for p in shape.properties if isinstance(p, N.BSShaderPPLightingProperty)), None)
        if not shader:
            continue
        matrix = shape.get_transform(root)
        textures = []
        for path in list(shader.texture_set.textures)[:2]:
            if not path:
                textures.append(None)
                continue
            path = path.decode().replace('\\', '/').lower()
            target = WORK / path.replace('/', '_')
            png = target.with_name(target.name + '.png')
            textures.append(png.name)
            if path in converted:
                continue
            loose = ROOT / 'mod' / path
            blob = loose.read_bytes() if loose.exists() else next((a.extract(path) for a in archives if a.has_file(path)), None)
            assert blob is not None, path
            target.write_bytes(blob)
            subprocess.run(['convert', str(target), '-delete', '1--1', str(png)], check=True, capture_output=True)
            converted.add(path)
        geometry.append(dict(name=shape.name.decode(),
            vertices=[(v * matrix).as_list() for v in shape.data.vertices],
            normals=[(n * matrix.get_matrix_33()).as_list() for n in shape.data.normals],
            triangles=list(shape.data.get_triangles()),
            uvs=[[v.u, v.v] for v in shape.data.uv_sets[0]], textures=textures, flags=int(shape.flags),
            alpha_blend=any(isinstance(p, N.NiAlphaProperty) and p.flags & 1 for p in shape.properties),
            opacity=next((p.alpha for p in shape.properties if isinstance(p, N.NiMaterialProperty)), 1)))
    (WORK / (vehicle + ('-final' if final else '') + '.json')).write_text(json.dumps(geometry))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('vehicle', choices=tuple(MODELS))
    parser.add_argument('--export', action='store_true')
    parser.add_argument('--final', action='store_true')
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    WORK.mkdir(parents=True, exist_ok=True)
    if args.export:
        export(args.vehicle, args.final)
    elif args.check:
        validate(args.vehicle)
    else:
        package(args.vehicle)


if __name__ == '__main__':
    main()
