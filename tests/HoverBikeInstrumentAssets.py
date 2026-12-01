"""Check screen placement, native rotation, preserved cabin and repeatable exports."""
import argparse
import hashlib
import io
import json
import math
import struct
from pathlib import Path
import sys
import tempfile

import numpy as np
from PIL import Image
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
import build_hoverbike_instruments as builder
from build_hoverbike_instruments import N, load, find, world_points


def preserved(old, new):
    assert type(old) is type(new) and old.name == new.name
    assert old.get_transform().get_hash() == new.get_transform().get_hash()
    assert old.flags == new.flags
    for attr in ('controller', 'collision_object'):
        a, b = getattr(old, attr), getattr(new, attr)
        assert (a is None) == (b is None)
        if a: assert a.get_hash() == b.get_hash()
    if isinstance(old, N.NiNode):
        def original(children):
            return [c for c in children if not c or not c.name.startswith(b'HoverBikeMount')]
        a_children, b_children = original(old.children), original(new.children)
        assert len(a_children) == len(b_children)
        for a, b in zip(a_children, b_children):
            if a: preserved(a, b)
            else: assert b is None
    else:
        assert old.get_hash() == new.get_hash(), old.name


def check_screen(root, name, radius, samples):
    body = find(root, 'HoverBikeBody')
    pivot = find(root, 'HoverBikeDial'+name)
    mount = find(root, 'HoverBikeMount'+name)
    needle = find(root, 'HoverBikeNeedle'+name)
    face = find(root, 'HoverBikeFace'+name)
    if radius: assert pivot.flags & 1 and pivot.rotation.is_identity()
    matrix = np.array(mount.get_transform(root).as_list())
    basis, centre = matrix[:3, :3], matrix[3, :3]
    assert np.allclose(basis@basis.T, np.eye(3), atol=1e-6)
    assert np.linalg.det(basis) > .99999
    assert basis[0]@ (np.array([34.09, 0, 105.42])-centre) < 0
    verts = world_points(body, root)
    triangles = np.array(list(body.data.get_triangles()))
    panel = verts[triangles]
    normals = np.cross(panel[:, 1]-panel[:, 0], panel[:, 2]-panel[:, 0])
    lengths = np.linalg.norm(normals, axis=1)
    valid = lengths > 1e-7
    normals[valid] /= lengths[valid, None]
    valid &= (panel[:, :, 2].min(1) > 90) & (normals@(-basis[0]) > .999)
    local = (panel[valid]-centre)@basis.T
    #each face vertex must project onto its original screen, just above the surface
    for p in world_points(face, root):
        local_p = (p-centre)@basis.T
        hits = []
        for triangle in local:
            m = np.vstack((triangle[:, 1:].T, np.ones(3)))
            if abs(np.linalg.det(m)) < 1e-8: continue
            w = np.linalg.solve(m, (*local_p[1:], 1))
            if w.min() > -1e-5: hits.append(float(w@triangle[:, 0]-local_p[0]))
        assert hits and min(abs(h-.035) for h in hits)<.0001, (name,p,hits)
    for node in mount.tree():
        if not isinstance(node, N.NiAVObject): continue
        assert node.controller is None and node.collision_object is None
        if isinstance(node, N.NiTriBasedGeom):
            assert node.skin_instance is None
            assert np.isfinite([v.as_list() for v in node.data.vertices]).all()
            assert all(n.x < -.99 for n in node.data.normals)
    path = builder.TEXTURES/(name.lower()+'.dds')
    tex = np.array(Image.open(path).convert('RGBA'))
    assert min(tex.shape[:2]) >= 1024
    assert tex[:,:,3].min() == 255
    w,h = tex.shape[1],tex.shape[0]
    levels = 1+int(math.log2(max(w,h)))
    assert struct.unpack_from('<I',path.read_bytes(),28)[0] == levels
    assert path.read_bytes()[84:88] == b'DXT5'
    assert len(path.read_bytes()) == 128+sum(max(1,(w>>i)//4)*max(1,(h>>i)//4)*16 for i in range(levels))
    assert tex[:,:,0].mean() < 35 and tex[:,:,1].mean() < 65
    shader = next(p for p in face.properties if isinstance(p,N.BSShaderNoLightingProperty))
    assert shader.shader_flags.sf_z_buffer_test and shader.shader_flags_2.sf_2_z_buffer_write
    assert not shader.shader_flags.sf_alpha_texture and not shader.shader_flags.sf_vertex_alpha
    assert not any(isinstance(p,N.NiAlphaProperty) for p in face.properties)
    if not radius: return
    tip = np.array(max(needle.data.vertices, key=lambda v: v.z).as_list())
    assert min(v.z for v in needle.data.vertices) > radius*.80
    low,high = builder.measure(root)[name]['bounds']
    for index, value, a in samples:
        if index != (0 if name == 'Speed' else 1): continue
        c, s = math.cos(-a), math.sin(-a)
        native = np.array([[1,0,0],[0,c,s],[0,-s,c]])
        rotated = tip@native.T
        assert abs(math.remainder(math.atan2(-rotated[1],rotated[2])-a,math.tau))<1e-6
        mark = np.array([radius*.96*math.sin(a),radius*.96*math.cos(a)])
        x = round((mark[0]-low[0])/(high[0]-low[0])*(w-1))
        y = round((high[1]-mark[1])/(high[1]-low[1])*(h-1))
        patch = tex[y-3:y+4,x-3:x+4,:3]
        assert patch[:,:,1].max() > 160, (name,value,'scale tick')
        assert np.linalg.norm(rotated[1:]) < radius


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--before', type=Path, required=True)
    parser.add_argument('--samples', type=Path, required=True)
    parser.add_argument('--protected', type=Path, required=True)
    args = parser.parse_args()
    samples = [(int(i),float(v),float(a)) for i,v,a in
               (line.split() for line in args.samples.read_text().splitlines())]
    changed = {'mod/meshes/drivables/hoverbike/'+name for name in builder.MODELS}
    for path,digest in json.loads(args.protected.read_text()).items():
        if path not in changed:
            assert hashlib.sha256((ROOT/path).read_bytes()).hexdigest() == digest, path
    for name in builder.MODELS:
        path = ROOT/'mod/meshes/drivables/hoverbike'/name
        old = load(args.before/name)
        data = load(path)
        root = data.roots[0]
        preserved(old.roots[0], root)
        shaders = []
        for node in root.tree():
            if isinstance(node,N.NiTriShape) and node.name.startswith((b'HoverBikeFace',b'HoverBikeNeedle')):
                shaders.extend(id(p) for p in node.properties if isinstance(p,N.BSShaderNoLightingProperty))
        assert len(shaders) == 6 and len(set(shaders)) == 6
        for dial, layout in builder.measure(root).items():
            check_screen(root, dial, layout['radius'], samples)
        builder.install(root)
        stream = io.BytesIO();data.write(stream)
        assert stream.getvalue() == path.read_bytes(), (name,'idempotence')
        builder.install(old.roots[0])
        stream = io.BytesIO();old.write(stream)
        assert stream.getvalue() == path.read_bytes(), (name,'reproducibility')
    shipped = builder.TEXTURES
    with tempfile.TemporaryDirectory() as temp:
        builder.TEXTURES = Path(temp)
        builder.textures(builder.measure(root))
        for p in Path(temp).glob('*.dds'):
            assert p.read_bytes() == (shipped/p.name).read_bytes(), p.name
    print('hoverbike: four high-resolution emissive displays, complete mip chains, original cabin/effects preserved, screen clearance and 12 scale marks pass, exports reproducible')


if __name__ == '__main__':
    main()
