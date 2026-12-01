"""author a lit, masked dust coating for the Highwayman preview."""
import argparse
import io
import json
import math
import os
from pathlib import Path
import subprocess
import sys

if os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter
from build_vehicle_onebody import load, copy_vertex_data, mat3, mat3_vec
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
MODEL = ROOT / 'mod/meshes/drivables/highwayman/highwayman_onebody.nif'
WORK = ROOT / 'assets/work/highwayman-dirt'
TEXTURES = ROOT / 'mod/textures/drivables/dirt'
PREFIX = b'DrvDirt'
OFFSET = 0.18


def packed(model):
    stream = io.BytesIO()
    model.write(stream)
    return stream.getvalue()


def strip(model):
    for node in list(model.roots[0].tree()):
        if isinstance(node, N.NiNode):
            for child in list(node.children):
                if child and child.name.startswith(PREFIX):
                    node.remove_child(child)


def textures():
    WORK.mkdir(parents=True, exist_ok=True)
    TEXTURES.mkdir(parents=True, exist_ok=True)
    rng = np.random.default_rng(736)
    size = 512
    noise = np.zeros((size, size), dtype=np.float32)
    for sigma, weight in [(35, .42), (10, .30), (2.5, .18), (.6, .10)]:
        layer = gaussian_filter(rng.random((size, size)), sigma, mode='wrap')
        layer = (layer-layer.min()) / (layer.max()-layer.min())
        noise += layer * weight
    #the texture contributes fine breaks; model-space vertex weights place the deposits
    coverage = np.clip((noise-.18) * 2.25, 0, .96)
    pixels = np.empty((size, size, 4), dtype=np.uint8)
    for index, base in enumerate([180, 153, 112]):
        pixels[:, :, index] = np.clip(base + (noise-.5)*35, 0, 255)
    pixels[:, :, 3] = np.rint(coverage*255).astype(np.uint8)
    Image.fromarray(pixels).save(WORK/'highwayman_dust_d.png')
    normal = Image.new('RGBA', (4,4), (128,128,255,0))
    normal.save(WORK/'highwayman_dust_n.png')
    texconv = '/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe'
    def win(path):
        return subprocess.check_output(['wslpath','-w',str(path)],text=True).strip()
    for name in ['highwayman_dust_d','highwayman_dust_n']:
        subprocess.run([texconv,'-nologo','-y','-dx9','-m','0','-f','BC3_UNORM',
            '-sepalpha','-o',win(TEXTURES),win(WORK/(name+'.png'))],check=True)


def properties(shape):
    alpha = N.NiAlphaProperty()
    alpha.flags = 4845
    alpha.threshold = 0
    material = N.NiMaterialProperty()
    material.name = b'dust'
    material.ambient_color.r = material.ambient_color.g = material.ambient_color.b = 1
    material.diffuse_color.r = material.diffuse_color.g = material.diffuse_color.b = 1
    material.specular_color.r = material.specular_color.g = material.specular_color.b = 0
    material.emissive_color.r = material.emissive_color.g = material.emissive_color.b = 0
    material.alpha = 1
    material.glossiness = 1
    shader = N.BSShaderPPLightingProperty()
    #pyffi leaves enum defaults at zero; native setup discards that shader selector
    shader.shader_type = N.BSShaderType.SHADERDEFAULT
    shader.shader_flags.sf_specular = False
    shader.shader_flags.sf_skinned = False
    shader.shader_flags.sf_vertex_alpha = True
    shader.shader_flags.sf_z_buffer_test = True
    shader.shader_flags_2.sf_2_z_buffer_write = False
    shader.shader_flags_2.sf_2_vertex_colors = True
    shader.texture_set = N.BSShaderTextureSet()
    shader.texture_set.num_textures = 6
    shader.texture_set.textures.update_size()
    shader.texture_set.textures[0] = b'textures\\drivables\\dirt\\highwayman_dust_d.dds'
    shader.texture_set.textures[1] = b'textures\\drivables\\dirt\\highwayman_dust_n.dds'
    for prop in [alpha, material, shader]:
        shape.add_property(prop)


def paint_triangle(data, triangle):
    #korpus occupies the top-left atlas quarter in the serialized nif's v-down coordinates
    return all(0 <= data.uv_sets[0][i].u <= .5
        and 0 <= data.uv_sets[0][i].v <= .5 for i in triangle)


