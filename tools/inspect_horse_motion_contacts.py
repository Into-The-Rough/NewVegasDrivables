"""Measure skinned hoof support through the canter wrap inside Blender."""
import json
import sys
from pathlib import Path
from types import SimpleNamespace

import bpy
from mathutils import Vector

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from render_horse_canter_sequence import prepare
from horse_riding_posture_study import evaluated_points
import render_hap_horse_rider_composite as composite
from horse_motion_import import install


def main():
    install()
    horse, rider, cycles, attachment, supports, paths = prepare(SimpleNamespace(
        trace=ROOT / 'build/horse-canter-sequence/trace.csv'))
    body = bpy.data.objects['Horse Body']
    composite.apply_basis(horse, cycles['horse'][0].sample(0))
    points = evaluated_points(body)
    hooves = {}
    for name in ('Bip01 Finger0.L', 'Bip01 Finger0.R', 'Bip01 Toe0.L', 'Bip01 Toe0.R'):
        bone = horse.pose.bones[name]
        print('CHAIN', name, [b.name for b in bone.parent_recursive], flush=True)
        group = body.vertex_groups[name].index
        candidates = [v.index for v in body.data.vertices if any(g.group == group and g.weight > .9 for g in v.groups)]
        minimum = min(points[i].z for i in candidates)
        hooves[name] = [i for i in candidates if points[i].z < minimum+1.0]
    result = {'sole_vertices': hooves, 'clips': {}}
    for kind, cycle in zip(('straight','left','right'), cycles['horse']):
        rows = []
        for index in range(161):
            phase = index/160
            row = {'phase': phase}
            for repair in (False, True):
                composite.apply_basis(horse, cycle.sample(phase, repair))
                points = evaluated_points(body)
                row['repair' if repair else 'current'] = {name: {
                    'sole': list(sum((points[i] for i in indices), Vector()) / len(indices)),
                    'minimum_z': min(points[i].z for i in indices)} for name, indices in hooves.items()}
            rows.append(row)
        result['clips'][kind] = rows
    output = ROOT / 'build/horse-motion-implementation'
    output.mkdir(exist_ok=True)
    (output/'hoof-probe.json').write_text(json.dumps(result,indent=2)+'\n')
    print('CONTACT PROBE COMPLETE', flush=True)


if __name__ == '__main__':
    main()
