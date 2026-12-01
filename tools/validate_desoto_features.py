"""Validate complete closed surfaces, hinged panels, loose props and wheel skins."""
import json
import hashlib
import math
import os
from pathlib import Path
import sys
if os.environ.get('PYTHONHASHSEED')!='0':
    os.execve(sys.executable,[sys.executable]+sys.argv,dict(os.environ,PYTHONHASHSEED='0'))
import numpy as np
from build_vehicle_onebody import load,NifFormat as N
from validate_desoto import ray_hits
import build_fleet_punctures as tyres
ROOT=Path(__file__).resolve().parents[1]
WORK=ROOT/'assets/work/desoto';MESH=ROOT/'mod/meshes/drivables/desoto'

def coordinates(shape,root):
    transform=shape.get_transform(root)
    return np.array([(v*transform).as_list() for v in shape.data.vertices])

def moments(shapes,root):
    result=np.zeros(7)
    for shape in shapes:
        v=coordinates(shape,root);t=np.array(list(shape.data.get_triangles()))
        cross=np.cross(v[t[:,1]]-v[t[:,0]],v[t[:,2]]-v[t[:,0]])
        area=np.linalg.norm(cross,axis=1)*.5;centre=v[t].mean(axis=1)
        assert (area>1e-6).all(),(shape.name,'degenerate faces')
        result[0]+=area.sum();result[1:4]+=(area[:,None]*centre).sum(axis=0)
        result[4:]+=cross.sum(axis=0)*.5
    return result

def head_clearance(shapes,root):
    reference=json.loads((WORK/'driver_head_reference.json').read_text())
    assert hashlib.sha256((ROOT/reference['kf']).read_bytes()).hexdigest()==reference['sha256'],'driver pose changed; regenerate native head reference'
    roof=[]
    for shape in shapes:
        if not shape.name.startswith(b'DeSotoBody'):continue
        verts=coordinates(shape,root)
        for tri in shape.data.get_triangles():
            points=verts[list(tri)]
            normal=np.cross(points[1]-points[0],points[2]-points[0])
            if points[:,2].min()>95 and normal[2]/np.linalg.norm(normal)<-.5:roof.append(points)
    clearance=[]
    for x,y,z in reference['vertices']:
        heights=[]
        for a,b,c in roof:
            det=(b[1]-c[1])*(a[0]-c[0])+(c[0]-b[0])*(a[1]-c[1])
            u=((b[1]-c[1])*(x-c[0])+(c[0]-b[0])*(y-c[1]))/det
            v=((c[1]-a[1])*(x-c[0])+(a[0]-c[0])*(y-c[1]))/det
            if min(u,v,1-u-v)>=-.00001:heights.append(u*a[2]+v*b[2]+(1-u-v)*c[2])
        assert heights,('head outside ceiling projection',x,y,z)
        clearance.append(min(heights)-z)
    assert min(clearance)>3,('head clips/too close to liner',min(clearance))
    return dict(vertices=len(clearance),minimum=float(min(clearance)),head_maximum=float(np.array(reference['vertices'])[:,2].max()),kf_sha256=reference['sha256'])

