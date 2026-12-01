"""Fit creosote contact to the shipped car shells and road wheels."""
import argparse
import hashlib
import json
import math
import numpy as np
from prepare_deformation_fleet import ROOT, SHELLS, DOORS, N, load, shell_shapes
from car_driver_profiles import CAR_DRIVER_PROFILES
from build_fleet_punctures import WHEELS
from make_esp import write_atomic

WORK=ROOT/'build/creosote_crush_fleet'
OUTPUT=ROOT/'drivables/CreosoteCrushProfiles.h'


def visible_shapes(node):
    if not node or node.flags&1:
        return
    if isinstance(node,N.NiGeometry):
        yield node
    elif isinstance(node,N.NiNode):
        for child in node.children:
            yield from visible_shapes(child)


def points(shape,root):
    matrix=np.array(shape.get_transform(root).as_list())
    return np.array([p.as_list() for p in shape.data.vertices])@matrix[:3,:3]+matrix[3,:3]


#tracked rigs have no road-wheel shells, the belts are the contact and the hull the footprint
TRACKED={'pershing':dict(profile=0x000C66,shapes=(b'PershingHull',b'TrackL',b'TrackR'))}


def tracked_rows(rows,report):
    for vehicle,spec in TRACKED.items():
        path=ROOT/f'mod/meshes/drivables/{vehicle}/{vehicle}_onebody.nif'
        root=load(path).roots[0]
        body=[s for s in root.tree() if isinstance(s,N.NiTriShape) and s.name in spec['shapes'] and not s.flags&1]
        assert len(body)==len(spec['shapes']),vehicle
        vertices=np.concatenate([points(s,root) for s in body])
        low=vertices.min(0);high=vertices.max(0)
        assert abs(low[2])<4,(vehicle,low[2])
        minimum=[math.floor(low[0])-4,math.floor(low[1])-4,-80]
        maximum=[math.ceil(high[0])+4,math.ceil(high[1])+4,60]
        vector=lambda values:'{'+', '.join(str(v) for v in values)+'}'
        rows.append(f'\t\t{{0x{spec["profile"]:06X}, "{vehicle}", {vector(minimum)}, {vector(maximum)}}},')
        report.append(dict(vehicle=vehicle,profile=f'{spec["profile"]:06X}',minimum=minimum,maximum=maximum,
                           measured_minimum=low.tolist(),measured_maximum=high.tolist(),wheels=[],
                           source_sha256=hashlib.sha256(path.read_bytes()).hexdigest()))


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check',action='store_true')
    args=parser.parse_args()
    rows=[];report=[]
    for vehicle in SHELLS:
        path=ROOT/f'mod/meshes/drivables/{vehicle}/{vehicle}_onebody.nif'
        root=load(path).roots[0]
        body=[s for s in shell_shapes(root,vehicle) if not s.flags&1]
        wheels=[n for n in root.tree() if isinstance(n,N.NiNode) and n.name.decode() in WHEELS]
        assert body and len(wheels) in (4,6),vehicle
        tyres=[];contacts=[]
        for wheel in wheels:
            shapes=list(visible_shapes(wheel))
            #the three-wheel golf cart has an empty fourth steering marker
            if not shapes:
                assert vehicle=='golf_cart' and wheel.name==b'WheelFR'
                continue
            vertices=np.concatenate([points(s,root) for s in shapes])
            assert np.isfinite(vertices).all()
            low=vertices.min(0);high=vertices.max(0)
            assert abs(low[2])<4,(vehicle,wheel.name,low[2])
            tyres.extend(shapes)
            contacts.append(dict(wheel=wheel.name.decode(),minimum=low.tolist(),maximum=high.tolist()))
        vertices=np.concatenate([points(s,root) for s in body+tyres])
        low=vertices.min(0);high=vertices.max(0)
        minimum=[math.floor(low[0])-4,math.floor(low[1])-4,-80]
        maximum=[math.ceil(high[0])+4,math.ceil(high[1])+4,60]
        if vehicle=='old_rusty_car':
            minimum=[-215,-82,-80];maximum=[190,82,60]
        code=CAR_DRIVER_PROFILES[vehicle]['base_low'] if vehicle in CAR_DRIVER_PROFILES else DOORS[vehicle]['profile'] if vehicle in DOORS else 0x000B14
        vector=lambda values:'{'+', '.join(str(v) for v in values)+'}'
        rows.append(f'\t\t{{0x{code:06X}, "{vehicle}", {vector(minimum)}, {vector(maximum)}}},')
        report.append(dict(vehicle=vehicle,profile=f'{code:06X}',minimum=minimum,maximum=maximum,
                           measured_minimum=low.tolist(),measured_maximum=high.tolist(),wheels=contacts,
                           source_sha256=hashlib.sha256(path.read_bytes()).hexdigest()))
    tracked_rows(rows,report)
    text='#pragma once\n\n#include "dynamics/GrassMask.h"\n\nnamespace CreosoteCrushPose\n{\n'
    text+='\t//measured by tools/build_creosote_crush_tracks.py; old rusty retains its tested footprint\n'
    text+='\tinline constexpr GrassMask::Profile kTracks[] = {\n'+'\n'.join(rows)+'\n\t};\n}\n'
    if args.check:
        assert OUTPUT.read_text()==text,'creosote contact profiles differ from the shipped fleet'
    else:
        write_atomic(OUTPUT,text.encode())
    WORK.mkdir(parents=True,exist_ok=True)
    write_atomic(WORK/'profiles.json',(json.dumps(report,indent=2)+'\n').encode())
    print(f'{len(rows)} fitted creosote profiles'+(' verified' if args.check else ' written'))


if __name__=='__main__':
    main()
