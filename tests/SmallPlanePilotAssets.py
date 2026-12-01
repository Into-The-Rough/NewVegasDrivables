"""Check the pilot fit, cabin visibility and preserved aircraft systems."""
import argparse
from collections import Counter
import hashlib
import io
import json
from pathlib import Path
import sys
import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from build_small_plane_driver_kf import DONOR,OUTPUT,SKELETON,SEQUENCE,FORM_ID,SEAT
from fit_small_plane_cabin import MODEL,WINDOWS,install
from build_vertibird_onebody import load,find,NifFormat as N
from validate_motorcycle_rider_kf import animation_pose
from add_hopper_records import find_record,subrecords,top_groups,records
from view_audit_report import frame_depths,nearest


def angle(a,b):
    return float(np.degrees(np.arccos(np.clip(np.dot(a,b)/np.linalg.norm(a)/np.linalg.norm(b),-1,1))))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--before',type=Path)
    args = parser.parse_args()
    donor,clip = load(DONOR).roots[0],load(OUTPUT).roots[0]
    assert clip.name == SEQUENCE and clip.cycle_type == N.CycleType.CYCLELOOP
    assert clip.stop_time == 600
    links = {b.get_node_name():b for b in clip.controlled_blocks}
    assert all(b.priority == 90 for b in links.values())
    assert {b'Bip01 NonAccum',b'Bip01 Neck',b'Bip01 Neck1'} <= links.keys()
    assert list(links) == [b.get_node_name() for b in donor.controlled_blocks]
    changed = {b'Bip01 NonAccum'}|{f'Bip01 {s} {b}'.encode() for s in 'LR'
        for b in ('UpperArm','Forearm','Hand','Thigh','Calf','Foot')}
    for a,b in zip(donor.controlled_blocks,clip.controlled_blocks):
        assert a.interpolator.translation.as_list() == b.interpolator.translation.as_list()
        assert a.interpolator.scale == b.interpolator.scale
        if a.get_node_name() not in changed:
            assert a.interpolator.get_hash() == b.interpolator.get_hash()
        for q in [b.interpolator.rotation]+[k.value for k in b.interpolator.data.quaternion_keys]:
            assert abs(np.linalg.norm((q.x,q.y,q.z,q.w))-1) < 1e-6
    skeleton = load(SKELETON)
    pose,old = animation_pose(skeleton,clip),animation_pose(skeleton,donor)
    point = lambda n: np.array(pose(n.encode())[1])*[-1,-1,1]+SEAT
    pelvis,head = point('Bip01 Pelvis'),point('Bip01 Head')
    assert np.allclose(pelvis,(136,18,130),atol=.001)
    eye = head+(14,0,6)
    assert np.allclose(eye,(174.0911,18,174.4199),atol=.001)
    report = {'eye':eye.tolist(),'limbs':{}}
    for side,sign in [('L',1),('R',-1)]:
        p = lambda n: point(f'Bip01 {side} {n}')
        elbow = angle(p('UpperArm')-p('Forearm'),p('Hand')-p('Forearm'))
        knee = angle(p('Thigh')-p('Calf'),p('Foot')-p('Calf'))
        wrist = angle(np.mean([p(f'Finger{i}') for i in range(1,5)],axis=0)-p('Hand'),p('Hand')-p('Forearm'))
        assert 60<=elbow<=160 and 80<=knee<=155 and wrist<=25,(side,elbow,knee,wrist)
        assert np.linalg.norm(p('Finger1')-(190,18+sign*14,157)) < .001
        assert np.linalg.norm(p('Foot')-(171,18+sign*12,107)) < .001
        assert abs(p('Foot')[2]-p('Toe0')[2]) < .001
        for a,b in [('UpperArm','Forearm'),('Forearm','Hand'),('Thigh','Calf'),('Calf','Foot')]:
            length = np.linalg.norm(np.array(old(f'Bip01 {side} {a}'.encode())[1])-old(f'Bip01 {side} {b}'.encode())[1])
            assert abs(np.linalg.norm(p(a)-p(b))-length) < .001
        report['limbs'][side] = dict(elbow=elbow,knee=knee,wrist=wrist)
    data = load(MODEL)
    root = data.roots[0]
    frame = find(root,'RotControl')
    def tris(shape):
        matrix = shape.get_transform(frame)
        v = np.array([(v*matrix).as_list() for v in shape.data.vertices])
        return v[np.array(list(shape.data.get_triangles()))]
    seat = find(root,'PlanePilotSeat')
    assert abs(pelvis[2]-tris(seat)[:,:,2].max()-6) < .001
    assert np.allclose(find(root,'PlaneSeat').translation.as_list(),SEAT,atol=.001)
    panes = [find(root,'PlaneGlass'+name) for name in WINDOWS]
    for pane in panes:
        assert next(p.flags for p in pane.properties if isinstance(p,N.NiStencilProperty)) == 19840
        assert next(p.flags for p in pane.properties if isinstance(p,N.NiAlphaProperty))&1
    parts = [s for s in frame.tree() if isinstance(s,N.NiTriBasedGeom) and not s.flags&1
        and not any(w in s.name for w in (b'Glass',b'PlaneFace',b'PlaneNeedle',b'PlaneDialHub'))]
    opaque = np.concatenate([tris(s) for s in parts])
    glass = np.concatenate([tris(s) for s in panes])
    front = np.array([[1.,0,0]])
    glass_depth = frame_depths(eye,front,glass)[0]
    assert 8 < glass_depth < 30
    assert frame_depths(eye,front,opaque)[0] > glass_depth+10
    lower = tris(find(root,'PlaneLowerCabin'))
    normals = np.cross(lower[:,1]-lower[:,0],lower[:,2]-lower[:,0])
    assert np.isfinite(normals).all() and (np.linalg.norm(normals,axis=1)>.001).all()
    assert ((normals*(np.array((150,0,140))-lower.mean(axis=1))).sum(axis=1)>0).all()
    facing = (np.cross(opaque[:,1]-opaque[:,0],opaque[:,2]-opaque[:,0])*(eye-opaque[:,0])).sum(axis=1)>0
    for yaw in range(-180,181,15):
        a = np.radians(yaw)
        d = np.array([[.5*np.cos(a),.5*np.sin(a),-np.sqrt(.75)]])
        assert frame_depths(eye,d,opaque[facing])[0] < 140, ('open footwell',yaw)
    for yaw in range(-180,181,15):
        a = np.radians(yaw)
        moved_eye = head+(14*np.cos(a),14*np.sin(a),6)
        assert nearest(moved_eye,opaque)>6, ('head look clearance',yaw)
    payload = (ROOT/'dist/New Vegas Drivables.esm').read_bytes()
    idle = dict(subrecords(find_record(payload,b'IDLE',FORM_ID)))
    assert idle[b'EDID'] == b'DrvSmallPlanePilotIdle\0'
    assert idle[b'MODL'].decode().rstrip('\0').lower().endswith(OUTPUT.name.lower())
    ini = (ROOT/'config/NewVegasDrivables.ini').read_text().split('[Vehicle36]')[1].split('[Vehicle37]')[0]
    values = dict(line.split('=',1) for line in ini.splitlines() if '=' in line and not line.startswith(';'))
    assert values['sDriverIdleID']=='24BA6D'
    assert [float(values['fDriverSeat'+axis]) for axis in ('Fwd','Side','Z')] == list(SEAT)
    assert np.allclose([float(values['fDriverSeat'+a])+float(values['fPassenger'+b+'Offset'])
        for a,b in [('Fwd','Fwd'),('Side','Side'),('Z','Z')]],(150,-23,70))
    install(root)
    stream = io.BytesIO();data.write(stream)
    assert stream.getvalue() == MODEL.read_bytes()
    if args.before:
        for filename in ('smallplane_onebody.nif','smallplane_wreck.nif'):
            before = load(args.before/filename).roots[0]
            after = load(MODEL.with_name(filename)).roots[0]
            assert before.collision_object.get_hash() == after.collision_object.get_hash()
            allowed = {b'PlaneMesh_body',b'PlanePilotSeat',b'PlanePilotBack',b'PlaneControlColumn',b'PlaneYoke'}
            for shape in before.tree():
                if isinstance(shape,N.NiTriBasedGeom) and shape.name not in allowed:
                    assert find(after,shape.name.decode()).get_hash()==shape.get_hash(),shape.name
            old_shell,new_shell = find(before,'PlaneMesh_body'),find(after,'PlaneMesh_body')
            for field in ('vertices','normals','uv_sets','vertex_colors','tangents','bitangents'):
                assert getattr(old_shell.data,field).get_hash()==getattr(new_shell.data,field).get_hash()
            removed = {i for ids in WINDOWS.values() for i in ids}
            expected = [tuple(t) for i,t in enumerate(old_shell.data.get_triangles()) if i not in removed]
            assert Counter(new_shell.data.get_triangles()) == Counter(expected)
        prior = (args.before/'New Vegas Drivables.esm').read_bytes()
        current = {form:payload[start:end] for offset,size,_ in top_groups(payload)
            for start,end,signature,form in records(payload,offset,size)}
        for offset,size,_ in top_groups(prior):
            for start,end,signature,form in records(prior,offset,size):
                assert current[form] == prior[start:end],hex(form)
        protected = json.loads((args.before.parent/'protected.json').read_text())
        for path,sha in protected.items():
            assert hashlib.sha256(Path(path).read_bytes()).hexdigest()==sha,path
        report['protected_clips'] = len(protected)
    report['window_depth'] = float(glass_depth)
    print(json.dumps(report,indent=2))


if __name__ == '__main__':
    main()
