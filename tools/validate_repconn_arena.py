"""Ray-check the shipped Havok triangles, route and complete closed borders offline."""
import json
from pathlib import Path
import re
import sys

import numpy as np
from pyffi.formats.nif import NifFormat as N

from repconn_arena_geometry import Circuit, SAMPLES, HALF_WIDTH, WALL_HEIGHT, CENTER, tile_files, tile_origin

ROOT=Path(__file__).resolve().parents[1]


def main():
    scale=float(re.search(r'kGameUnitsPerPosition = ([\d.]+)f',
                          (ROOT/'dynamics/HavokUnits.h').read_text())[1])
    blocks,parts,mopp=[],[],0
    for path,key in tile_files(ROOT/'mod/meshes/drivables/repconn_arena'):
        data=N.Data()
        with path.open('rb') as f: data.read(f)
        tile=list(data.get_global_iterator()); blocks+=tile
        bodies=[b for b in tile if isinstance(b,N.bhkRigidBody)]
        assert len(bodies)==1,path
        body=bodies[0]
        assert int(body.havok_col_filter.layer)==1 and int(body.motion_system)==7 and body.mass==0
        assert int(body.quality_type)==1 and isinstance(body.shape,N.bhkMoppBvTreeShape)
        assert body.shape.mopp_data_size>0
        assert all(abs(getattr(body.translation,a))<1e-5 for a in 'xyz')
        assert all(abs(getattr(body.rotation,a))<1e-5 for a in 'xyz') and abs(body.rotation.w-1)<1e-5
        mopp+=body.shape.mopp_data_size
        collision=body.shape.shape.data
        vertices=np.array([v.as_list() for v in collision.vertices])*scale+tile_origin(key)-CENTER
        parts.append(vertices[np.array([[t.triangle.v_1,t.triangle.v_2,t.triangle.v_3] for t in collision.triangles])])
    assert len(parts)==16
    tri=np.concatenate(parts)
    a=tri[:,0];ab=tri[:,1]-a;ac=tri[:,2]-a
    cross=np.cross(ab,ac);area=np.linalg.norm(cross,axis=1)
    assert area.min()>.01,'degenerate collision triangle'
    normals=cross/area[:,None]

    def ray(origin,direction,limit):
        h=np.cross(np.broadcast_to(direction,ac.shape),ac)
        determinant=np.einsum('ij,ij->i',ab,h)
        inv=np.divide(1.,determinant,out=np.zeros_like(determinant),where=np.abs(determinant)>1e-8)
        delta=origin-a
        u=np.einsum('ij,ij->i',delta,h)*inv
        q=np.cross(delta,ab)
        v=q@direction*inv
        t=np.einsum('ij,ij->i',ac,q)*inv
        hit=(np.abs(determinant)>1e-8)&(u>=-1e-5)&(v>=-1e-5)&(u+v<=1.00001)&(t>=0)&(t<=limit)
        ids=np.flatnonzero(hit)
        if not len(ids): return None,None
        index=ids[np.argmin(t[ids])]
        return t[index],normals[index]

    c=Circuit();max_error=0;min_wall_dot=1
    for i in range(SAMPLES):
        distance=(i+.5)*c.length/SAMPLES
        for lateral in (-270,0,270):
            expected=c.at(distance,lateral)
            t,normal=ray(expected+[0,0,25],np.array([0.,0.,-1.]),50)
            assert t is not None,(i,lateral,'missing floor')
            max_error=max(max_error,abs(t-25))
            #the draped lane interpolation must stay within the kart's two-unit wheel travel
            assert abs(t-25)<2 and normal[2]>.9,(i,lateral,t,normal)
        for side in (-1,1):
            direction=(c.right[i]+c.right[i+1])/2*side
            direction/=np.linalg.norm(direction)
            t,normal=ray(c.at(distance)+[0,0,105],direction,HALF_WIDTH+20)
            assert t is not None and abs(t-HALF_WIDTH)<1,(i,side,'open border',t)
            inward=-normal@direction; min_wall_dot=min(min_wall_dot,inward)
            assert inward>.98,(i,side,'inverted wall',normal)
    route=(ROOT/'mod/config/drivables/races/repconn_arena.txt').read_text().splitlines()
    actual=np.array([[float(v) for v in line.split()[1:]] for line in route if line.startswith('point ')])
    assert np.max(abs(actual-c.p[:-1]-CENTER))<.001
    assert c.p[0,2]-c.p[SAMPLES//2,2]>900
    #the lower crossing occurs at pi, which is not halfway along the unequal lobes
    lower=np.array([0.,0.,230.])
    t,_=ray(lower+[0,0,100],np.array([0.,0.,1.]),1600)
    assert t is not None and t>1000,('underpass obstructed',t)
    for block in blocks:
        if isinstance(block,N.BSShaderTextureSet):
            for texture in block.textures:
                if texture: assert (ROOT/'mod'/texture.decode().replace('\\','/')).is_file(),texture
    result=dict(length_metres=c.length/70,elevation_metres=float(np.ptp(c.p[:,2]))/70,
                max_grade_percent=float(np.max(abs(np.diff(c.p[:,2])))/(c.length/SAMPLES)*100),
                bank_degrees=[float(np.degrees(c.bank).min()),float(np.degrees(c.bank).max())],
                collision_triangles=len(tri),mopp_bytes=mopp,
                floor_samples=SAMPLES*3,wall_samples=SAMPLES*2,max_floor_error=float(max_error),
                min_inward_wall_dot=float(min_wall_dot),underpass_clearance=float(t+100))
    path=ROOT/'build/repconn_arena/validation.json'
    path.write_text(json.dumps(result,indent=2)+'\n')
    print(json.dumps(result,indent=2))


if __name__=='__main__': main()
