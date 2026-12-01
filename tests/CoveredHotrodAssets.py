"""Validate the exported FNV render, collision, textures and independent reveal overlay."""
import math
import struct
import time
from pathlib import Path

import numpy as np
from PIL import Image

if not hasattr(time, 'clock'):
    time.clock = time.perf_counter
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
data = N.Data()
with (ROOT / 'mod/meshes/drivables/clutter/covered_hotrod.nif').open('rb') as stream:
    data.read(stream)
assert (data.version, data.user_version, data.user_version_2) == (0x14020007, 11, 34)
assert len(data.roots) == 1 and isinstance(data.roots[0], N.BSFadeNode)
blocks = list(data.roots[0].get_global_iterator())
shapes = [b for b in blocks if isinstance(b, N.NiTriShape)]
assert len(shapes) == 1 and shapes[0].data.num_triangles == 374
mesh = shapes[0].data
vertices = np.array([[v.x, v.y, v.z] for v in mesh.vertices])
normals = np.array([[v.x, v.y, v.z] for v in mesh.normals])
assert np.isfinite(vertices).all() and np.isfinite(normals).all()
assert np.allclose(vertices.min(0), [-135, -90, -8], atol=.001)
assert np.allclose(vertices.max(0), [135, 90, 112], atol=.001)
assert np.allclose(np.linalg.norm(normals, axis=1), 1, atol=.002)
triangles = np.array(list(mesh.get_triangles()))
edges1 = vertices[triangles[:, 1]] - vertices[triangles[:, 0]]
edges2 = vertices[triangles[:, 2]] - vertices[triangles[:, 0]]
face_normals = np.cross(edges1, edges2)
assert (np.linalg.norm(face_normals, axis=1) > .001).all()
assert (np.sum(face_normals * normals[triangles].mean(1), axis=1) > 0).all()
assert mesh.has_vertex_colors and len(mesh.vertex_colors) == len(vertices)
for color in mesh.vertex_colors:
    assert np.allclose([color.r, color.g, color.b, color.a], [.65, .65, .65, 1])
shaders = [b for b in blocks if isinstance(b, N.BSShaderPPLightingProperty)]
assert len(shaders) == 1 and shaders[0].shader_flags_2.sf_2_vertex_colors
assert not shaders[0].shader_flags.sf_specular
assert not shaders[0].shader_flags.sf_environment_mapping and shaders[0].environment_map_scale == 0
materials = [b for b in blocks if isinstance(b, N.NiMaterialProperty)]
assert len(materials) == 1 and materials[0].glossiness == 1
assert all(getattr(materials[0].specular_color, channel) == 0 for channel in 'rgb')
assert not any(isinstance(b, N.NiAlphaProperty) for b in blocks)
textures = shaders[0].texture_set.textures
for name, fourcc in ((textures[0], b'DXT1'), (textures[1], b'DXT5')):
    path = ROOT / 'mod' / name.decode().replace('\\', '/')
    assert path.is_file() and path.parent.name == 'clutter'
    header = path.read_bytes()[:128]
    assert header[:4] == b'DDS ' and header[84:88] == fourcc
    assert struct.unpack_from('<II', header, 12) == (1024, 1024)
    assert struct.unpack_from('<I', header, 28)[0] == 11
    if fourcc == b'DXT5':
        assert Image.open(path).getchannel('A').getextrema() == (0, 0), 'normal alpha must not restore shine'
bodies = [b for b in blocks if isinstance(b, N.bhkRigidBody)]
assert len(bodies) == 1
body = bodies[0]
assert body.motion_system == 7 and body.quality_type == 1
assert body.mass == 0 and isinstance(body.shape, N.bhkMoppBvTreeShape)
assert body.shape.shape.data.num_triangles <= 300 and body.shape.mopp_data_size > 0
xml = (ROOT / 'mod/menus/prefabs/Drivables/DrivablesCoveredHotrod.xml').read_text()
assert '<image name="vehHotrodRevealSCR">' in xml and '<alpha>0</alpha>' in xml
assert 'interface\\faders\\black.dds' in xml
assert (ROOT / 'mod/uio/public/DrivablesCoveredHotrod.txt').read_text().splitlines() == [
    'Drivables\\DrivablesCoveredHotrod.xml::hudmainmenu', 'true']
print('covered Hotrod: FNV NIF, outward winding, canvas tint, fixed collision, mipmapped DDS and reveal overlay passed')
