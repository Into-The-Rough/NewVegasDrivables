"""Screen provisional horse footprints against native rendered scenery."""
import sys,io,json,time,math
from pathlib import Path
if not hasattr(time,'clock'):time.clock=time.perf_counter
import numpy as np
from scipy.spatial.transform import Rotation
from pyffi.formats.nif import NifFormat as N
sys.path.insert(0,str(Path(__file__).resolve().parent))
from bsa_archive import BSAReader
from analyse_wild_horse_sites import height,nav_height
import ast
root=Path(__file__).resolve().parents[1];bsa=BSAReader('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Meshes.bsa')
cache={}
picks=[(-60319,-36724),(43592,-7335),(-86086,92243)]
def geometry(model):
 if model in cache:return cache[model]
 raw=bsa.extract('meshes/'+model)
 if not raw:return []
 n=N.Data();n.read(io.BytesIO(raw));parts=[]
 for rootnode in n.roots:
  for node in rootnode.get_global_iterator():
   if not isinstance(node,N.NiTriBasedGeom)or not node.data or node.flags&1:continue
   v=np.array([[p.x,p.y,p.z,1]for p in node.data.vertices])@np.array(node.get_transform(rootnode).as_list())
   t=np.array(node.data.get_triangles(),dtype=int)
   if len(t):parts.append(v[:,:3][t])
 cache[model]=parts;return parts
out=[]
for i,pick in enumerate(picks,1):
 site=json.loads((root/f'build/wild-horse-scout/site{i}.json').read_text());land={ast.literal_eval(k):np.array(v['heights'])for k,v in site['land'].items()}
 triangles=np.concatenate([np.array(n['vertices'])[np.array(n['triangles'])[:,:3]]for n in site['navmeshes']])
 scene=[];missing=[]
 for r in site['refs']:
  if r['type']!='REFR' or r['flags']&0x800 or math.hypot(r['pose'][0]-pick[0],r['pose'][1]-pick[1])>2500:continue
  model=r['base'].get('model','')
  if not model.lower().endswith('.nif')or model.lower().startswith('marker'):continue
  try:parts=geometry(model)
  except Exception as e:missing.append([model,type(e).__name__]);continue
  if not parts:continue
  t=np.concatenate(parts);rotation=Rotation.from_euler('XYZ',-np.array(r['pose'][3:])).as_matrix()
  t=(t*r['scale'])@rotation.T+r['pose'][:3]
  scene.append((r,t))
 candidates=[]
 for dy in range(-450,451,150):
  for dx in range(-450,451,150):
   x,y=pick[0]+dx,pick[1]+dy;z=height(land,x,y);zs=nav_height(x,y,triangles);zs=zs[abs(zs-z)<180]
   if not len(zs):continue
   z=float(zs[np.argmin(abs(zs-z))]);lo=np.array([x-95,y-150,z+35]);hi=np.array([x+95,y+150,z+250]);hits=[]
   for r,t in scene:
    overlap=np.all(t.max(1)>=lo,axis=1)&np.all(t.min(1)<=hi,axis=1)
    if overlap.any():hits.append(r['base'].get('edid'))
   if not hits:candidates.append([x,y,round(z,2)])
 chosen=[]
 for c in sorted(candidates,key=lambda c:math.hypot(c[0]-pick[0],c[1]-pick[1])):
  if all(math.hypot(c[0]-p[0],c[1]-p[1])>=330 for p in chosen):chosen.append(c)
  if len(chosen)==4:break
 result={'herd':i,'centre':pick,'static_geometry_source':'Fallout - Meshes.bsa, winning reference/base transforms; loose mesh replacements not resolved','scene_refs':len(scene),'footprint_half_xy':[95,150],'vertical_clearance_above_nav':[35,250],'minimum_spacing':330,'model_errors':missing,'clear_standing_candidates':len(candidates),'four_spots':chosen}
 print(json.dumps(result),flush=True);out.append(result)
(root/'build/wild-horse-scout/clearance.json').write_text(json.dumps(out,indent=2))
