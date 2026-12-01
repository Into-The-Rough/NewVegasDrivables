"""Author supported horse/rider anchors for the native KF export pipeline."""
import json
import math
import sys
from pathlib import Path
from types import SimpleNamespace

import bpy
from bpy_extras.io_utils import axis_conversion
from mathutils import Matrix, Vector

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import render_hap_horse_rider_composite as composite
from horse_canter_curves import hermite, Cycle
from horse_riding_preview_frame import node_matrix
from horse_riding_posture_study import evaluated_points, apply_study, _apply_chain_ik_targets
from render_horse_canter_sequence import prepare, translate_body, fit_curve_legs
from horse_motion_import import install
import horse_motion_grips as grips

HOOVES = ('Bip01 Finger0.L', 'Bip01 Finger0.R', 'Bip01 Toe0.L', 'Bip01 Toe0.R')


def local_transforms(actor):
    axes = actor.data.nif_armature
    correction = axis_conversion(axes.axis_forward, axes.axis_up).to_4x4()
    result = {}
    for bone in actor.pose.bones:
        matrix = bone.matrix @ correction
        if bone.parent:
            matrix = (bone.parent.matrix @ correction).inverted() @ matrix
        position, rotation, scale = matrix.decompose()
        name = bone.name
        if name.endswith(('.L', '.R')) and name.startswith('Bip01 '):
            name = 'Bip01 ' + name[-1] + ' ' + name[6:-2]
        result[name] = {'p': list(position), 'q': list(rotation), 's': list(scale)}
    return result


class HoofSupport:
    def __init__(self, horse, cycle, indices):
        self.horse, self.cycle, self.indices = horse, cycle, indices
        self.body = bpy.data.objects['Horse Body']
        self.samples = {}
        for key in (-2, -1, 0, 1, 2):
            composite.apply_basis(horse, cycle.sample(key/cycle.count))
            points = evaluated_points(self.body)
            self.samples[key] = {name: sum((points[i] for i in ids), Vector())/len(ids)
                                 for name, ids in indices.items()}

    def target(self, name, phase):
        x = phase % 1 * self.cycle.count
        if 1 <= x <= self.cycle.count-1:
            return None
        x = x-self.cycle.count if x > 1 else x
        a, b = (-1, 0) if x < 0 else (0, 1)
        values = {key: row[name] for key, row in self.samples.items()}
        #the wrap keeps its authored contact; use the following stance tangent
        tangent = values[1]-values[0]
        if name == 'Bip01 Finger0.R':
            tangent = (values[1]-values[-1])*.5
        else:
            tangent.z = 0
        da = values[-1]-values[-2] if a == -1 else tangent
        db = values[2]-values[1] if b == 1 else tangent
        return hermite(values[a], values[b], da, db, x-a)

    def apply(self, phase):
        x = phase % 1 * self.cycle.count
        if x > self.cycle.count/2:
            x -= self.cycle.count
        if abs(x)>=4:
            return
        targets = {name: self.target(name, phase) for name in HOOVES}
        if targets[HOOVES[0]] is None:
            pose={bone.name:bone.matrix_basis.copy() for bone in self.horse.pose.bones}
            composite.apply_basis(self.horse,self.cycle.sample(phase))
            points=evaluated_points(self.body)
            targets={name:sum((points[i] for i in ids),Vector())/len(ids) for name,ids in self.indices.items()}
            composite.apply_basis(self.horse,pose)
        horse = self.horse
        root = horse.pose.bones['Bip01 Spine0']
        matrix = root.matrix.copy()
        matrix.translation.z -= 3*(1-(x/4)**2)**2
        root.matrix = matrix
        bpy.context.view_layer.update()
        controlled = set(horse.pose.bones.keys())
        for front in (True, False):
            points = evaluated_points(self.body)
            chains, ankles, knees = {}, {}, {}
            for side in ('L', 'R'):
                names = ('UpperArm','Forearm','Hand') if front else ('Thigh','Calf','HorseLink')
                chains[side] = tuple('Bip01 '+name+'.'+side for name in names)
                hoof = 'Bip01 '+('Finger0.' if front else 'Toe0.')+side
                current = sum((points[i] for i in self.indices[hoof]), Vector())/len(self.indices[hoof])
                ankles[side] = horse.pose.bones[chains[side][2]].head + targets[hoof]-current
                knees[side] = horse.pose.bones[chains[side][1]].head.copy()
            _apply_chain_ik_targets(horse, controlled, chains, ankles, knees)


