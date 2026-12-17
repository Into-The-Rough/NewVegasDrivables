"""Native-density glass atlas mapping shared by the asset builder and checks."""

import json
from pathlib import Path

from control_atlas import uv_hash, topology_hash
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
AUTHORING = ROOT/'assets/source/highwayman-glass'
LAYOUT = Path(__file__).with_name('highwayman_glass_layout.json')
#the driven car's panes come from build_highwayman_panes
MODELS = ('highwayman.nif', 'highwayman_hulk.nif')
PREFIX = b'textures\\drivables\\'


def remap(shape, plan):
    name = shape.name.decode()
    if name not in plan['shapes']:
        return False
    spec = plan['shapes'][name]
    data = shape.data
    assert data.num_uv_sets == 1 and data.num_vertices == spec['vertices'], name
    assert topology_hash(data) == spec['topology_sha256'], name
    shader, = [p for p in shape.properties if isinstance(p, N.BSShaderPPLightingProperty)]
    textures = shader.texture_set.textures
    hulk = b'_hulk_' in textures[0]
    source = {0: PREFIX+(b'highwayman_2_hulk_d.dds' if hulk else b'highwayman_2_d.dds'),
              1: PREFIX+b'highwayman_2_n.dds'}
    target = {0: PREFIX+(b'highwayman_glass_hulk_d.dds' if hulk else b'highwayman_glass_d.dds'),
              1: PREFIX+b'highwayman_glass_n.dds'}
    if textures[5]:
        source[5] = PREFIX+b'highwayman_2_m.dds'
        target[5] = PREFIX+b'highwayman_glass_m.dds'
    if all(textures[slot] == value for slot, value in target.items()):
        assert uv_hash(data) == spec['packed_uv_sha256'], name
        return False
    assert all(textures[slot] == value for slot, value in source.items()), name
    assert uv_hash(data) == spec['source_uv_sha256'], name
    for rect in spec['islands']:
        sx, sy, _, _ = rect['source']
        x, y = rect['target']
        for index in rect['indices']:
            uv = data.uv_sets[0][index]
            uv.u = (uv.u*4096+x-sx)/512
            uv.v = (uv.v*4096+y-sy)/512
    assert uv_hash(data) == spec['packed_uv_sha256'], name
    for slot, value in target.items():
        textures[slot] = value
    return True


def layout():
    return json.loads(LAYOUT.read_text())
