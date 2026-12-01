"""Package the fitted net and a fixed covered-tank discovery shell for FNV."""
import hashlib
import json
import struct
import time
import sys
from pathlib import Path

import numpy as np
from PIL import Image

if not hasattr(time, 'clock'):
    time.clock = time.perf_counter
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'assets/work/tank-camouflage'
MESH = ROOT / 'mod/meshes/drivables/clutter'
PERSHING = '--pershing' in sys.argv
if PERSHING:
    WORK = ROOT / 'assets/work/pershing-camouflage'
BUILD = ROOT / 'build' / ('pershing-camouflage' if PERSHING else 'tank-camouflage')
TANK = 'pershing/pershing_hulk.nif' if PERSHING else 'fo4-tank/fo4_tank_hulk.nif'
ALPHA_TEST_NO_BLEND = 4844
DRAW_BOTH_FNV = 19840


def load(path):
    data = N.Data()
    with path.open('rb') as stream:
        data.read(stream)
    return data


def save(data, path):
    with path.open('wb') as stream:
        data.write(stream)


def net_materials(data):
    for block in data.get_global_iterator():
        if isinstance(block, N.BSShaderTextureSet):
            for i, texture in enumerate(block.textures):
                name = texture.decode().replace('\\', '/').split('/')[-1]
                if name:
                    block.textures[i] = ('textures\\drivables\\clutter\\' + name).encode()
        elif isinstance(block, N.BSShaderPPLightingProperty):
            block.shader_flags.sf_specular = False
            block.shader_flags.sf_environment_mapping = False
            block.environment_map_scale = 0
        elif isinstance(block, N.NiMaterialProperty):
            #fnv can still light material specular colour with the shader bit off
            block.specular_color.r = block.specular_color.g = block.specular_color.b = 0
            block.glossiness = 1
    net = next(s for s in data.get_global_iterator() if getattr(s, 'name', b'') == b'CamouflageNet')
    alpha = N.NiAlphaProperty()
    alpha.flags = ALPHA_TEST_NO_BLEND
    alpha.threshold = 128
    stencil = N.NiStencilProperty()
    #niftools' fallout two-sided material export contract
    stencil.flags = DRAW_BOTH_FNV
    net.add_property(alpha)
    net.add_property(stencil)


def covered_tank(net):
    data = load(ROOT / 'mod/meshes/drivables' / TANK)
    root = data.roots[0]
    root.name = b'DrvCoveredPershing' if PERSHING else b'DrvCoveredCommonwealthTank'
    root.controller = None
    root.collision_object.flags = 1
    body = root.collision_object.body
    #keep the tank's fitted compound shape and transform, using the static prop policy
    static = load(MESH / 'covered_hotrod.nif').roots[0].collision_object.body
    for field in ('motion_system', 'deactivator_type', 'solver_deactivation', 'quality_type',
            'mass', 'max_linear_velocity', 'max_angular_velocity', 'penetration_depth'):
        setattr(body, field, getattr(static, field))
    body.havok_col_filter.layer = static.havok_col_filter.layer
    body.havok_col_filter_copy.layer = static.havok_col_filter_copy.layer
    for vector in (body.linear_velocity, body.angular_velocity, body.center):
        vector.x = vector.y = vector.z = vector.w = 0
    for row in range(1, 4):
        for col in range(1, 4):
            setattr(body.inertia, f'm_{row}{col}', 0)
    for block in data.get_global_iterator():
        if isinstance(block, N.BSXFlags):
            block.integer_data = 2
        elif isinstance(block, N.NiTriBasedGeom) and PERSHING:
            for normal in block.data.normals:
                normal.normalize()
        elif isinstance(block, N.BSShaderTextureSet):
            block.textures[0] = block.textures[0].replace(b'_hulk_d.dds', b'_d.dds')
    for child in net.roots[0].children:
        root.add_child(child)
    return data


