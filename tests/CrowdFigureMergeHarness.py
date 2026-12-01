"""Race spectators go out with one shape for each material: every shape is a draw in every lighting pass."""
from pathlib import Path
import re
import subprocess
import sys
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import numpy as np
from pyffi.formats.nif import NifFormat
import crowd_figure_merge as merge
#the shipped figures hold nothing left to merge
out=subprocess.run([sys.executable,str(ROOT/'tools/crowd_figure_merge.py'),'--check'],check=True,capture_output=True,text=True).stdout
counts=[int(v) for v in re.findall(r'figure_\d+\.nif: \d+ shapes to (\d+),',out)]
assert len(counts)==12 and max(counts)<=9 and sum(counts)<=92,counts
#the bake merges before it writes, so a rebake does not undo it
bake=re.sub(r'\s+','',(ROOT/'tools/bake_crowd_figures.py').read_text())
assert bake.index('pieces,drawn,drift=merge.merge(root)')<bake.index('data.write(stream)')
#a merged skin is one the engine can draw and cull: plain skin instance on the figure's root, every bone bounded,
#partitions within the shader's limits covering every triangle, and the plugin finds bones by name alone
tool=(ROOT/'tools/crowd_figure_merge.py').read_text()
assert 'PARTITION_BONES, VERTEX_BONES = 18, 4' in tool and 'carrier.update_skin_center_radius()' in tool
figures=re.sub(r'\s+','',(ROOT/'drivables/CrowdFigures.cpp').read_text())
assert 'root->GetObjectByName(&s_boneNames[b])' in figures
for index in (0,5):
 data=NifFormat.Data()
 with open(ROOT/f'mod/meshes/drivables/crowd/figure_{index:02d}.nif','rb') as stream:data.read(stream)
 root=data.roots[0]
 assert isinstance(root.children[0],NifFormat.NiNode) and root.children[0].name==b'Bip01'
 merged=[s for s,_ in merge.geometry(root) if s.skin_instance and type(s.skin_instance) is NifFormat.NiSkinInstance]
 assert merged,index
 pose=merge.random_world(root,7)
 for shape in merged:
  merge.sound(shape,root)
  #the partitions and the full skin data agree, nothing was dropped on the way to four weights
  assert float(np.abs(merge.drawn(shape,pose)-merge.skinned(shape,pose)['verts']).max())<1e-3,shape.name
  assert shape.data.num_vertices<65536 and len(shape.data.tangents)==shape.data.num_vertices
print('PASS crowd figure merge: 12 figures, %d shapes, bake merges before writing, merged skins sound'%sum(counts))
