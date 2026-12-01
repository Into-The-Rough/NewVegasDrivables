"""Transfer the fitted stirrup geometry while retaining native skin/topology."""
import hashlib
import json
from collections import defaultdict
from pathlib import Path
from horse_motion_sources import SOURCE

import numpy as np
from pyffi.formats.nif import NifFormat
from validate_hap_rider_kf import load_nif

ROOT=Path(__file__).resolve().parents[1]
WORK=ROOT/'build/horse-motion-implementation'


def update_saddle(shape, offsets):
    geometry=shape.data
    original=np.array([(v.x,v.y,v.z) for v in geometry.vertices])
    normals=np.array([(v.x,v.y,v.z) for v in geometry.normals])
    positions=original.copy()
    for i,position in enumerate(original):
        key=tuple(round(float(v),3) for v in position)
        assert key in offsets, 'saddle topology differs from fitted input'
        positions[i]+=offsets[key]
    triangles=np.array(geometry.get_triangles())
    accumulated=np.zeros_like(positions)
    a,b,c=(positions[triangles[:,i]] for i in range(3))
    faces=np.cross(b-a,c-a)
    moved=np.linalg.norm(positions-original,axis=1)>.001
    affected=set(triangles[np.any(moved[triangles],axis=1)].ravel())
    for column in range(3):
        np.add.at(accumulated,triangles[:,column],faces)
    seams=defaultdict(list)
    for i,(position,normal) in enumerate(zip(original,normals)):
        seams[tuple(np.round(position,3))+tuple(np.round(normal,3))].append(i)
    for indices in seams.values():
        if not affected.intersection(indices):
            accumulated[indices]=normals[indices]
            continue
        total=accumulated[indices].sum(axis=0)
        length=np.linalg.norm(total)
        if length>1e-10:
            accumulated[indices]=total/length
        else:
            accumulated[indices]=normals[indices]
    for vertex,normal,position,direction in zip(geometry.vertices,geometry.normals,positions,accumulated):
        vertex.x,vertex.y,vertex.z=position
        normal.x,normal.y,normal.z=direction
    geometry.update_center_radius()
    shape.update_skin_center_radius()
    shape.update_tangent_space()
    return int(np.count_nonzero(moved))


def main():
    before=json.loads((WORK/'canter/saddle-base.json').read_text())
    after=json.loads((WORK/'canter/saddle-vertices.json').read_text())
    offsets={}
    for old,new in zip(before,after):
        key=tuple(round(v,3) for v in old)
        delta=np.array(new)-old
        if key in offsets:
            assert np.linalg.norm(offsets[key]-delta)<.001, 'coincident vertices require different deformation'
        offsets[key]=delta
    reports=[]
    source=SOURCE/'meshes/drivables/hap_horse'
    for path in sorted(source.glob('horse_creature*.nif')):
        data=load_nif(path)
        saddles=[b for b in data.get_global_iterator() if isinstance(b,NifFormat.NiGeometry) and b.name==b'Saddle']
        assert len(saddles)==1
        changed=update_saddle(saddles[0],offsets)
        output=WORK/'staged'/path.relative_to(SOURCE)
        output.parent.mkdir(parents=True,exist_ok=True)
        with output.open('wb') as stream:
            data.write(stream)
        reports.append({'path':path.name,'changed_vertices':changed,'sha256':hashlib.sha256(output.read_bytes()).hexdigest()})
    (WORK/'tack-export.json').write_text(json.dumps(reports,indent=2)+'\n')
    print('exported fitted tack for',len(reports),'horse coats')


if __name__=='__main__':
    main()
