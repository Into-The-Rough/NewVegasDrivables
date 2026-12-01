import argparse
import hashlib
import json
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT/'assets/work/fleet-passengers'


def main():
 parser=argparse.ArgumentParser();parser.add_argument('vehicle');args=parser.parse_args()
 path=ROOT/'mod/meshes/drivables'/args.vehicle/(args.vehicle+'_onebody.nif')
 data=NifFormat.Data()
 with path.open('rb') as stream:data.read(stream)
 frame=next(b for b in data.get_global_iterator() if isinstance(b,NifFormat.NiNode) and b.name==b'RotControl')
 result={'source':str(path.relative_to(ROOT)), 'sha256':hashlib.sha256(path.read_bytes()).hexdigest(),'meshes':[],'nodes':{}}
 preview=[]
 def bounds(points):return [[float(v) for v in points.min(axis=0)],[float(v) for v in points.max(axis=0)]]
 frame_inverse=np.linalg.inv(np.array(frame.get_transform(relative_to=data.roots[0]).as_list()))
 for block in data.get_global_iterator():
  if isinstance(block,NifFormat.NiAVObject) and any(word in block.name.lower() for word in (b'seat',b'cabin',b'interior')):
   result['nodes'][block.name.decode(errors='replace')]=block.get_transform(relative_to=frame).as_list()[3][:3]
  if not isinstance(block,NifFormat.NiTriBasedGeom) or not block.data:continue
  name=block.name.decode(errors='replace')
  vertices=np.array([[v.x,v.y,v.z,1] for v in block.data.vertices])
  if not len(vertices):continue
  transform=np.array(block.get_transform(relative_to=data.roots[0]).as_list())@frame_inverse
  vertices=(vertices@transform)[:,:3]
  triangles=list(block.data.get_triangles())
  links=list(range(len(vertices)))
  def root(i):
   while links[i]!=i:links[i]=links[links[i]];i=links[i]
   return i
  for tri in triangles:
   for i in tri[1:]:links[root(i)]=root(tri[0])
  groups={}
  for i in range(len(vertices)):groups.setdefault(root(i),[]).append(i)
  components=[{'count':len(g),'bounds':bounds(vertices[g]),'center':[float(v) for v in vertices[g].mean(axis=0)]} for g in groups.values() if len(g)>=3]
  components.sort(key=lambda c:c['count'],reverse=True)
  result['meshes'].append({'name':name,'vertices':len(vertices),'bounds':bounds(vertices),'components':components})
  preview.append({'name':name,'vertices':vertices.tolist(),'triangles':triangles})
 (WORK/(args.vehicle+'.json')).write_text(json.dumps(result,indent=2))
 (WORK/(args.vehicle+'_geometry.json')).write_text(json.dumps(preview))
 print(args.vehicle)
 for mesh in result['meshes']:
  if any(w in mesh['name'].lower() for w in ['wheel','light','dirt','tire','tyre','glass','glow','headlamp','bumper','exhaust','rotor','fx','searchlight','lens','nacelle']):continue
  print(mesh['name'],mesh['vertices'],[[round(x,1) for x in b] for b in mesh['bounds']])
 print('seat nodes', result['nodes'])

if __name__=='__main__':main()