def main():
    model=load(MESH/'desoto_onebody.nif');root=model.roots[0]
    source=load(MESH/'desoto.nif');original=source.roots[0]
    shapes=[n for n in root.tree() if isinstance(n,N.NiTriShape)]
    nodes={n.name.decode():n for n in root.tree() if isinstance(n,N.NiNode)}
    metadata=json.loads((WORK/'damage_profiles.json').read_text())
    surfaces={}
    for stem in ('DeSotoBody','DeSotoGlass'):
        before=next(n for n in original.tree() if getattr(n,'name',None)==stem.encode())
        parts=[s for s in shapes if (s.name.decode()==stem or s.name.decode().startswith(stem+'_')) and not s.name.endswith(b'_Inner')]
        a=moments([before],original);b=moments(parts,root)
        assert abs(a[0]-b[0])/a[0]<1e-6,(stem,'surface area',a,b)
        assert np.max(np.abs(a[1:4]/a[0]-b[1:4]/b[0]))<.0001,(stem,'surface centroid',a,b)
        assert np.max(np.abs(a[4:]-b[4:]))/a[0]<1e-7,(stem,'winding area',a,b)
        surfaces[stem]=dict(original_area=float(a[0]),split_area=float(b[0]),original_centroid=(a[1:4]/a[0]).tolist(),split_centroid=(b[1:4]/b[0]).tolist())
    for name in ('DoorFL','DoorFR','DoorRL','DoorRR','DeSotoBoot','Hood','BumperFront','BumperRear','SteeringWheel'):
        assert sum(getattr(n,'name',None)==name.encode() for n in root.tree())==1
    for label in ('DoorFL','DoorFR','DoorRL','DoorRR'):
        names=[getattr(n,'name',b'').decode() for n in nodes[label].tree()]
        assert any('DeSotoGlass' in n for n in names) and any('DoorCard' in n for n in names),names
    parents={id(c):n for n in nodes.values() for c in n.children if c}
    pane_counts={'Front':14,'Rear':14,'DoorFL':3,'DoorFR':3,'RearLeft':4,'RearRight':4}
    for suffix,count in pane_counts.items():
        pane=next(s for s in shapes if s.name==('DeSotoGlass_'+suffix).encode())
        assert pane.data.num_triangles==count,(suffix,pane.data.num_triangles)
        assert not pane.skin_instance and not pane.flags&1,('glass must support visible rigid triangle picking',suffix)
        owner={'RearLeft':'DoorRL','RearRight':'DoorRR'}.get(suffix,suffix if suffix.startswith('Door') else 'Body')
        assert parents[id(pane)] is nodes[owner]
    bay=[]
    for shape in shapes:
        if not shape.name.startswith(b'DeSotoBay'):continue
        assert parents[id(shape)] is nodes['Body'],('bay attached to detachable part',shape.name)
        v=coordinates(shape,root);bay.extend(v[np.array(list(shape.data.get_triangles()))])
    bay=np.array(bay);bay_probes=0
    exterior=[]
    for shape in shapes:
        if not (shape.name.startswith(b'DeSotoBody') or shape.name==b'DeSotoCowlShelf') or shape.name.endswith(b'_Inner'):continue
        v=coordinates(shape,root);exterior.extend(v[np.array(list(shape.data.get_triangles()))])
    exterior=np.array(exterior)
    for vertex in np.unique(bay.reshape(-1,3),axis=0):
        hits=ray_hits(exterior,np.array((vertex[0],vertex[1],150)),np.array((0,0,-1)))
        if len(hits) and 150-hits.min()>60:
            assert vertex[2]<150-hits.min()+.05,('bay protrudes through exterior',vertex,150-hits.min())
    for x in np.linspace(80,195,24):
        for y in np.linspace(-63,63,27):
            hits=ray_hits(bay,np.array((x,y,85)),np.array((0,0,-1)))
            assert np.any(hits<65),('open engine bay floor',x,y)
            bay_probes+=1
    tub=[]
    for shape in shapes:
        if not shape.name.startswith(b'DeSotoBootTub'):continue
        assert parents[id(shape)] is nodes['Body']
        v=coordinates(shape,root);tub.extend(v[np.array(list(shape.data.get_triangles()))])
    tub=np.array(tub);boot_probes=0
    for x in np.linspace(-232,-157,16):
        for y in np.linspace(-56,56,24):
            hits=ray_hits(tub,np.array((x,y,85)),np.array((0,0,-1)))
            assert np.any(np.abs(hits-46)<.01),('open boot floor',x,y)
            boot_probes+=1
    for part in metadata['parts']:
        prop=load(ROOT/'mod/meshes'/part['path']);r=prop.roots[0]
        assert r.name.decode()==part['marker'] and isinstance(r,N.BSFadeNode)
        collision=r.collision_object.body
        assert collision.mass==part['mass'] and collision.motion_system==4 and collision.quality_type==3
        assert collision.havok_col_filter.layer==10 and collision.collision_response==1
        actual=[n for n in r.tree() if isinstance(n,N.NiTriShape)]
        assert len(actual)==part['shapes'] and not any(s.skin_instance for s in actual)
        pts=np.concatenate([coordinates(s,r) for s in actual])
        centre=np.array(part['pivot'])+np.array(part['center_offset'])
        assert np.allclose(pts.min(axis=0)+centre,part['minimum'],atol=.001)
        assert np.allclose(pts.max(axis=0)+centre,part['maximum'],atol=.001)
    wheel=nodes['SteeringWheel'];steering=next(s for s in wheel.tree() if getattr(s,'name',None)==b'DeSotoSteeringWheel')
    v=coordinates(steering,root)-np.array(metadata['wheel']['centre'])
    axis=np.array(metadata['wheel']['axis']);top=np.array(metadata['wheel']['top'])
    assert abs(np.dot(axis,top))<1e-6
    assert (v@top).max()>13.9 and np.abs(v@axis).max()<1.16
    #the top of the rim leans towards the bonnet, not the driver's lap
    upper=v[v@top>13]
    assert upper[:,0].mean()>3 and upper[:,2].mean()>12
    for side in (0,1):
        for kind in ('Brake','Reverse'):
            assert any(s.name==f'RearLampDead{side}{kind}'.encode() and s.flags&1 for s in shapes)
    tyres.SPECS['desoto']=('{wheel}_Geometry',.74)
    punctures=tyres.process('desoto',True)
    report=dict(passed=True,head_clearance=head_clearance(shapes,root),surfaces=surfaces,parts=metadata['parts'],punctures=punctures,
                glass_panels=pane_counts,engine_bay_probes=bay_probes,boot_floor_probes=boot_probes,
                steering_upper_forward=float(upper[:,0].mean()),steering_upper_height=float(upper[:,2].mean()))
    (WORK/'feature_validation.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report,indent=2))
if __name__=='__main__':main()
