"""Fit ordinary riding poses to the staged tack; keep unreviewed fits separate."""
import json
import sys
from pathlib import Path
from types import SimpleNamespace

import bpy
from mathutils import Vector

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from horse_motion_sources import SOURCE
import render_hap_horse_rider_composite as composite
from render_horse_canter_sequence import prepare, translate_body, fit_curve_legs
from horse_riding_preview_frame import node_matrix
from horse_riding_posture_study import apply_study
from horse_motion_asset_fit import local_transforms
from render_horse_motion_studies import pose_metrics, clearance
from horse_motion_import import install
import horse_motion_grips as grips

GAITS = {
    'Idle':'mtidle', 'Walk':'locomotion/mtforward', 'WalkBack':'locomotion/mtbackward',
    'WalkLeft':'locomotion/mtleft', 'WalkRight':'locomotion/mtright',
    'Trot':'locomotion/mtfastforward', 'TrotLeft':'locomotion/mtfastleft', 'TrotRight':'locomotion/mtfastright',
    'Gallop':'locomotion/mtjumploopforward', 'GallopLeft':'locomotion/mtjumploopbackward', 'GallopRight':'locomotion/mtdodgeback',
    'Sprint':'locomotion/mtfastbackward', 'SprintLeft':'locomotion/mtdodgeleft', 'SprintRight':'locomotion/mtdodgeright',
}


