"""Check Corvega/truck seating and the scope of Corvega's recessed cabin floor."""

import argparse
from pathlib import Path
import sys
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
from build_basic_car_interiors import N, load, SPECS, seats, without_seats
from build_old_rusty_interior import DONOR
from OldRustyInteriorAssets import points, support_height
from build_flatbed_controls import PARTS as TRUCK_CONTROLS


def check(vehicle, path, baseline):
    root = load(path).roots[0]
    old = load(baseline).roots[0]
    spec = SPECS[vehicle]
    if vehicle == 'corvega':
        body = next(s for s in root.tree() if getattr(s,'name',b'') in (b'CorvegaBodyBody_Body',b'CorvegaBodyBody'))
        original = next(s for s in old.tree() if getattr(s,'name',b'') == body.name)
        before, after = points(original,old), points(body,root)
        changed = np.linalg.norm(after-before,axis=1) > .001
        assert changed.sum() == (20 if body.name.endswith(b'_Body') else 14)
        assert np.allclose(after[changed]-before[changed], (0,0,-20), atol=.0001)
        assert np.all(np.abs(before[changed,2]-40.3) < .03)
        assert before[changed,0].min() > -40 and before[changed,0].max() < 67
        assert np.abs(before[changed,1]).max() < 69
        triangles = np.array(body.data.get_triangles())
        a = np.cross(before[triangles[:,1]]-before[triangles[:,0]],before[triangles[:,2]]-before[triangles[:,0]])
        b = np.cross(after[triangles[:,1]]-after[triangles[:,0]],after[triangles[:,2]]-after[triangles[:,0]])
        valid = np.linalg.norm(a,axis=1) > 1e-7
        assert np.all(np.sum(a[valid]*b[valid],axis=1) > 0)
        affected = np.unique(triangles[np.any(changed[triangles],axis=1)])
        arrays = ('vertices','normals','tangents','bitangents')
        for field in arrays:
            values = np.array([v.as_list() for v in getattr(body.data,field)])
            previous = np.array([v.as_list() for v in getattr(original.data,field)])
            assert np.isfinite(values).all()
            assert np.array_equal(np.delete(values,affected,axis=0), np.delete(previous,affected,axis=0))
            if field != 'vertices':
                assert np.allclose(np.linalg.norm(values,axis=1),np.linalg.norm(previous,axis=1),atol=1e-5)
        for side in (-38,38):
            assert 20.2 < support_height(after,triangles,(-5,side,60)) < 20.4
        #temporarily restore only the allowed arrays to compare every remaining serialized field
        data = body.data
        for field in arrays:
            for destination, source in zip(getattr(data,field),getattr(original.data,field)):
                destination.x,destination.y,destination.z = source.as_list()
        assert data.get_hash() == original.data.get_hash()
        retained = (*spec['seats'], 'CorvegaCabinSills')
        assert without_seats(root,retained) == without_seats(old,retained)
        root = load(path).roots[0]
    else:
        fitted = (*spec['seats'], *TRUCK_CONTROLS)
        assert without_seats(root,fitted) == without_seats(old,fitted)
    found = seats(root,spec['seats'])
    assert len(found) == 1
    seat = found[0]
    owner = next((n for n in root.tree() if isinstance(n,N.NiNode) and n.name == b'Body'),root)
    assert seat in owner.children and not seat.skin_instance and not seat.controller and not seat.collision_object
    assert not seat.flags & 1
    shader = next(p for p in seat.properties if isinstance(p,N.BSShaderPPLightingProperty))
    assert not shader.shader_flags.sf_skinned
    geometry = [s for s in root.tree() if isinstance(s,N.NiGeometry)]
    assert sum(any(p is shader for p in s.properties) for s in geometry) == 1
    donor = load(DONOR).roots[0]
    source = next(n for n in donor.tree() if getattr(n,'name',b'') == b'DeathCarSeatRear')
    assert list(seat.data.get_triangles()) == list(source.data.get_triangles())
    assert seat.data.uv_sets.get_hash() == source.data.uv_sets.get_hash()
    v = points(seat,root)
    assert np.isfinite(v).all() and abs(v[:,2].min()-spec['floor']) < .001
    normals = np.array([n.as_list() for n in seat.data.normals])
    assert np.isfinite(normals).all() and np.allclose(np.linalg.norm(normals,axis=1),1,atol=.0001)
    local = np.array([p.as_list() for p in seat.data.vertices])
    assert np.linalg.norm(local-np.array(seat.data.center.as_list()),axis=1).max() <= seat.data.radius+.0001
    x, side, z = (-5,38,36.8496) if vehicle == 'corvega' else (105,55,166.8496)
    for y in (-side,side):
        for offset in (0,14.343):
            point = (x+offset,y,z)
            height = support_height(v,seat.data.get_triangles(),point)
            assert 3 < z-height < 9, (point,height)
    for hinge_name,side in ((b'DoorFL',1),(b'DoorFR',-1)):
        hinge = next((n for n in root.tree() if isinstance(n,N.NiNode) and n.name == hinge_name),None)
        if not hinge:
            continue
        door = [points(s,root) for s in hinge.tree() if isinstance(s,N.NiGeometry) and not s.flags & 1]
        door = np.concatenate(door)
        door = door[(door[:,2] >= v[:,2].min()) & (door[:,2] <= v[:,2].max())]
        assert len(door)
        origin = np.array(hinge.get_transform(root).as_list()[3][:3])
        for angle in range(0,91,5):
            a = np.deg2rad(-side*angle)
            rotation = np.array(((np.cos(a),-np.sin(a),0),(np.sin(a),np.cos(a),0),(0,0,1)))
            swung = (door-origin)@rotation.T+origin
            assert (swung[:,1]*side).min()-(v[:,1]*side).max() > 1, (hinge_name,angle)
    print(path.name,'PASS: supported seats, door clearance, private shaders, preserved car and scoped floor recess')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('vehicle',choices=SPECS)
    parser.add_argument('--model',type=Path,required=True)
    parser.add_argument('--baseline',type=Path,required=True)
    args = parser.parse_args()
    check(args.vehicle,args.model,args.baseline)
