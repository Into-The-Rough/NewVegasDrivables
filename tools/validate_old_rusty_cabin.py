"""Check the cabin against the shipped Old Rusty mesh and draw its cutting boundary."""
import hashlib
import json
import os
from pathlib import Path
import re
import sys

if os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable, [sys.executable]+sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
from matplotlib.collections import LineCollection
import numpy as np
from build_vehicle_onebody import load, NifFormat as N

ROOT=Path(__file__).resolve().parents[1]
WORK=ROOT/'build/old_rusty_cabin_trial'


def main():
    source=(ROOT/'dynamics/FoliageCabin.h').read_text()
    match=re.search(r'kOldRusty\{0x000AF3,"old_rusty_cabin",\{([^}]+)\},\{([^}]+)\}',source)
    assert match
    vector=lambda text: np.array([float(x) for x in text.split(',')])
    low,high=map(vector,match.groups())
    roof_low=vector(re.search(r'kRoofMinimum\[2\]=\{([^}]+)\}',source)[1])
    roof_high=vector(re.search(r'kRoofMaximum\[2\]=\{([^}]+)\}',source)[1])
    assert np.all(high>low) and np.all(roof_low>=low[:2]) and np.all(roof_high<=high[:2])
    assert np.all(roof_high>roof_low)

    def contains(points):
        t=(points[:,2:3]-low[2])/(high[2]-low[2])
        minimum=low[:2]+t*(roof_low-low[:2])
        maximum=high[:2]+t*(roof_high-high[:2])
        return ((t[:,0]>=0)&(t[:,0]<=1)&np.all(points[:,:2]>=minimum,axis=1)&np.all(points[:,:2]<=maximum,axis=1))

    path=ROOT/'mod/meshes/drivables/old_rusty_car/old_rusty_car_onebody.nif'
    before=hashlib.sha256(path.read_bytes()).hexdigest()
    root=load(path).roots[0]
    shapes=[]
    for shape in root.tree():
        if not isinstance(shape,N.NiGeometry) or shape.flags&1:
            continue
        matrix=np.array(shape.get_transform(root).as_list())
        points=np.array([p.as_list() for p in shape.data.vertices])@matrix[:3,:3]+matrix[3,:3]
        shapes.append((shape.name.decode(),points,np.array(list(shape.data.get_triangles()))))
    seats=[item for item in shapes if item[0] in ('OldRustySeatFront','OldRustySeatRear')]
    assert len(seats)==2 and all(np.all(contains(v)) for _,v,_ in seats), 'seating geometry falls outside cabin'
    outside=np.array([[120,0,70],[-170,0,70],[0,70,70],[0,-70,70],[0,0,20],[0,0,135],[45,0,120],[-120,0,120]])
    assert not np.any(contains(outside)), 'bonnet/boot/exterior/underbody/roof must remain visible'
    inside=np.array([[-15,30,60],[-15,-30,60],[-75,30,90],[-75,-30,90],[45,0,35]])
    assert np.all(contains(inside)), 'front/rear occupants and front footwell must be protected'
    protected=[item for item in shapes if item[0].startswith(('OldRustyBonnet','OldRustyBoot','Wheel'))]
    assert all(not np.any(contains(v)) for _,v,_ in protected), 'mask touches bonnet, boot or wheels'

    corners=[]
    for z,minimum,maximum in [(low[2],low[:2],high[:2]),(high[2],roof_low,roof_high)]:
        corners.extend([[minimum[0],minimum[1],z],[maximum[0],minimum[1],z],
                        [maximum[0],maximum[1],z],[minimum[0],maximum[1],z]])
    corners=np.array(corners)
    edges=[(i,4+i) for i in range(4)]+[(4*j+i,4*j+(i+1)%4) for j in range(2) for i in range(4)]
    fig,axes=plt.subplots(2,1,figsize=(12,8),layout='constrained')
    for ax,dims,title in [(axes[0],(0,2),'Side: cabin cut tapers behind the windscreen'),(axes[1],(0,1),'Top: both seat rows, clear of bonnet and boot')]:
        for name,points,triangles in shapes:
            segments=points[triangles][:,:,(dims[0],dims[1])]
            segments=np.concatenate([segments[:,[0,1]],segments[:,[1,2]],segments[:,[2,0]]])
            seat='Seat' in name
            ax.add_collection(LineCollection(segments,colors='#286887' if seat else '#737b80',linewidths=.4,alpha=.5 if seat else .17))
        ax.add_collection(LineCollection([corners[[a,b]][:,dims] for a,b in edges],colors='#c34b22',linewidths=2))
        ax.autoscale();ax.set_aspect('equal');ax.set_title(title)
        ax.set_xlabel('Root X — rear to front');ax.set_ylabel('Root Z' if dims[1]==2 else 'Root Y')
    WORK.mkdir(parents=True,exist_ok=True)
    fig.savefig(WORK/'cabin_fit.png',dpi=150)
    plt.close(fig)
    assert hashlib.sha256(path.read_bytes()).hexdigest()==before
    report=dict(model_sha256=before,minimum=low.tolist(),maximum=high.tolist(),roof_minimum=roof_low.tolist(),
                roof_maximum=roof_high.tolist(),seat_vertices=sum(len(v) for _,v,_ in seats),
                untouched_parts=[name for name,_,_ in protected],inside=inside.tolist(),outside=outside.tolist())
    (WORK/'fit.json').write_text(json.dumps(report,indent=2)+'\n')
    print(f'PASS: {report["seat_vertices"]} seat vertices inside, bonnet/boot/wheels outside, floor/roof/side boundaries; source NIF unchanged')


if __name__=='__main__':
    main()
