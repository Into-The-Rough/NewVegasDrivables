"""Close the luggage compartment beneath DeSoto's detachable lid."""
import numpy as np
from build_old_rusty_boot import boundary, surfaces
from build_old_rusty_bonnet import cut_data


def build(model,nodes,hinge):
    outer=next(s for s in nodes['DeSotoBoot'].tree() if getattr(s,'name',None)==b'DeSotoBody_DeSotoBoot')
    data=cut_data(outer.data,list(outer.data.get_triangles()))
    for v in data.vertices:
        for a,offset in zip('xyz',hinge):setattr(v,a,getattr(v,a)+offset)
    keys,points,rim=boundary(data)
    top=[np.array(points[k])-(0,0,.7) for k in reversed(keys)]
    bottom=[np.array((p[0],p[1],39)) for p in top]
    centre=np.mean(bottom,axis=0)
    faces=[];hem=[]
    for i in range(len(top)):
        j=(i+1)%len(top)
        faces.extend(([centre,bottom[i],bottom[j]],[top[i],top[j],bottom[j],bottom[i]]))
        a,b=points[keys[i]],points[keys[j]]
        hem.append([a,b,b-(0,0,.35),a-(0,0,.35)])
    donor=next(s for s in nodes['Body'].tree() if getattr(s,'name',None)==b'DeSotoBayMetal')
    surfaces(model,donor,nodes['Body'],'DeSotoBootTub',faces)
    surfaces(model,donor,nodes['Body'],'DeSotoBootTubOutside',[list(reversed(f)) for f in faces])
    surfaces(model,outer,nodes['DeSotoBoot'],'DeSotoBootHem',hem,True,hinge)
