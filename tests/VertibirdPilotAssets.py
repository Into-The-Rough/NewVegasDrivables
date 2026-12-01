"""Validate the Vertibird pilot, canopy and preserved flight shell."""
from collections import Counter
import argparse
import json
from pathlib import Path
import sys
import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from build_vertibird_driver_kf import DONOR, OUTPUT, SKELETON, SEQUENCE, FORM_ID
from build_vertibird_cockpit import MODEL, WINDOW_TRIANGLES
from build_vertibird_onebody import load, find, NifFormat as N
from validate_motorcycle_rider_kf import animation_pose, check_structure
from add_hopper_records import find_record, subrecords, top_groups, records
from view_audit_report import nearest, frame_depths


def angle(a, b):
    return float(np.degrees(np.arccos(np.clip(np.dot(a,b)/(np.linalg.norm(a)*np.linalg.norm(b)), -1, 1))))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--before', type=Path)
    parser.add_argument('--model', type=Path, default=MODEL)
    parser.add_argument('--black-glass', action='store_true')
    args = parser.parse_args()
    donor, clip = load(DONOR).roots[0], load(OUTPUT).roots[0]
    links = {b.get_node_name(): b for b in clip.controlled_blocks}
    root_link = links[b'Bip01 NonAccum']
    assert root_link.priority == 90
    root_link.priority = 0
    check_structure(clip, SEQUENCE, 600, [b.get_node_name() for b in donor.controlled_blocks])
    root_link.priority = 90
    changed = {b'Bip01 Spine'} | {f'Bip01 {s} {p}'.encode() for s in 'LR'
        for p in ('Clavicle','UpperArm','Forearm','Hand','Foot')}
    for a, b in zip(donor.controlled_blocks, clip.controlled_blocks):
        if a.get_node_name() not in changed:
            assert a.interpolator.get_hash() == b.interpolator.get_hash()
        else:
            assert a.interpolator.translation.as_list() == b.interpolator.translation.as_list()
            assert a.interpolator.scale == b.interpolator.scale
    skeleton = load(SKELETON)
    pose, old = animation_pose(skeleton, clip), animation_pose(skeleton, donor)
    def point(name):
        raw = np.array(pose(name.encode())[1])
        return np.array((raw[1]+45, -raw[0]+65, raw[2]+134.8))
    eye = point('Bip01 Head')+(14,0,6)
    assert np.allclose(point('Bip01 Pelvis'), (45,65,209), atol=.01)
    report = {'eye':eye.tolist(), 'limbs':{}}
    for side, sign in [('L',1),('R',-1)]:
        p = {n:point(f'Bip01 {side} {n}') for n in ('UpperArm','Forearm','Hand','Finger1','Thigh','Calf','Foot','Toe0')}
        elbow = angle(p['UpperArm']-p['Forearm'],p['Hand']-p['Forearm'])
        knee = angle(p['Thigh']-p['Calf'],p['Foot']-p['Calf'])
        axis = np.mean([point(f'Bip01 {side} Finger{i}') for i in range(1,5)],axis=0)-p['Hand']
        wrist = angle(axis,p['Hand']-p['Forearm'])
        assert 60 <= elbow <= 160 and 80 <= knee <= 155 and wrist <= 25
        assert np.linalg.norm(p['Finger1']-(104,65+sign*26,227)) < .01
        assert abs(p['Toe0'][2]-p['Foot'][2]) < .001
        for a,b in [('UpperArm','Forearm'),('Forearm','Hand'),('Thigh','Calf'),('Calf','Foot')]:
            length = np.linalg.norm(np.array(old(f'Bip01 {side} {a}'.encode())[1])-old(f'Bip01 {side} {b}'.encode())[1])
            assert abs(np.linalg.norm(p[a]-p[b])-length) < .001
        report['limbs'][side] = {'elbow':elbow,'knee':knee,'wrist':wrist}
    data = load(args.model)
    root = data.roots[0]
    frame, cockpit = find(root,'RotControl'), find(root,'VertibirdCockpit')
    assert cockpit
    shapes = [b for b in cockpit.tree() if isinstance(b,N.NiTriBasedGeom)]
    shaders = [p for b in shapes for p in b.properties if isinstance(p,N.BSShaderPPLightingProperty)]
    assert len(set(map(id,shaders))) == len(shaders)
    panes = [find(root,'VertibirdGlass'+s) for s in 'LR']
    glass_donor = find(load(ROOT/'mod/meshes/drivables/old_rusty_car/old_rusty_car_onebody.nif').roots[0], 'OldRustyGlass')
    donor_shader = next(p for p in glass_donor.properties if isinstance(p,N.BSShaderPPLightingProperty))
    donor_shader.texture_set.textures[0] = b'textures\\drivables\\vertibird\\cockpit_glass_tinted_d.dds'
    for pane in panes:
        assert not pane.flags & 1 and pane.skin_instance is None
        assert len(list(pane.data.get_triangles())) == 8
        assert next(p.flags for p in pane.properties if isinstance(p,N.NiStencilProperty)) == 19840
        assert [p.get_hash() for p in pane.properties] == [p.get_hash() for p in glass_donor.properties], 'confirmed fleet glass material changed'
        opacity = next(p.alpha for p in pane.properties if isinstance(p,N.NiMaterialProperty))
        shader = next(p for p in pane.properties if isinstance(p,N.BSShaderPPLightingProperty))
        path = ROOT/'mod'/shader.texture_set.textures[0].decode().replace('\\','/')
        image = Image.open(path).convert('RGBA')
        low, high = image.getchannel('A').getextrema()
        if args.black_glass:
            assert opacity == 1 and image.getextrema() == ((0,0), (0,0), (0,0), (255,255)), 'diagnostic glass must be opaque black'
        else:
            assert .65 <= opacity * low / 255 <= opacity * high / 255 <= .75, 'smoked glazing too faint or opaque'
        uvs = np.array([uv.as_list() for uv in pane.data.uv_sets[0]])
        assert np.isfinite(uvs).all() and np.allclose(uvs.min(axis=0), (0, 0)) and np.allclose(uvs.max(axis=0), (1, 1))
        triangles_uv = uvs[np.array(list(pane.data.get_triangles()))]
        edges = triangles_uv[:,1:] - triangles_uv[:,:1]
        assert (abs(edges[:,0,0]*edges[:,1,1] - edges[:,0,1]*edges[:,1,0]) > 1e-8).all()
        assert next(p.flags for p in pane.properties if isinstance(p,N.NiAlphaProperty)) & 1
    def triangles(shape):
        v = np.array([p.as_list()+[1] for p in shape.data.vertices])
        v = (v @ np.array(shape.get_transform(frame).as_list()))[:,:3]
        return v[np.array(list(shape.data.get_triangles()))]
    opaque = np.concatenate([triangles(s) for s in frame.tree()
        if isinstance(s,N.NiTriBasedGeom) and s.data and not s.name.startswith(b'VertibirdGlass')
        and not any(w in s.name for w in (b'Rotor',b'Spray',b'Searchlight',b'PropBlur'))])
    assert nearest(eye,opaque) > 10
    glass = np.concatenate([triangles(s) for s in panes])
    glass_depth = float(frame_depths(eye,np.array([[1.,0,0]]),glass)[0])
    metal_depth = float(frame_depths(eye,np.array([[1.,0,0]]),opaque)[0])
    assert 10 < glass_depth < 80 and metal_depth > glass_depth+20
    shell = find(root,'VertibirdCabinShell')
    shell_triangles = triangles(shell)
    normals = np.cross(shell_triangles[:,1]-shell_triangles[:,0], shell_triangles[:,2]-shell_triangles[:,0])
    assert np.isfinite([n.as_list() for n in shell.data.normals]).all()
    assert (np.linalg.norm(normals,axis=1) > .01).all()
    assert ((normals*(np.array((65,0,220))-shell_triangles.mean(axis=1))).sum(axis=1) > 0).all()
    floor = shell_triangles[np.all(np.abs(shell_triangles[:,:,2]-165)<.001,axis=1)]
    for x in (0,40,80,110):
        for y in (-95,-65,0,65,95):
            depth = frame_depths(np.array((x,y,200.)), np.array([[0.,0,-1]]),floor)[0]
            assert abs(depth-35) < .001, ('floor gap',x,y,depth)
    facing = (np.cross(opaque[:,1]-opaque[:,0],opaque[:,2]-opaque[:,0])*(eye-opaque[:,0])).sum(axis=1)>0
    solid = opaque[facing]
    views = [(yaw,pitch) for yaw in range(-180,181,10) for pitch in (-85,-65,-45)]
    views += [(yaw,pitch) for yaw in range(140,221,10) for pitch in (-30,0,30)]
    for yaw,pitch in views:
        a,b = np.radians((yaw,pitch))
        direction = np.array([[np.cos(a)*np.cos(b),np.sin(a)*np.cos(b),np.sin(b)]])
        depth = frame_depths(eye,direction,solid)[0]
        assert depth < 200, ('open cabin',yaw,pitch,depth)
    for yaw in range(-20,21,10):
        for pitch in (-10,0,10):
            a,b = np.radians((yaw,pitch))
            direction = np.array([[np.cos(a)*np.cos(b),np.sin(a)*np.cos(b),np.sin(b)]])
            pane_depth = frame_depths(eye,direction,glass)[0]
            assert pane_depth < 80 and frame_depths(eye,direction,solid)[0] > pane_depth+20
    report['enclosure_rays'] = len(views)
    seat = find(root,'VertibirdPilotAnchor')
    assert np.allclose(seat.translation.as_list(), (45,65,134.8), atol=.001)
    payload = (ROOT/'dist/New Vegas Drivables.esm').read_bytes()
    record = dict(subrecords(find_record(payload,b'IDLE',FORM_ID)))
    assert record[b'EDID'] == b'DrvVertibirdPilotIdle\0'
    assert record[b'MODL'].decode().rstrip('\0').lower().endswith(OUTPUT.name.lower())
    ini = (ROOT/'config/NewVegasDrivables.ini').read_text().split('[Vehicle20]')[1].split('[Vehicle21]')[0]
    for line in ('sBodyIdleID=24BA6C','fDriverSeatFwd=45','fDriverSeatSide=65','fDriverSeatZ=134.8'):
        assert line in ini
    values = dict(line.split('=',1) for line in ini.splitlines() if '=' in line and not line.startswith(';'))
    passenger = [float(values['fDriverSeat'+a])+float(values['fPassenger'+b+'Offset'])
        for a,b in [('Fwd','Fwd'),('Side','Side'),('Z','Z')]]
    assert np.allclose(passenger,(-10,45,93))
    if args.before:
        before = load(args.before/'vertibird_onebody.nif')
        a,b = before.roots[0],root
        assert a.collision_object.get_hash() == b.collision_object.get_hash()
        previous = find(a,'ModelSwapNode:1')
        current = find(b,'ModelSwapNode:1')
        expected = [t for i,t in enumerate(previous.data.get_triangles()) if i not in WINDOW_TRIANGLES]
        def oriented_faces(faces):
            return Counter(min(tuple(t), tuple(t[1:])+tuple(t[:1]), tuple(t[2:])+tuple(t[:2])) for t in faces)
        assert oriented_faces(current.data.get_triangles()) == oriented_faces(expected)
        for old_shape in a.tree():
            if isinstance(old_shape,N.NiTriBasedGeom) and old_shape.name != b'ModelSwapNode:1':
                new_shape = find(b,old_shape.name.decode())
                assert new_shape.get_hash() == old_shape.get_hash(),old_shape.name
        old_payload = (args.before/'New Vegas Drivables.esm').read_bytes()
        live_records = {form: payload[start:end] for offset,size,_ in top_groups(payload)
            for start,end,signature,form in records(payload,offset,size)}
        for offset,size,_ in top_groups(old_payload):
            for start,end,signature,form in records(old_payload,offset,size):
                assert live_records[form] == old_payload[start:end],hex(form)
    report['window_depth'] = glass_depth
    report['nearest_solid'] = nearest(eye,opaque)
    print(json.dumps(report,indent=2))


if __name__ == '__main__':
    main()
