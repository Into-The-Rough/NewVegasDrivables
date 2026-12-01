"""Measure the shipped standing stroke before authoring reciprocal head motion."""
import json
import math
import sys
from pathlib import Path

import bpy
from mathutils import Vector
from mathutils.bvhtree import BVHTree

sys.path.insert(0, str(Path(__file__).resolve().parent))
from horse_affinity_scene import (ROOT, PET, setup, comp, player_placement,
                                 point, surface, camera_at)
from horse_riding_posture_study import evaluated_points
from render_hap_riding_polish import surface_distance

WORK = ROOT / 'assets/work/horse-reciprocal-care'


def main():
    WORK.mkdir(parents=True, exist_ok=True)
    horse, player, horse_meshes, player_meshes, horse_base, _ = setup()
    body = next(o for o in horse_meshes if o.name == 'Horse Body')
    hand = next(o for o in player_meshes if o.get('affinity_role') == 'right_hand')
    action = comp.import_kf(player, str(PET), sample_fps=960)
    start, end = comp.frame_range(action)
    comp.apply_basis(horse, horse_base)
    report = {'scope': 'shipped player/horse baseline at current pet anchors; not a new clip',
              'sides': {}}
    for side, sign in [('L', -1), ('R', 1)]:
        player.matrix_world = player_placement(player, (sign * 42, 53, 0), sign * math.pi/2)
        placement = player.matrix_world.copy()
        rows = []
        for t in [0, .4, .75, 1, 1.25, 1.4, 1.8, 2, 2.2, 2.6, 3, 3.6]:
            comp.apply_basis(player, comp.sample_basis(player, action, start+(end-start)*t/3.6))
            player.matrix_world = placement
            bpy.context.view_layer.update()
            tree = surface(body)
            verts = evaluated_points(hand)
            distances = [tree.find_nearest(v)[3] for v in verts]
            penetration = max(0, max(-surface_distance(tree, v) for v in verts))
            hand_tree = BVHTree.FromPolygons(verts, [tuple(p.vertices) for p in hand.data.polygons])
            wrist = point(player, 'Bip01 Hand.R')
            fingers = [point(player, f'Bip01 Finger{i}.R') for i in range(1, 5)]
            centre = wrist + (sum(fingers, Vector())/4-wrist)*.58
            row = {'t': t, 'wrist': list(wrist), 'palm_centre': list(centre),
                   'palm_centre_distance': tree.find_nearest(centre)[3],
                   'skin_clearance': min(distances), 'penetration': penetration,
                   'triangle_overlaps': len(tree.overlap(hand_tree))}
            rows.append(row)
            if t in (1.4, 2.2):
                camera_at('three-quarter' if side == 'L' else 'front')
                bpy.context.scene.render.filepath = str(WORK/f'baseline-{side}-{t}.png')
                bpy.ops.render.render(write_still=True)
        report['sides'][side] = rows
    (WORK/'baseline.json').write_text(json.dumps(report, indent=2)+'\n')
    bpy.ops.wm.save_as_mainfile(filepath=str(WORK/'baseline.blend'))
    for side, rows in report['sides'].items():
        print(side, json.dumps(rows), flush=True)


if __name__ == '__main__':
    main()
