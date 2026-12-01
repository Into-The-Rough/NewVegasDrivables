"""Regenerate the source snapshot with Windows nifgen (FO4 BSTriShape support)."""
import json
import os
import sys
from pathlib import Path
sys.path.insert(0,str(Path(os.environ['APPDATA'])/'Blender Foundation/Blender/5.2/extensions/.local/lib/python3.13/site-packages'))
import numpy as np
from nifgen.formats.nif import NifFile
ROOT=Path(__file__).resolve().parents[1]
SOURCE=ROOT/'assets/source/fo4-tank'

def main():
    with (SOURCE/'FunctionalTank.nif').open('rb') as stream:data=NifFile.from_stream(stream)
    shapes=[];component_report=[]
    def walk(node,parent):
        local=np.eye(4);local[:3,:3]=np.array(node.rotation.as_list())*float(node.scale)
        local[:3,3]=[float(getattr(node.translation,a)) for a in 'xyz']
        world=parent@local
        if type(node).__name__=='BSTriShape':
            vertices=[[float(getattr(v.vertex,a)) for a in 'xyz'] for v in node.vertex_data]
            triangles=[[int(getattr(t,'v_'+str(i))) for i in (1,2,3)] for t in node.triangles]
            positions=(world@np.column_stack((vertices,np.ones(len(vertices)))).T).T[:,:3].tolist()
            shapes.append({'type':'BSTriShape','name':str(node.name),'num_vertices':len(vertices),'num_triangles':len(triangles),'vertices':vertices,'world_vertices':positions,'triangles':triangles,'uvs':[[float(v.uv.u),float(v.uv.v)] for v in node.vertex_data]})
            parents=list(range(len(vertices)));weld={}
            def find(i):
                while parents[i]!=i:parents[i]=parents[parents[i]];i=parents[i]
                return i
            def union(a,b):parents[find(a)]=find(b)
            for i,v in enumerate(vertices):
                key=tuple(round(n,3) for n in v)
                if key in weld:union(i,weld[key])
                else:weld[key]=i
            for a,b,c in triangles:union(a,b);union(a,c)
            groups={}
            for i in range(len(vertices)):groups.setdefault(find(i),[]).append(i)
            values=[]
            for ids in groups.values():
                p=np.array(vertices)[ids];values.append({'vertices':len(ids),'min':p.min(0).tolist(),'max':p.max(0).tolist(),'indices':ids})
            values.sort(key=lambda g:-g['vertices'])
            component_report.append({'file':'FunctionalTank.nif','shape':str(node.name),'groups':values})
        for child in getattr(node,'children',[]):
            if child is not None:walk(child,world)
    for root in data.roots:walk(root,np.eye(4))
    for name,values in [('geometry',[{'file':'FunctionalTank.nif','blocks':shapes}]),('components',component_report)]:
        (SOURCE/(name+'.json')).write_text(json.dumps(values,separators=(',',':'))+'\n',encoding='utf-8',newline='\n')

if __name__=='__main__':main()
