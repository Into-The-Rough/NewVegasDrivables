#!/usr/bin/env python3
"""validate the shipped coating's material, attachment and surface alignment."""
import hashlib
import os
from pathlib import Path
import struct
import sys

if os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable,[sys.executable]+sys.argv,dict(os.environ,PYTHONHASHSEED='0'))

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from build_highwayman_dirt import MODEL, N, load
import numpy as np
from scipy.spatial import cKDTree

model=load(MODEL)
root=model.roots[0]
layers={node.name:node for node in root.tree() if getattr(node,'name',b'').startswith(b'DrvDirt')}
expected={b'DrvDirtBody':b'Body',b'DrvDirtDoorFL':b'DoorFL',b'DrvDirtDoorFR':b'DoorFR',b'DrvDirtBonnet':b'HighwaymanBonnet',b'DrvDirtBoot':b'HighwaymanBoot'}
assert layers.keys()==expected.keys()
parents={id(child):node for node in root.tree() if isinstance(node,N.NiNode) for child in node.children if child}
original_triangles=[]
for shape in root.tree():
    if not isinstance(shape,N.NiTriShape) or shape.name in layers or not shape.data:
        continue
    transform=shape.get_transform(root)
    vertices=shape.data.vertices if shape.skin_instance else [v*transform for v in shape.data.vertices]
    original_triangles.extend(np.array([(v.x,v.y,v.z) for v in vertices])[list(shape.data.get_triangles())])
original_triangles=np.array(original_triangles)
centres=original_triangles.mean(1)
reach=np.linalg.norm(original_triangles-centres[:,None],axis=2).max(1)
def triangle_distance(p,t):
    a,b,c=t[:,0],t[:,1],t[:,2]
    def segment(x,y):
        d=y-x
        s=np.clip(((p-x)*d).sum(1)/np.maximum((d*d).sum(1),1e-12),0,1)
        return np.linalg.norm(p-x-d*s[:,None],axis=1)
    n=np.cross(b-a,c-a)
    area=np.linalg.norm(n,axis=1)
    n=n/np.maximum(area,1e-12)[:,None]
    height=((p-a)*n).sum(1)
    q=p-n*height[:,None]
    inside=np.logical_and.reduce([(np.cross(y-x,q-x)*n).sum(1)>=0 for x,y in ((a,b),(b,c),(c,a))])&(area>1e-12)
    return np.where(inside,abs(height),np.minimum.reduce([segment(a,b),segment(b,c),segment(c,a)]))
def surface_distance(points,tolerance):
    candidates=cKDTree(points).query_ball_point(centres,tolerance+reach)
    triangle=np.repeat(np.arange(len(centres)),[len(c) for c in candidates])
    point=np.array([i for c in candidates for i in c],dtype=int)
    distances=np.full(len(points),np.inf)
    np.minimum.at(distances,point,triangle_distance(points[point],original_triangles[triangle]))
    return distances
properties=set()
for name,shape in layers.items():
    assert parents[id(shape)].name==expected[name]
    assert shape.flags&1 and not shape.skin_instance and not shape.collision_object and not shape.controller
    assert shape.data.has_vertex_colors and all(0<c.a<=1 for c in shape.data.vertex_colors)
    assert all(0<=uv.u<=1 and 0<=uv.v<=1 for uv in shape.data.uv_sets[0])
    for prop in shape.properties:
        assert id(prop) not in properties
        properties.add(id(prop))
    shader=next(p for p in shape.properties if isinstance(p,N.BSShaderPPLightingProperty))
    #native setup at 0xb579e0 removes the shader when the serialized selector is zero
    assert shader.shader_type==N.BSShaderType.SHADERDEFAULT,'coating must select the standard lighting shader'
    assert shader.shader_flags.sf_vertex_alpha and shader.shader_flags_2.sf_2_vertex_colors
    assert shader.shader_flags.sf_z_buffer_test and not shader.shader_flags_2.sf_2_z_buffer_write
    assert not shader.shader_flags.sf_skinned and not shader.shader_flags.sf_specular
    alpha=next(p for p in shape.properties if isinstance(p,N.NiAlphaProperty))
    assert alpha.flags&1 and ((alpha.flags>>1)&15)==6 and ((alpha.flags>>5)&15)==7
    transform=shape.get_transform(root)
    points=[v*transform for v in shape.data.vertices]
    distances=surface_distance(np.array([(v.x,v.y,v.z) for v in points]),.181)
    assert distances.max()<.181,'coating displaced from original body surface'
    print('PASS',name.decode(),'private material, moving attachment, surface alignment')

for path in (ROOT/'mod/textures/drivables/dirt').glob('highwayman_dust_*.dds'):
    data=path.read_bytes()
    assert data[:4]==b'DDS ' and data[84:88]==b'DXT5'
    height,width=struct.unpack_from('<II',data,12)
    mips=struct.unpack_from('<I',data,28)[0]
    assert mips==max(height,width).bit_length()
    print('PASS',path.name,'DX9 BC3 full mip chain',hashlib.sha256(data).hexdigest())
