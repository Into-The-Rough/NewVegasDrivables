"""Check the serialized boot against its uncut source, including the closed silhouette."""
import argparse
import io
from pathlib import Path
import subprocess
import sys
import numpy as np

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from build_vehicle_onebody import load
from build_fleet_rear_lights import GLOWS,verify_split
from build_highwayman_boot import NODE,HINGE,OUTLINE,BASE_REVISION
from pyffi.formats.nif import NifFormat as N

parser=argparse.ArgumentParser()
parser.add_argument('--model',type=Path,default=ROOT/'assets/work/highwayman-boot/highwayman_boot_clean.nif')
args=parser.parse_args()
source=N.Data();source.read(io.BytesIO(subprocess.check_output(
    ['git','show',BASE_REVISION+':mod/meshes/drivables/highwayman/highwayman_onebody.nif'],cwd=ROOT)))
model=load(args.model)
assert source.roots[0].collision_object.get_hash()==model.roots[0].collision_object.get_hash()
def shapes(m):return {b.name:b for b in m.get_global_iterator() if isinstance(b,N.NiTriShape)}
old,new=shapes(source),shapes(model)
def area(shape):
    vertices=np.array([v.as_list() for v in shape.data.vertices])
    t=vertices[np.array(shape.data.get_triangles())]
    return np.linalg.norm(np.cross(t[:,1]-t[:,0],t[:,2]-t[:,0]),axis=1).sum()/2
assert abs(area(old[b'HighwaymanBody0'])-area(new[b'HighwaymanBody0'])-area(new[b'HighwaymanBootOuter']))<.1
for name,shape in old.items():
    if name.decode() in GLOWS and name not in new:
        verify_split(shape,[new[name+s] for s in (b'L',b'R') if name+s in new]);continue
    if name!=b'HighwaymanBody0' and not name.startswith(b'DrvDirt'):
        assert shape.data.get_hash()==new[name].data.get_hash(),name
        assert shape.rotation.get_hash()==new[name].rotation.get_hash(),name
        assert shape.translation.get_hash()==new[name].translation.get_hash(),name
nodes={b.name:b for b in model.get_global_iterator() if isinstance(b,N.NiNode)}
assert nodes[NODE].rotation.is_identity()
assert np.allclose(nodes[NODE].translation.as_list(),HINGE,atol=1e-4)
assert nodes[NODE] in list(nodes[b'Body'].children)
panel=np.array([v.as_list() for v in new[b'HighwaymanBootOuter'].data.vertices])
closed=panel+HINGE
assert closed[:,0].min()>=-215.001 and closed[:,0].max()<=-145.999
assert np.abs(closed[:,1]).max()<=49.001
for angle in np.linspace(0,np.pi/3,61):
    c,s=np.cos(angle),np.sin(angle)
    opened=panel@np.array([[c,0,-s],[0,1,0],[s,0,c]])+HINGE
    assert opened[:,0].max()<-144,'hinge enters rear window'
    assert opened[:,2].min()>=closed[:,2].min()-.01,'lid sweeps down into tub'
    assert np.abs(opened[:,1]).max()<=49.001,'lid enters fins'
for name,shape in new.items():
    if not name.startswith(b'HighwaymanBoot'):continue
    data=shape.data
    assert not shape.skin_instance
    assert data.num_vertices and data.num_triangles
    assert all(np.isfinite(v.as_list()).all() for v in data.vertices)
    assert all(abs(np.linalg.norm(n.as_list())-1)<.02 for n in data.normals)
    assert all(max(t)<data.num_vertices for t in data.get_triangles())
    if b'Tub' in name or b'FloorRibs' in name or b'Gutter' in name:
        vertices=np.array([v.as_list() for v in data.vertices])
        assert vertices[:,0].min()>=-215.001 and vertices[:,0].max()<=-145.999
        assert np.abs(vertices[:,1]).max()<=49.001
        assert vertices[:,2].min()>=43.99 and vertices[:,2].max()<86
print('boot assets PASS: collision identical, surface area conserved, unrelated shapes unchanged, hinge basis, 0..60 degree clearance, enclosed tub bounds, finite mesh/normals/indices')
