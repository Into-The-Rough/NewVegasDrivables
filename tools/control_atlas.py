"""Apply the shared control atlas without changing geometry or material flags."""

import hashlib
import json
from functools import lru_cache
from pathlib import Path
import struct

from pyffi.formats.nif import NifFormat as N

LAYOUT = Path(__file__).with_name('control_atlas_layout.json')
SLOTS = {0: 'd', 1: 'n', 5: 'm'}
TEXTURE_ROOT = 'textures\\drivables\\shared_controls\\'


def uv_hash(data):
    return hashlib.sha256(b''.join(struct.pack('<ff', v.u, v.v)
                                 for v in data.uv_sets[0])).hexdigest()


def topology_hash(data):
    return hashlib.sha256(b''.join(struct.pack('<HHH', *t)
                                 for t in data.get_triangles())).hexdigest()


@lru_cache(maxsize=1)
def layout():
    return json.loads(LAYOUT.read_text())


def remap(shape):
    name = shape.name.decode()
    key = next((name[len(prefix):] for prefix in ('Corvega', 'Truck')
                if name.startswith(prefix)), None)
    if key not in ('Dashboard', 'Instruments', 'Steering'):
        return False
    plan = layout()
    spec = plan['shapes'][key]
    data = shape.data
    assert data.num_uv_sets == 1 and data.num_vertices == spec['vertices'], name
    assert topology_hash(data) == spec['topology_sha256'], name
    shader, = [p for p in shape.properties if isinstance(p, N.BSShaderPPLightingProperty)]
    textures = shader.texture_set.textures
    source = {slot: f'textures\\drivables\\highwayman_{spec["atlas"]}_{suffix}.dds'.encode()
              for slot, suffix in SLOTS.items()}
    target = {slot: (TEXTURE_ROOT+f'controls_{suffix}.dds').encode()
              for slot, suffix in SLOTS.items()}
    if all(textures[slot] == path for slot, path in target.items()):
        assert uv_hash(data) == spec['packed_uv_sha256'], name
        return False
    assert all(textures[slot].replace(b'\\\\', b'\\') == path
               for slot, path in source.items()), name
    assert uv_hash(data) == spec['source_uv_sha256'], name
    for island in spec['islands']:
        sx, sy, _, _ = island['source']
        x, y = island['target']
        for index in island['indices']:
            uv = data.uv_sets[0][index]
            uv.u = (uv.u*plan['source_size']+x-sx)/plan['size']
            uv.v = (uv.v*plan['source_size']+y-sy)/plan['size']
    assert uv_hash(data) == spec['packed_uv_sha256'], name
    for slot, path in target.items():
        textures[slot] = path
    return True
