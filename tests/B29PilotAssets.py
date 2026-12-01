"""Check the B-29 pilot's native fit and preservation of flight assets."""
import argparse
import configparser
import hashlib
import io
import json
from pathlib import Path
import sys
import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from build_b29_driver_kf import OUTPUT, SEQUENCE, FORM_ID, SEAT, GRIP, FOOT
from build_small_plane_driver_kf import SKELETON, DONOR, build, OUTPUT as SMALL_CLIP
from fit_b29_cabin import MODEL, PEDALS, PEDAL_SHIFT, install
from build_small_plane import components
from build_vertibird_onebody import load, find, NifFormat as N
from validate_motorcycle_rider_kf import animation_pose
from add_hopper_records import find_record, subrecords, top_groups, records
from view_audit_report import frame_depths, nearest


def angle(a,b):
    return float(np.degrees(np.arccos(np.clip(a@b/np.linalg.norm(a)/np.linalg.norm(b),-1,1))))


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--before',type=Path,required=True)
    args=parser.parse_args()
    skeleton=load(SKELETON)
    clip,donor=load(OUTPUT).roots[0],load(DONOR).roots[0]
    assert clip.name==SEQUENCE and clip.cycle_type==N.CycleType.CYCLELOOP and clip.stop_time==600
    links={b.get_node_name():b for b in clip.controlled_blocks}
    assert all(b.priority==90 for b in links.values())
    assert {b'Bip01 NonAccum',b'Bip01 Neck',b'Bip01 Neck1'}<=links.keys()
    changed={b'Bip01 NonAccum'}|{f'Bip01 {s} {b}'.encode() for s in 'LR'
        for b in ('UpperArm','Forearm','Hand','Thigh','Calf','Foot')}
    for a,b in zip(donor.controlled_blocks,clip.controlled_blocks):
        assert a.get_node_name()==b.get_node_name()
        assert a.interpolator.translation.as_list()==b.interpolator.translation.as_list()
        if a.get_node_name() not in changed:assert a.interpolator.get_hash()==b.interpolator.get_hash()
    pose=animation_pose(skeleton,clip)
    point=lambda n:np.array(pose(n.encode())[1])*[-1,-1,1]+SEAT
    pelvis,head=point('Bip01 Pelvis'),point('Bip01 Head');eye=head+[14,0,6]
    assert np.allclose(pelvis,(660,56.535,241.48),atol=.001)
    report={'eye':eye.tolist(),'limbs':{}}
    for side,sign in [('L',1),('R',-1)]:
        p=lambda n:point(f'Bip01 {side} {n}')
        elbow=angle(p('UpperArm')-p('Forearm'),p('Hand')-p('Forearm'))
        knee=angle(p('Thigh')-p('Calf'),p('Foot')-p('Calf'))
        wrist=angle(np.mean([p(f'Finger{i}') for i in range(1,5)],0)-p('Hand'),p('Hand')-p('Forearm'))
        assert 60<=elbow<=160 and 80<=knee<=155 and wrist<=25,(side,elbow,knee,wrist)
        assert np.allclose(p('Finger1'),pelvis+[GRIP[0],sign*GRIP[1],GRIP[2]],atol=.001)
        assert np.allclose(p('Foot'),pelvis+[FOOT[0],sign*FOOT[1],FOOT[2]],atol=.001)
        assert abs(p('Foot')[2]-p('Toe0')[2])<.001
        report['limbs'][side]=dict(elbow=elbow,knee=knee,wrist=wrist)
    live=None
    for filename in ('b29_onebody.nif','b29_wreck.nif'):
        before=load(args.before/filename).roots[0]
        data=load(MODEL.with_name(filename));after=data.roots[0]
        assert before.collision_object.get_hash()==after.collision_object.get_hash()
        for shape in before.tree():
            if isinstance(shape,N.NiTriBasedGeom) and shape.name not in (b'PlaneMesh_cockpit',b'PlaneMesh_glass'):
                assert find(after,shape.name.decode()).get_hash()==shape.get_hash(),shape.name
        a,b=find(before,'PlaneMesh_cockpit'),find(after,'PlaneMesh_cockpit')
        assert a.get_transform(find(before,'Body')).as_list()==N.Matrix44().as_list()
        groups=components(a)
        expected=np.array([v.as_list() for v in a.data.vertices])
        expected[[i for i,g in groups.items() if g in PEDALS]]+=PEDAL_SHIFT
        assert np.allclose(expected,[v.as_list() for v in b.data.vertices],atol=.0001)
        for field in ('normals','uv_sets','vertex_colors','tangents','bitangents'):
            assert getattr(a.data,field).get_hash()==getattr(b.data,field).get_hash()
        assert list(a.data.get_triangles())==list(b.data.get_triangles())
        ga,gb=find(before,'PlaneMesh_glass'),find(after,'PlaneMesh_glass')
        assert ga.data.get_hash()==gb.data.get_hash()
        assert [p.get_hash() for p in ga.properties]==[p.get_hash() for p in gb.properties if not isinstance(p,N.NiStencilProperty)]
        assert next(p.flags for p in gb.properties if isinstance(p,N.NiStencilProperty))==19840
        assert np.allclose(find(after,'PlaneSeat').translation.as_list(),SEAT,atol=.001)
        install(after);stream=io.BytesIO();data.write(stream)
        assert stream.getvalue()==MODEL.with_name(filename).read_bytes()
        if filename=='b29_onebody.nif':live=after
        print(filename,'preservation and idempotence passed',flush=True)
    frame=find(live,'RotControl')
    def triangles(shape):
        t=np.array(shape.get_transform(frame).as_list())
        v=np.array([v.as_list() for v in shape.data.vertices])@t[:3,:3]+t[3,:3]
        return v[np.array(list(shape.data.get_triangles()))]
    cabin=find(live,'PlaneMesh_cockpit');tris=triangles(cabin)
    down=np.array([[0.,0,-1.]])
    clearance=float(frame_depths(pelvis,down,tris)[0])
    assert 4<clearance<10,clearance
    opaque=np.concatenate([triangles(s) for s in frame.tree() if isinstance(s,N.NiTriBasedGeom)
        and not s.flags&1 and not any(w in s.name for w in (b'glass',b'Blur'))])
    glass=triangles(find(live,'PlaneMesh_glass'))
    forward=np.array([[1.,0,0]])
    gd=float(frame_depths(eye,forward,glass)[0]);od=float(frame_depths(eye,forward,opaque)[0])
    assert gd>15 and od>gd,(gd,od)
    for yaw in range(-180,181,15):
        a=np.radians(yaw);e=head+[14*np.cos(a),14*np.sin(a),6]
        assert nearest(e,opaque)>5,('eye near solid',yaw,nearest(e,opaque))
    ini=configparser.ConfigParser(interpolation=None);ini.read(ROOT/'config/NewVegasDrivables.ini');c=ini['Vehicle37']
    assert [c.getfloat('fDriverSeat'+a) for a in ('Fwd','Side','Z')]==list(SEAT)
    assert c['sDriverIdleID']=='24BA6E'
    for prefix,origin in [('fPassenger',(755,-56.5,170)),('fPassenger2',(810,0,158))]:
        assert np.allclose(np.array(SEAT)+[c.getfloat(prefix+a+'Offset') for a in ('Fwd','Side','Z')],origin)
    payload=(ROOT/'dist/New Vegas Drivables.esm').read_bytes()
    idle=dict(subrecords(find_record(payload,b'IDLE',FORM_ID)))
    assert idle[b'EDID']==b'DrvB29PilotIdle\0' and OUTPUT.name.encode() in idle[b'MODL']
    prior=(args.before/'New Vegas Drivables.esm').read_bytes()
    current={form:payload[start:end] for offset,size,_ in top_groups(payload) for start,end,_,form in records(payload,offset,size)}
    for offset,size,_ in top_groups(prior):
        for start,end,_,form in records(prior,offset,size):assert current[form]==prior[start:end],hex(form)
    protected=json.loads((args.before.parent/'protected.json').read_text())
    for path,sha in protected.items():assert hashlib.sha256(Path(path).read_bytes()).hexdigest()==sha,path
    rebuilt=args.before.parent/'smallplane-regression.kf';build(output=rebuilt)
    assert rebuilt.read_bytes()==SMALL_CLIP.read_bytes()
    report.update(cushion_clearance=clearance,glass_depth=gd,opaque_depth=od,protected_clips=len(protected))
    print(json.dumps(report,indent=2))


if __name__=='__main__':main()