def coverage(vertex, normal):
    x,y,z = vertex.x,vertex.y,vertex.z
    lower = math.exp(-max(0,z-25)/48)
    arches = max(math.exp(-((x-front)/48)**2-((z-43)/46)**2)
        for front in [115,-112])
    side = min(1,abs(normal.y))
    mottling = .87 + .13*math.sin(x*.067+y*.093+z*.11)
    return min(.98, (.08+.64*lower+.24*arches*side)*mottling)


def part(source, triangles, parent, name, bind=None):
    used = sorted({i for triangle in triangles for i in triangle})
    remap = {old:new for new,old in enumerate(used)}
    data = copy_vertex_data(source.data,used,[tuple(remap[i] for i in t) for t in triangles])
    data.has_vertex_colors = True
    data.vertex_colors.update_size()
    for i,(vertex,normal) in enumerate(zip(data.vertices,data.normals)):
        original = source.data.vertices[used[i]]
        original_normal = source.data.normals[used[i]]
        #bonnet geometry is already hinge-local; evaluate coating density in the closed body pose
        point = N.Vector3()
        point.x,point.y,point.z = original.x,original.y,original.z
        if bind is None:
            point.x += parent.translation.x
            point.y += parent.translation.y
            point.z += parent.translation.z
        color = data.vertex_colors[i]
        color.r = color.g = color.b = 1
        color.a = coverage(point,original_normal)
        if bind:
            p = mat3_vec(mat3(bind.rotation),(vertex.x,vertex.y,vertex.z))
            vertex.x,vertex.y,vertex.z = tuple(p[j]*bind.scale+getattr(bind.translation,'xyz'[j]) for j in range(3))
            for vectors in [data.normals,data.tangents,data.bitangents]:
                if len(vectors):
                    v = vectors[i]
                    v.x,v.y,v.z = mat3_vec(mat3(bind.rotation),(v.x,v.y,v.z))
        vertex.x += normal.x * OFFSET
        vertex.y += normal.y * OFFSET
        vertex.z += normal.z * OFFSET
        uv = data.uv_sets[0][i]
        uv.u *= 2
        uv.v *= 2
    data.update_center_radius()
    shape = N.NiTriShape()
    shape.name = name
    shape.flags = 15
    shape.rotation.set_identity()
    shape.scale = 1
    shape.data = data
    properties(shape)
    parent.add_child(shape)
    return {'name':name.decode(),'parent':parent.name.decode(),'vertices':len(used),
        'triangles':len(triangles),'alpha_min':min(c.a for c in data.vertex_colors),
        'alpha_max':max(c.a for c in data.vertex_colors)}


def build(path, work=WORK):
    model = load(path)
    strip(model)
    before = packed(model)
    root = model.roots[0]
    nodes = {b.name:b for b in root.tree() if isinstance(b,N.NiNode)}
    report = []
    for bone in [b'Body',b'DoorFL',b'DoorFR']:
        shape = next(b for b in root.tree() if getattr(b,'name',None)==b'HighwaymanBody0_'+bone)
        triangles = [t for t in shape.data.get_triangles() if paint_triangle(shape.data,t)]
        assert triangles,bone
        report.append(part(shape,triangles,nodes[bone],PREFIX+bone,shape))
    bonnet = next(b for b in root.tree() if getattr(b,'name',None)==b'HighwaymanBonnetOuter')
    triangles = [t for t in bonnet.data.get_triangles() if paint_triangle(bonnet.data,t)]
    assert triangles
    report.append(part(bonnet,triangles,nodes[b'HighwaymanBonnet'],PREFIX+b'Bonnet'))
    result = packed(model)
    strip(model)
    assert packed(model)==before,'original car changed'
    temporary = path.with_suffix('.dirt.tmp')
    temporary.write_bytes(result)
    temporary.replace(path)
    work.mkdir(parents=True,exist_ok=True)
    (work/'build_report.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report,indent=2))


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--mesh',type=Path,default=MODEL)
    parser.add_argument('--mesh-only',action='store_true')
    args=parser.parse_args()
    if not args.mesh_only: textures()
    build(args.mesh)
