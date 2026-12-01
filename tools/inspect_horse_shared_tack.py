"""Compare the actual slow-gait seat geometry before choosing fitting changes."""
import json
import sys
from pathlib import Path
from types import SimpleNamespace

import bpy
from mathutils import Vector

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import render_hap_horse_rider_composite as composite
from render_horse_canter_sequence import prepare, fit_curve_legs, translate_body
from horse_riding_preview_frame import node_matrix
from render_horse_motion_studies import pose_metrics,clearance,camera_at
from fit_horse_shared_tack import GAITS
from horse_motion_sources import SOURCE
from horse_motion_import import install


def main():
    install()
    horse,rider,cycles,attachment,supports,paths = prepare(SimpleNamespace(
        trace=ROOT/'build/horse-canter-sequence/trace.csv'))
    output = ROOT/'build/horse-motion-implementation/shared-inspection'
    output.mkdir(parents=True,exist_ok=True)
    report = {}
    for gait,file in {'Idle':GAITS['Idle'],'Walk':GAITS['Walk'],'Trot':GAITS['Trot'],
                      'Canter':'locomotion/mtdodgeforward','Gallop':GAITS['Gallop']}.items():
        actions = [composite.import_kf(horse,str(SOURCE/'meshes/drivables/hap_horse'/(file+'.kf')),sample_fps=120),
                   composite.import_kf(rider,str(SOURCE/'meshes/characters/_male/idleanims/drivables/horse_pack'/
                              ('SpecialIdle_DrvHorse_Rider_'+gait+'.kf')),sample_fps=120)]
        for actor,action in zip((horse,rider),actions):
            composite.apply_basis(actor,composite.sample_basis(actor,action,0))
        saddle = node_matrix(horse,'DrvHorseSaddle')
        attachment.place_rider(rider,saddle)
        report[gait] = {}
        for variant in ('original','tack-fit'):
            supports.key.value = float(variant == 'tack-fit')
            if variant == 'tack-fit':
                fit_curve_legs(rider,supports,saddle)
            report[gait][variant] = pose_metrics(rider,saddle)
            report[gait][variant]['clearance'] = clearance(rider,supports.body,bpy.data.objects['Horse Body'])
            for view in ('side','rear'):
                camera_at(bpy.context.scene.camera,view)
                bpy.context.scene.render.filepath = str(output/f'{gait}-{variant}-{view}.png')
                bpy.ops.render.render(write_still=True)
        print('SEAT',gait,{k:{'seat':v['pelvis_saddle_local'],'clearance':v['clearance']} for k,v in report[gait].items()},flush=True)
        if gait in ('Idle','Walk','Trot'):
            lifts = {}
            for lift in (4,8,10,12,14):
                measured = []
                for phase in (0,.25,.5,.75):
                    for actor,action in zip((horse,rider),actions):
                        start,end = composite.frame_range(action)
                        composite.apply_basis(actor,composite.sample_basis(actor,action,start+(end-start)*phase))
                    saddle = node_matrix(horse,'DrvHorseSaddle')
                    attachment.place_rider(rider,saddle)
                    translate_body(rider,Vector((0,0,lift)))
                    fit_curve_legs(rider,supports,saddle)
                    measured.append({'contact':supports.contact_errors(),
                                     'clearance':clearance(rider,supports.body,bpy.data.objects['Horse Body'])})
                lifts[lift] = {'minimum_clearance':min(min(row['clearance'].values()) for row in measured),
                               'contact':max(max(row['contact'].values()) for row in measured)}
                camera_at(bpy.context.scene.camera,'side')
                bpy.context.scene.render.filepath = str(output/f'{gait}-lift-{lift}.png')
                bpy.ops.render.render(write_still=True)
            report[gait]['lift_sweep'] = lifts
            print('LIFT',gait,lifts,flush=True)
    (output/'report.json').write_text(json.dumps(report,indent=2)+'\n')


if __name__ == '__main__':
    main()