def validate(path, covered):
    data = load(path)
    assert (data.version, data.user_version, data.user_version_2) == (0x14020007, 11, 34)
    assert len(data.roots) == 1 and isinstance(data.roots[0], N.BSFadeNode)
    root = data.roots[0]
    blocks = list(data.get_global_iterator())
    assert not any(isinstance(b, N.NiTimeController) for b in blocks)
    shapes = [b for b in blocks if isinstance(b, N.NiTriBasedGeom)]
    donor = load(ROOT / 'mod/meshes/drivables' / TANK)
    donor_shapes = sum(isinstance(b, N.NiTriBasedGeom) for b in donor.get_global_iterator())
    assert len(shapes) == (donor_shapes + 2 if covered else 2)
    total = 0
    for shape in shapes:
        assert shape.skin_instance is None
        assert shape.scale > 0 and not shape.flags & 1
        vertices = np.array([v.as_tuple() for v in shape.data.vertices])
        triangles = np.array(shape.data.get_triangles())
        normals = np.array([v.as_tuple() for v in shape.data.normals])
        assert np.isfinite(vertices).all() and np.isfinite(normals).all()
        assert triangles.min() >= 0 and triangles.max() < len(vertices)
        assert len(shape.data.uv_sets) == 1
        assert np.all(np.abs(np.linalg.norm(normals, axis=1) - 1) < .02)
        total += len(triangles)
        if shape.name.startswith(b'Camouflage'):
            cross = np.cross(vertices[triangles[:, 1]] - vertices[triangles[:, 0]],
                vertices[triangles[:, 2]] - vertices[triangles[:, 0]])
            assert np.min(np.linalg.norm(cross, axis=1)) > 1e-7
            assert np.min(np.einsum('ij,ij->i', cross, normals[triangles].mean(axis=1))) > 0
            material = next(p for p in shape.properties if isinstance(p, N.NiMaterialProperty))
            assert (material.specular_color.r, material.specular_color.g, material.specular_color.b) == (0, 0, 0)
    net = next(s for s in shapes if s.name == b'CamouflageNet')
    alpha = next(p for p in net.properties if isinstance(p, N.NiAlphaProperty))
    stencil = next(p for p in net.properties if isinstance(p, N.NiStencilProperty))
    assert (alpha.flags, alpha.threshold, stencil.flags) == (ALPHA_TEST_NO_BLEND, 128, DRAW_BOTH_FNV)
    paths = set()
    for block in blocks:
        if isinstance(block, N.BSShaderTextureSet):
            for texture in block.textures:
                if texture:
                    texture = texture.decode().replace('\\', '/')
                    assert texture.startswith('textures/') and ':' not in texture
                    assert (ROOT / 'mod' / texture).is_file(), texture
                    paths.add(texture)
    if covered:
        body = root.collision_object.body
        assert (body.motion_system, body.quality_type, body.mass, body.havok_col_filter.layer) == (7, 1, 0, 1)
        assert (body.deactivator_type, body.solver_deactivation) == (1, 1)
        donor = load(ROOT / 'mod/meshes/drivables' / TANK)
        assert body.shape.get_hash() == donor.roots[0].collision_object.body.shape.get_hash()
        assert body.translation.as_tuple() == donor.roots[0].collision_object.body.translation.as_tuple()
        assert [b.integer_data for b in blocks if isinstance(b, N.BSXFlags)] == [2]
    else:
        assert root.collision_object is None
    return {'file': str(path.relative_to(ROOT)), 'triangles': total,
        'meshes': len(shapes), 'textures': sorted(paths),
        'sha256': hashlib.sha256(path.read_bytes()).hexdigest()}


def main():
    data = load(BUILD / 'tank_camouflage_raw.nif')
    net_materials(data)
    net_path = MESH / ('pershing_camouflage_net.nif' if PERSHING else 'tank_camouflage_net.nif')
    cover_path = MESH / ('covered_pershing.nif' if PERSHING else 'covered_commonwealth_tank.nif')
    save(data, net_path)
    save(covered_tank(data), cover_path)
    assets = [validate(net_path, False), validate(cover_path, True)]
    texture_reports = []
    for suffix in ('d', 'n'):
        path = ROOT / f'mod/textures/drivables/clutter/tank_camouflage_{suffix}.dds'
        raw = path.read_bytes()
        assert raw[:4] == b'DDS ' and raw[84:88] == b'DXT5'
        height, width = struct.unpack_from('<II', raw, 12)
        mips = struct.unpack_from('<I', raw, 28)[0]
        assert (height, width, mips) == (2048, 2048, 12)
        alpha = np.array(Image.open(path).convert('RGBA'))[:, :, 3]
        if suffix == 'd':
            assert .3 < np.mean(alpha >= 128) < .85 and alpha.min() == 0 and alpha.max() == 255
        else:
            assert alpha.max() == 0
        texture_reports.append({'file': str(path.relative_to(ROOT)), 'size': [width, height],
            'mipmaps': mips, 'compression': 'DXT5', 'alpha_range': [int(alpha.min()), int(alpha.max())]})
    report = {'passed': True, 'assets': assets, 'textures': texture_reports,
        'checks': ['FNV format and round-trip read', 'texture paths and DDS mipmaps',
            'finite geometry, unit normals and net winding', 'matte two-sided alpha test without blending',
            'static covered tank retains donor compound collision', 'no animation controllers or skins'],
        'world_placement': 'see docs/TANK_CAMOUFLAGE.md', 'in_game_test': 'pending'}
    (WORK / 'validation_report.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
