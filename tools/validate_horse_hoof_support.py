"""Compare skinned sole support under the same nominal forward travel."""
import json
import math
import sys
from pathlib import Path
from types import SimpleNamespace

import bpy
from mathutils import Vector

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from horse_motion_sources import SOURCE
import render_hap_horse_rider_composite as composite
from render_horse_canter_sequence import prepare
from horse_riding_posture_study import evaluated_points
from horse_motion_import import install


def main():
    install()
    w=ROOT/'build/horse-motion-implementation'
    horse,*_=prepare(SimpleNamespace(trace=ROOT/'build/horse-canter-sequence/trace.csv'))
    body=bpy.data.objects['Horse Body']
    indices=json.loads((w/'hoof-probe.json').read_text())['sole_vertices']
    actions=[composite.import_kf(horse,str(root/'meshes/drivables/hap_horse/locomotion/mtdodgeforward.kf'),sample_fps=120)
             for root in (SOURCE,w/'staged')]
    samples=[]
    count=400
    for action in actions:
        start,end=composite.frame_range(action)
        rows=[]
        for index in range(count):
            composite.apply_basis(horse,composite.sample_basis(horse,action,start+(end-start)*index/count))
            points=evaluated_points(body)
            rows.append({name:sum((points[i] for i in ids),Vector())/len(ids) for name,ids in indices.items()})
        samples.append(rows)
    before,after=samples
    dt=(2/3)/count
    report={'sample_hz':600,'nominal_forward_speed':336,'feet':{}}
    for name in indices:
        ground=min(row[name].z for row in before)
        support=[i for i in range(count) if before[i][name].z<ground+1
                 and abs((before[(i+1)%count][name].z-before[(i-1)%count][name].z)/(2*dt))<20]
        row={'support_samples':len(support),'maximum_change':0,'maximum_support_change':0,
             'source_support_rms_speed':0,'candidate_support_rms_speed':0}
        for i in range(count):
            row['maximum_change']=max(row['maximum_change'],(after[i][name]-before[i][name]).length)
        if support:
            row['maximum_support_change']=max((after[i][name]-before[i][name]).length for i in support)
            for key,poses in [('source_support_rms_speed',before),('candidate_support_rms_speed',after)]:
                speeds=[]
                for i in support:
                    velocity=(poses[(i+1)%count][name]-poses[(i-1)%count][name])/(2*dt)+Vector((0,336,0))
                    speeds.append(velocity.x**2+velocity.y**2)
                row[key]=math.sqrt(sum(speeds)/len(speeds))
        report['feet'][name]=row
        print('HOOF SUPPORT',name,row,flush=True)
    (w/'hoof-support-roundtrip.json').write_text(json.dumps(report,indent=2)+'\n')
    print('HOOF SUPPORT MEASURED; source-height support mask, not a ground-contact solver',flush=True)


if __name__=='__main__':main()
