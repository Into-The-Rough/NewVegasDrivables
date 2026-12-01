"""Reimport the native tack and compare its skinning to the fitted scene."""
import json
import sys
from pathlib import Path
from types import SimpleNamespace

import bpy
from mathutils import Vector
from mathutils.kdtree import KDTree

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
import render_hap_horse_rider_composite as composite
from render_horse_canter_sequence import prepare
from horse_riding_posture_study import evaluated_points
from horse_riding_preview_frame import node_matrix
from render_horse_motion_studies import camera_at
from horse_motion_import import install
from fit_horse_stirrups import FIT


def import_tack(horse, path):
    composite.select_only(horse)
    before = set(bpy.context.scene.objects)
    bpy.ops.import_scene.nif(filepath=str(path), process='GEOMETRY_ONLY',
                             animation=False, scale_correction=1.0)
    created = [obj for obj in bpy.context.scene.objects if obj not in before]
    saddles = [obj for obj in created if obj.type == 'MESH' and obj.name.startswith('Saddle')]
    assert len(saddles) == 1
    saddle = saddles[0]
    assert any(mod.type == 'ARMATURE' and mod.object == horse for mod in saddle.modifiers)
    for obj in created:
        if obj != saddle:
            bpy.data.objects.remove(obj, do_unlink=True)
    return saddle


def main():
    install()
    output = ROOT/'build/horse-motion-implementation'
    horse, rider, cycles, attachment, supports, paths = prepare(SimpleNamespace(
        trace=ROOT/'build/horse-canter-sequence/trace.csv',**FIT))
    supports.key.value = 1
    reference = supports.saddle
    expected = [v.co.copy() for v in supports.key.data]
    tree = KDTree(len(expected))
    for index, point in enumerate(expected):
        tree.insert(point, index)
    tree.balance()
    reports = {}
    staged = output/'staged/meshes'
    for path in sorted((staged/'drivables/hap_horse').glob('horse_creature*.nif')):
        tack = import_tack(horse, path)
        mapping = [tree.find(vertex.co)[1:] for vertex in tack.data.vertices]
        distance = max(distance for index, distance in mapping)
        assert distance < .002, (path, distance)
        maximum = 0
        for cycle in cycles['horse']:
            for frame in range(21):
                composite.apply_basis(horse, cycle.sample(frame/20))
                old, new = evaluated_points(reference), evaluated_points(tack)
                maximum = max(maximum, max((point-old[index]).length for point,(index,_) in zip(new,mapping)))
        assert maximum < .002, (path, maximum)
        reports[path.name] = {'local_error':distance, 'skinned_error':maximum,
                             'imported_vertices':len(mapping)}
        print('TACK READBACK', path.name, reports[path.name], flush=True)
        bpy.data.objects.remove(tack, do_unlink=True)
    (output/'tack-roundtrip.json').write_text(json.dumps(reports, indent=2)+'\n')
    assert len(reports) == 6
    tack = import_tack(horse, staged/'drivables/hap_horse/horse_creature.nif')
    reference.hide_render = True
    tack.hide_render = False
    scene = bpy.context.scene
    scene.render.engine = 'BLENDER_WORKBENCH'
    scene.render.resolution_x = scene.render.resolution_y = 900
    scene.render.resolution_percentage = 100
    for gait, file in [('Canter','mtdodgeforward.kf'), ('CanterLeft','mtjumploopleft.kf')]:
        horse_action = composite.import_kf(horse, str(staged/'drivables/hap_horse/locomotion'/file), sample_fps=120)
        rider_action = composite.import_kf(rider, str(staged/'characters/_male/idleanims/drivables/horse_pack'/
                              ('SpecialIdle_DrvHorse_Rider_'+gait+'.kf')), sample_fps=120)
        for frame in (0, 5, 10, 15):
            for actor, action in ((horse,horse_action),(rider,rider_action)):
                composite.apply_basis(actor, composite.sample_basis(actor,action,frame))
            attachment.place_rider(rider,node_matrix(horse,'DrvHorseSaddle'))
            for view in ('side','rear'):
                camera_at(scene.camera,view)
                scene.render.filepath = str(output/'inspection'/f'{gait}-{frame}-{view}.png')
                bpy.ops.render.render(write_still=True)
    print('TACK ROUNDTRIP PASS', flush=True)


if __name__ == '__main__':
    main()
