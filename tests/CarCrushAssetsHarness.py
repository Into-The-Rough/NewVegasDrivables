"""Validate deployed-format assets against the winning source scene and topology."""
from pathlib import Path
import hashlib
import json
import struct
import sys
import numpy as np

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / 'tools'))
from bsa_archive import BSAReader
from pyffi.formats.nif import NifFormat as N
import io
import argparse

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--wrecks', action='store_true')
parser.add_argument('--models', nargs='+', help='validate selected model paths and their sidecars')
args = parser.parse_args()
selected_models = {model.lower().replace('/', '\\') for model in args.models} if args.models else None

folder = root / 'mod/meshes/drivables/effects/carcrush'
archive = BSAReader('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Meshes.bsa')
manifest = json.loads((folder / 'manifest.json').read_text())
from build_car_crush_assets import bake, fleet_models
def model_path(entry):
    name = entry['model'].lower().replace('/', '\\')
    return name if name.endswith('.nif') else f'meshes\\vehicles\\{name}.nif'


sources = {model_path(entry): entry for entry in manifest}
models = set(sources)
assert len(models) == len(manifest) == len(list(folder.glob('*.ccrush')))
if selected_models is not None:
    assert selected_models <= models
else:
    #a model over the runtime part limit cannot be baked, the baker refuses it rather than truncate
    for model in [m for m in fleet_models() if m.lower() not in models]:
        try:
            bake(archive, model, [root / 'mod'], True)
        except SystemExit as error:
            assert 'exceed kMaxParts' in str(error), (model, error)
            continue
        raise AssertionError(f'{model} bakes but has no crush asset')
wrecks = {model.lower() for model in fleet_models(True)} if args.wrecks else None
vertices = bodies = shapes = checked = 0
for asset in sorted(folder.glob('*.ccrush')):
    raw = asset.read_bytes()
    magic, version, count, model, digest = struct.unpack_from('<4sII128s32s', raw)
    assert magic == b'CCRS' and version == 2 and 0 < count <= 128
    model = model.split(b'\0')[0].decode()
    if selected_models is not None and model not in selected_models:
        continue
    entry = sources[model]
    assert entry['sha256'] == digest.hex(), asset
    if wrecks is not None and entry['model'].lower() not in wrecks:
        continue
    checked += 1
    if model.startswith('meshes\\drivables\\'):
        path = root / 'mod' / model.replace('\\', '/')
        assert path == root / entry['source'], asset
        source = path.read_bytes()
    else:
        source = archive.extract(model) if entry['source'] == 'archive' else Path(entry['source']).read_bytes()
    assert hashlib.sha256(source).digest() == digest, asset
    nif = N.Data()
    nif.read(io.BytesIO(source))
    def node_at(depth, path):
        assert depth <= 16
        node = nif.roots[0]
        for index in path[:depth]:
            node = node.children[index]
        return node
    offset = 172
    paths = set()
    for part in range(count):
        name, nv, nt, ns, flags, colours, x, y, z, radius, points = struct.unpack_from('<64sHHHHB3x4fI', raw, offset)
        offset += 96
        depth, *path = struct.unpack_from('<I16H', raw, offset)
        offset += 36
        assert tuple(path[:depth]) not in paths
        paths.add(tuple(path[:depth]))
        node = node_at(depth, path)
        assert node.name == name.split(b'\0')[0] and not node.skin_instance and not node.controller
        data = node.data
        assert nv == data.num_vertices and nt == data.num_triangles
        positions = np.frombuffer(raw, '<f4', nv*3, offset).reshape(nv, 3)
        assert np.isfinite(positions).all()
        assert np.array_equal(positions, np.asarray([p.as_list() for p in data.vertices], dtype='<f4'))
        offset += nv*(12 + (36 if flags & 0x1000 else 12) + (16 if colours else 0) + 8)
        lengths = np.frombuffer(raw, '<u2', ns, offset)
        offset += ns*2
        indices = np.frombuffer(raw, '<u2', points, offset)
        offset += points*2
        assert indices.max() < nv
        if ns:
            assert np.array_equal(lengths, list(data.strip_lengths))
            expected = np.concatenate([np.asarray(list(p), dtype='<u2') for p in data.points])
        else:
            assert points == 3*nt
            expected = np.asarray(list(data.get_triangles()), dtype='<u2').reshape(-1)
        assert np.array_equal(indices, expected)
        vertices += nv
        shapes += 1
    assert offset == len(raw)
    raw = asset.with_suffix('.ccollision').read_bytes()
    magic, version, count, key, sha = struct.unpack_from('<4sII128s32s', raw)
    assert magic == b'CCOL' and version == 1 and sha == digest and key.split(b'\0')[0].decode() == model
    offset = 172
    assert 0 < count <= 64
    for body in range(count):
        values = struct.unpack_from('<I16HIII', raw, offset)
        depth, path, nv, nt, ns = values[0], values[1:17], *values[17:]
        offset += 48
        assert node_at(depth, path).collision_object.body is not None
        assert 4 <= nv <= 8192 and 0 < nt <= 16384 and 0 < ns <= 128, asset
        positions = np.frombuffer(raw, '<f4', nv*3, offset).reshape(nv, 3)
        assert np.isfinite(positions).all()
        offset += nv*12
        triangles = np.frombuffer(raw, '<u2', nt*4, offset).reshape(nt, 4)
        offset += nt*8
        assert triangles[:, :3].max() < nv and not triangles[:, 3].any()
        subs = np.frombuffer(raw, '<u4', ns*3, offset).reshape(ns, 3)
        offset += ns*12
        assert subs[:, 1].sum() == nv
        start = 0
        for size in subs[:, 1]:
            selected = np.all((triangles[:, :3] >= start) & (triangles[:, :3] < start+size), axis=1)
            assert selected.any()
            start += size
        bodies += 1
    assert offset == len(raw)
if selected_models is not None:
    assert checked == len(selected_models if wrecks is None else selected_models & wrecks)
print(f'PASS: {checked} source digests, {shapes} scene paths, {vertices} vertices, {bodies} collision bodies')