def main():
    install()
    output = ROOT / 'build/horse-motion-implementation/canter'
    output.mkdir(parents=True, exist_ok=True)
    horse, rider, cycles, attachment, supports, paths = prepare(SimpleNamespace(
        trace=ROOT / 'build/horse-canter-sequence/trace.csv'))
    probe = json.loads((ROOT/'build/horse-motion-implementation/hoof-probe.json').read_text())
    supports.key.value = 1
    horse_rows, audit = [], {}
    for name, cycle in zip(('straight','left','right'), cycles['horse']):
        support = HoofSupport(horse, cycle, probe['sole_vertices'])
        poses, metrics = [], []
        for i in range(80):
            phase = i/80
            composite.apply_basis(horse, cycle.sample(phase, True))
            support.apply(phase)
            poses.append({bone.name: bone.matrix_basis.copy() for bone in horse.pose.bones})
            points = evaluated_points(support.body)
            metrics.append({'phase': phase, 'soles': {hoof: list(sum((points[j] for j in ids), Vector())/len(ids))
                                                    for hoof, ids in support.indices.items()}})
        horse_rows.append(Cycle.fitted(poses))
        audit[name] = metrics
    straight, heights = [], []
    for i in range(80):
        composite.apply_basis(horse, horse_rows[0].sample(i/80))
        saddle = node_matrix(horse, 'DrvHorseSaddle')
        composite.apply_basis(rider, cycles['rider'][0].sample(i/80, True))
        attachment.place_rider(rider, saddle)
        straight.append(saddle.inverted() @ composite.bone_point(rider, 'Bip01 Pelvis'))
        heights.append(saddle.translation.z)
    hand_reference, grip_report = [], {}
    for anchor, name in enumerate(('Canter','CanterLeft','CanterRight')):
        rows, grip_errors, grip_adjustments = [], [], []
        for i in range(81):
            phase = (i%80)/80
            composite.apply_basis(horse, horse_rows[anchor].sample(phase))
            saddle = node_matrix(horse, 'DrvHorseSaddle')
            composite.apply_basis(rider, cycles['rider'][anchor].sample(phase, True))
            attachment.place_rider(rider, saddle)
            reference = straight[i%80].copy()
            reference.z = 0
            current = saddle.inverted() @ composite.bone_point(rider, 'Bip01 Pelvis')
            translate_body(rider, saddle.to_3x3() @ (reference-current))
            apply_study(rider, supports, 'Canter', saddle.translation.z, sum(heights)/len(heights))
            fit_curve_legs(rider, supports, saddle)
            if anchor==0:
                hand_reference.append(grips.capture(rider,saddle))
                error=adjustment=0
            else:
                error,adjustment=grips.fit(rider,saddle,hand_reference[i])
            grip_errors.append(error)
            grip_adjustments.append(adjustment)
            rows.append({'time': i/120, 'horse': local_transforms(horse), 'rider': local_transforms(rider),
                         'contact': supports.contact_errors()})
        grip_report[name]={'wrist_target_error':max(grip_errors),'grip_target_reposition':max(grip_adjustments)}
        assert max(grip_errors)<.01
        (output/(name+'.json')).write_text(json.dumps(rows,separators=(',',':'))+'\n')
        print('FITTED',name,'foot residual',max(max(r['contact'].values()) for r in rows),flush=True)
    (output/'grip-report.json').write_text(json.dumps(grip_report,indent=2)+'\n')
    (output/'hoof-audit.json').write_text(json.dumps(audit,separators=(',',':'))+'\n')
    #mesh-space coordinates retain the original skinning and topology
    (output/'saddle-vertices.json').write_text(json.dumps([list(v.co) for v in supports.key.data])+'\n')
    (output/'saddle-base.json').write_text(json.dumps([list(v.co) for v in supports.saddle.data.vertices])+'\n')
    print('ASSET FIT COMPLETE',flush=True)


if __name__ == '__main__':
    main()
