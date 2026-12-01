"""Measure fleet grass exclusion footprints in each onebody model's root frame."""
import hashlib
import json
import numpy as np
from prepare_deformation_fleet import ROOT, SHELLS, DOORS, N, load, shell_shapes
from car_driver_profiles import CAR_DRIVER_PROFILES
from make_esp import write_atomic

WORK=ROOT/'build/grass_fleet_20260913'
#tracked rigs have no car shell, the hull and belts are the footprint
TRACKED={'pershing':dict(profile=0x000C66,shapes=(b'PershingHull',b'TrackL',b'TrackR'))}

def main():
    rows=[];report=[]
    for vehicle in SHELLS:
        path=ROOT/'mod/meshes/drivables'/vehicle/(vehicle+'_onebody.nif')
        root=load(path).roots[0]
        shapes=[s for s in shell_shapes(root,vehicle) if not s.flags&1]
        arrays=[]
        for shape in shapes:
            matrix=np.array(shape.get_transform(root).as_list())
            points=np.array([v.as_list() for v in shape.data.vertices])
            arrays.append(points@matrix[:3,:3]+matrix[3,:3])
        vertices=np.concatenate(arrays)
        low=vertices.min(0);high=vertices.max(0)
        #a small edge margin catches wind-blown tufts; keep grass on surfaces above the car
        low[:2]-=10;high[:2]+=10;low[2]-=128
        code=CAR_DRIVER_PROFILES[vehicle]['base_low'] if vehicle in CAR_DRIVER_PROFILES else DOORS[vehicle]['profile'] if vehicle in DOORS else 0x000B14
        vec=lambda v:'{'+','.join(f'{x:.4f}f' for x in v)+'}'
        rows.append(f'\t{{0x{code:06X},"{vehicle}",{vec(low)},{vec(high)}}},')
        report.append(dict(vehicle=vehicle,sha256=hashlib.sha256(path.read_bytes()).hexdigest(),minimum=low.tolist(),maximum=high.tolist(),parts=[s.name.decode() for s in shapes]))
    for vehicle,spec in TRACKED.items():
        path=ROOT/'mod/meshes/drivables'/vehicle/(vehicle+'_onebody.nif')
        root=load(path).roots[0]
        shapes=[s for s in root.tree() if isinstance(s,N.NiTriShape) and s.name in spec['shapes'] and not s.flags&1]
        assert len(shapes)==len(spec['shapes']),vehicle
        arrays=[]
        for shape in shapes:
            matrix=np.array(shape.get_transform(root).as_list())
            pts=np.array([v.as_list() for v in shape.data.vertices])
            arrays.append(pts@matrix[:3,:3]+matrix[3,:3])
        vertices=np.concatenate(arrays)
        low=vertices.min(0);high=vertices.max(0)
        low[:2]-=10;high[:2]+=10;low[2]-=128
        vec=lambda v:'{'+','.join(f'{x:.4f}f' for x in v)+'}'
        rows.append(f'\t{{0x{spec["profile"]:06X},"{vehicle}",{vec(low)},{vec(high)}}},')
        report.append(dict(vehicle=vehicle,sha256=hashlib.sha256(path.read_bytes()).hexdigest(),minimum=low.tolist(),maximum=high.tolist(),parts=[s.name.decode() for s in shapes]))
    output='#pragma once\n\nnamespace GrassMask\n{\n\tinline constexpr Profile kProfiles[] = {\n'+'\n'.join(rows)+'\n\t};\n}\n'
    write_atomic(ROOT/'drivables/GrassShieldProfiles.h',output.encode())
    write_atomic(WORK/'profiles.json',(json.dumps(report,indent=2)+'\n').encode())
    print(f'{len(rows)} fitted grass profiles')

if __name__=='__main__':main()