def main():
    install()
    output = ROOT/'build/horse-motion-implementation/shared-tack'
    output.mkdir(parents=True,exist_ok=True)
    horse,rider,cycles,attachment,supports,paths = prepare(SimpleNamespace(
        trace=ROOT/'build/horse-canter-sequence/trace.csv'))
    supports.key.value = 1
    source = SOURCE/'meshes'
    staged = ROOT/'build/horse-motion-implementation/staged/meshes'
    ha = composite.import_kf(horse,str(staged/'drivables/hap_horse/locomotion/mtdodgeforward.kf'),sample_fps=120)
    ra = composite.import_kf(rider,str(staged/'characters/_male/idleanims/drivables/horse_pack/SpecialIdle_DrvHorse_Rider_Canter.kf'),sample_fps=120)
    for actor,action in ((horse,ha),(rider,ra)):
        composite.apply_basis(actor,composite.sample_basis(actor,action,0))
    saddle = node_matrix(horse,'DrvHorseSaddle')
    attachment.place_rider(rider,saddle)
    foot_orientation = {side:saddle.to_3x3().inverted()@(rider.matrix_world@rider.pose.bones['Bip01 Foot.'+side].matrix).to_3x3()
                        for side in ('L','R')}
    supported_grips=grips.capture(rider,saddle)
    actions, references, report, hand_references = {}, {}, {}, {}
    for gait, file in GAITS.items():
        horse_action = composite.import_kf(horse,str(source/'drivables/hap_horse'/(file+'.kf')),sample_fps=120)
        rider_action = composite.import_kf(rider,str(source/'characters/_male/idleanims/drivables/horse_pack'/
                             ('SpecialIdle_DrvHorse_Rider_'+gait+'.kf')),sample_fps=120)
        start,end = composite.frame_range(rider_action)
        hstart,hend = composite.frame_range(horse_action)
        assert abs((end-start)-(hend-hstart)) < .001, gait
        count = round((end-start)*4)
        family = gait.removesuffix('Left').removesuffix('Right')
        source_phase=.875 if family=='Sprint' else 0
        actions[gait] = horse_action,rider_action
        heights, seats = [], []
        for index in range(count):
            frame = start+(end-start)*((index/count+source_phase)%1)
            composite.apply_basis(horse,composite.sample_basis(horse,horse_action,frame))
            composite.apply_basis(rider,composite.sample_basis(rider,rider_action,frame))
            saddle = node_matrix(horse,'DrvHorseSaddle')
            attachment.place_rider(rider,saddle)
            heights.append(saddle.translation.z)
            seats.append(saddle.inverted()@composite.bone_point(rider,'Bip01 Pelvis'))
        if family == gait:
            references[family] = seats
        reference = references[family]
        assert len(reference) == count
        rows, metrics, hand_errors, hand_adjustments = [], [], [], []
        if family == gait: hand_references[family] = []
        fold = 3 if family == 'Gallop' else 0
        absorption = .15 if family in ('Gallop','Sprint') else 0
        lift = 8 if family in ('Idle','Walk','WalkBack','Trot') else 0
        for index in range(count+1):
            frame = start+(end-start)*(((index%count)/count+source_phase)%1)
            composite.apply_basis(horse,composite.sample_basis(horse,horse_action,frame))
            composite.apply_basis(rider,composite.sample_basis(rider,rider_action,frame))
            saddle = node_matrix(horse,'DrvHorseSaddle')
            attachment.place_rider(rider,saddle)
            seat = reference[index%count].copy()
            seat.z = 0
            current = saddle.inverted()@composite.bone_point(rider,'Bip01 Pelvis')
            translate_body(rider,saddle.to_3x3()@(seat-current))
            translate_body(rider,saddle.to_3x3()@Vector((lift,0,0)))
            apply_study(rider,supports,family,saddle.translation.z,sum(heights)/count,
                        fold=fold,absorption=absorption)
            if family in ('Idle','Walk','WalkBack','Trot'):
                for side in ('L','R'):
                    foot = rider.pose.bones['Bip01 Foot.'+side]
                    matrix = (rider.matrix_world.to_3x3().inverted()@saddle.to_3x3()@foot_orientation[side]).to_4x4()
                    rotation = foot.matrix.to_quaternion().slerp(matrix.to_quaternion(),.8)
                    matrix = rotation.to_matrix().to_4x4()
                    matrix.translation = foot.matrix.translation
                    foot.matrix = matrix
                bpy.context.view_layer.update()
            fit_curve_legs(rider,supports,saddle)
            if family == gait:
                error,adjustment=grips.fit(rider,saddle,supported_grips) if family in ('Idle','Walk','WalkBack','Trot') else (0,0)
                hand_references[family].append(grips.capture(rider,saddle))
                hand_errors.append(error)
                hand_adjustments.append(adjustment)
            else:
                error,adjustment = grips.fit(rider,saddle,hand_references[family][index])
                hand_errors.append(error)
                hand_adjustments.append(adjustment)
            row={'time':index/120,'rider':local_transforms(rider),'contact':supports.contact_errors()}
            if family=='Sprint':row['horse']=local_transforms(horse)
            rows.append(row)
            metric = pose_metrics(rider,saddle)
            metric['clearance'] = clearance(rider,supports.body,bpy.data.objects['Horse Body'])
            metrics.append(metric)
        report[gait] = {'maximum_sole_tread_error':max(max(row['contact'].values()) for row in rows),
                        'minimum_clearance':min(min(row['clearance'].values()) for row in metrics),
                        'maximum_lateral':max(abs(row['pelvis_saddle_local'][2]) for row in metrics),
                        'torso_forward_range':[min(row['torso_forward_degrees'] for row in metrics),
                                               max(row['torso_forward_degrees'] for row in metrics)],
                        'source_phase_offset':source_phase,'grip_target_reposition':max(hand_adjustments),'wrist_target_error':max(hand_errors),'additional_fold':fold,'stroke_absorption':absorption,'seat_lift':lift,'samples':len(rows)}
        (output/(gait+'.json')).write_text(json.dumps(rows,separators=(',',':'))+'\n')
        print('SHARED TACK',gait,report[gait],flush=True)
    (output/'report.json').write_text(json.dumps(report,indent=2)+'\n')
    print('SHARED TACK FIT COMPLETE; inspect limits before export',flush=True)


if __name__ == '__main__':
    main()
