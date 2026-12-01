"""Continuous canter policy comparison; offline only, no installed asset writes."""
import argparse
import configparser
import csv
import json
import math
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Vector

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from horse_motion_sources import SOURCE
import render_hap_horse_rider_composite as composite
from horse_riding_posture_study import Supports, apply_study, _apply_chain_ik_targets
from horse_riding_preview_frame import SaddleFrame, node_matrix, z_rotation
from horse_canter_curves import Cycle, CurveWeights, blend
from render_horse_motion_studies import CLIPS, pose_metrics, clearance, identity

HORSE=SOURCE/'meshes/drivables/hap_horse'
RIDER=SOURCE/'meshes/characters/_male/idleanims/drivables/horse_pack'


def translate_body(rider, shift):
    local = rider.matrix_world.to_3x3().inverted() @ shift
    for name in ('Bip01 Pelvis', 'Bip01 Spine'):
        bone = rider.pose.bones[name]
        matrix = bone.matrix.copy()
        matrix.translation += local
        bone.matrix = matrix
        bpy.context.view_layer.update()


def fit_curve_legs(rider, supports, saddle):
    inverse = rider.matrix_world.inverted()
    targets = supports.targets()
    ankles, knees, chains = {}, {}, {}
    for side in ('L', 'R'):
        foot = rider.pose.bones['Bip01 Foot.'+side]
        offset = (rider.matrix_world @ foot.matrix).to_3x3() @ supports.soles[side]
        ankles[side] = inverse @ (targets[side]-offset)
        hip = composite.bone_point(rider, 'Bip01 Thigh.'+side)
        pole = saddle.to_3x3() @ Vector((0, 17, 32 if side == 'L' else -32))
        knees[side] = inverse @ ((hip+targets[side])*.5 + pole)
        chains[side] = tuple('Bip01 '+bone+'.'+side for bone in ('Thigh', 'Calf', 'Foot'))
    _apply_chain_ik_targets(rider, set(rider.pose.bones.keys()), chains, ankles, knees)


def make_reins():
    result = {}
    material = composite.make_material('Study leather reins', (.035, .018, .01))
    for side in ('L', 'R'):
        data = bpy.data.curves.new('Study rein ' + side, 'CURVE')
        data.dimensions = '3D'
        data.bevel_depth = .32
        data.bevel_resolution = 2
        spline = data.splines.new('POLY')
        spline.points.add(24)
        obj = bpy.data.objects.new(data.name, data)
        bpy.context.collection.objects.link(obj)
        data.materials.append(material)
        obj.color = (.055, .028, .013, 1)
        result[side] = obj
    return result


def position_reins(reins, horse, rider, global_transform):
    endpoints = [composite.bone_point(horse, name) for name in ('Reins_Bn_Head_L', 'Reins_Bn_Head_R')]
    for side, obj in reins.items():
        hand = composite.bone_point(rider, 'Bip01 Hand.' + side)
        finger = composite.bone_point(rider, 'Bip01 Finger1.' + side)
        grip = hand.lerp(finger, .65)
        bit = min(endpoints, key=lambda point: abs(point.x-grip.x))
        for index, point in enumerate(obj.data.splines[0].points):
            t = index / 24
            position = bit.lerp(grip, t) + Vector((math.copysign(8, grip.x), 0, -3))*math.sin(math.pi*t)
            point.co = (*position, 1)
        obj.matrix_world = global_transform


def prepare(args):
    scene_path = ROOT / 'build/horse-riding-motion/studies/canter/current.blend'
    bpy.ops.wm.open_mainfile(filepath=str(scene_path))
    horse, rider = bpy.data.objects['Horse'], bpy.data.objects['Rider']
    horse.animation_data.action = rider.animation_data.action = None
    horse.matrix_world = rider.matrix_world = Matrix.Identity(4)
    cycles, paths = {'horse': [], 'rider': []}, [scene_path]
    for gait in ('Canter', 'CanterLeft', 'CanterRight'):
        for kind, actor, path in (
            ('horse', horse, HORSE / 'locomotion' / (CLIPS[gait]+'.kf')),
            ('rider', rider, RIDER / ('SpecialIdle_DrvHorse_Rider_'+gait+'.kf'))):
            action = composite.import_kf(actor, str(path), sample_fps=120)
            cycles[kind].append(Cycle(actor, action))
            paths.append(path)
    idle = composite.import_kf(horse, str(HORSE / 'mtidle.kf'), sample_fps=120)
    horse.animation_data.action = idle
    composite.set_scene_frame(composite.frame_range(idle)[0] + 15)
    config = configparser.ConfigParser(interpolation=None, strict=False)
    config.read(ROOT / 'config/NewVegasDrivables.ini')
    profile = config['Vehicle21']
    expected = {'fTopSpeed': 708.75, 'fAnimSpeedBase': 91.875, 'fMountAccel': 183.75,
                'fMountTurnRate': 60, 'fMountCanterAnimSpeed': 336, 'fMountTurnAttack': .8,
                'fMountTurnRelease': .5, 'fMountGallopTurnScale': .55}
    for key, value in expected.items():
        if abs(profile.getfloat(key)-value) > 1e-5:
            raise ValueError(f'trace parameters no longer match Vehicle21: {key}')
    if not profile.getboolean('bMountRiderPhaseCarry'):
        raise ValueError('current policy model assumes the configured phase carry')
    attachment = SaddleFrame(node_matrix(horse, profile['sMountNode']), profile)
    composite.apply_basis(rider, cycles['rider'][0].sample(0))
    attachment.place_rider(rider, node_matrix(horse, profile['sMountNode']))
    bpy.context.view_layer.update()
    saddle, body = bpy.data.objects['Saddle'], bpy.data.objects['UpperBody']
    saddle.shape_key_clear()
    supports = Supports(horse, saddle, rider, body, widen=7, tread_slope=getattr(args,'tread_slope',0),tread_drop=getattr(args,'tread_drop',0),ring_widen=getattr(args,'ring_widen',0),ring_height_drop=getattr(args,'ring_height_drop',0))
    horse.animation_data.action = None
    paths += [ROOT / 'config/NewVegasDrivables.ini', ROOT / 'drivables/LivingMount.h',
              ROOT / 'drivables/MountAnimation.cpp', ROOT / 'drivables/HorseMount.cpp',
              ROOT / 'tools/horse_canter_trace.cpp', ROOT / 'tools/horse_canter_curves.py', Path(__file__),
              ROOT / 'tools/horse_riding_posture_study.py', ROOT / 'tools/horse_riding_preview_frame.py', args.trace]
    return horse, rider, cycles, attachment, supports, paths


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--output', type=Path, default=ROOT / 'build/horse-canter-sequence')
    parser.add_argument('--trace', type=Path, default=ROOT / 'build/horse-canter-sequence/trace.csv')
    parser.add_argument('--measure-only', action='store_true')
    parser.add_argument('--stride', type=int, default=1)
    args = parser.parse_args(sys.argv[sys.argv.index('--')+1:])
    args.output.mkdir(parents=True, exist_ok=True)
    horse, rider, cycles, attachment, supports, paths = prepare(args)
    trace = [{key: float(value) for key, value in row.items()} for row in csv.DictReader(args.trace.open())]
    policy = CurveWeights()
    for row in trace:
        row['current_weights'], row['study_weights'] = policy.step(row['yaw_rate'], row['side'], 1/60)
    camera = bpy.context.scene.camera
    camera.data.type = 'ORTHO'
    camera.data.ortho_scale = 260
    scene = bpy.context.scene
    scene.render.resolution_x, scene.render.resolution_y = 800, 680
    ground = bpy.data.objects['Composite Ground']
    ground.scale = (20, 20, 1)
    ground.location.y = 2500
    for x in range(-1000, 3001, 200):
        bpy.ops.mesh.primitive_cube_add(size=1, location=(x, 2400, -.3))
        marker = bpy.context.object
        marker.scale = (.7, 6000, .08)
        marker.color = (.3, .34, .38, 1)
    for y in range(-1000, 6001, 200):
        bpy.ops.mesh.primitive_cube_add(size=1, location=(1000, y, -.3))
        marker = bpy.context.object
        marker.scale = (6000, .7, .08)
        marker.color = (.3, .34, .38, 1)
    reins = make_reins()
    straight = {}
    mean_heights = []
    for i in range(40):
        phase = i/40
        composite.apply_basis(horse, cycles['horse'][0].sample(phase, True))
        saddle = node_matrix(horse, 'DrvHorseSaddle')
        composite.apply_basis(rider, cycles['rider'][0].sample(phase, True))
        attachment.place_rider(rider, saddle)
        bpy.context.view_layer.update()
        straight[i] = saddle.inverted() @ composite.bone_point(rider, 'Bip01 Pelvis')
        mean_heights.append(saddle.translation.z)
    mean_height = sum(mean_heights)/len(mean_heights)
    config = configparser.ConfigParser(interpolation=None, strict=False)
    config.read(ROOT / 'config/NewVegasDrivables.ini')
    report = {'inputs': [identity(path) for path in paths], 'fps': 60, 'duration': trace[-1]['time'],
              'vehicle21_profile': dict(config['Vehicle21']),
              'scope': 'Offline policy model and proposed canter study, not a recording or exact native scheduling simulation.',
              'current_model': 'Production steering and hysteresis; phase-carry enabled; 20/30 s linear crossfade; requests deferred until blend completion.',
              'study_model': 'Critically damped curve weight from actual yaw (omega=20); paired local pose blend; 2 authored-frame Hermite wrap bridge, original interpolation outside it.',
              'native_gate': 'Live weights exist, but time-sync partners need m: markers absent from current canter assets; slot ownership and callbacks remain unimplemented.',
              'support': supports.description, 'variants': {}, 'loop_probe': {}}

    fitted = []
    fitted_horse = [Cycle.fitted([cycle.sample(i/80, True) for i in range(80)]) for cycle in cycles['horse']]

    def pose(variant, phase, weights, use_fitted=True):
        repair = variant == 'study'
        horse.matrix_world = rider.matrix_world = Matrix.Identity(4)
        horse_cycles = fitted_horse if repair else cycles['horse']
        composite.apply_basis(horse, blend([cycle.sample(phase) for cycle in horse_cycles], weights))
        rider_cycles = fitted if repair and use_fitted else cycles['rider']
        composite.apply_basis(rider, blend([cycle.sample(phase, repair and not use_fitted) for cycle in rider_cycles], weights))
        saddle = node_matrix(horse, 'DrvHorseSaddle')
        attachment.place_rider(rider, saddle)
        bpy.context.view_layer.update()
        shift = Vector()
        if repair and not use_fitted:
            reference_index = phase % 1 * 40
            index = int(reference_index)
            reference = straight[index].lerp(straight[(index+1) % 40], reference_index-index)
            current = saddle.inverted() @ composite.bone_point(rider, 'Bip01 Pelvis')
            #keep the accepted straight seat; body balance remains in joint rotations
            reference.z = 0
            shift = saddle.to_3x3() @ (reference-current)
            translate_body(rider, shift)
            apply_study(rider, supports, 'Canter', saddle.translation.z, mean_height)
            fit_curve_legs(rider, supports, saddle)
        bpy.context.view_layer.update()
        return saddle, shift

    supports.key.value = 1
    for anchor in range(3):
        samples = []
        for index in range(80):
            pose('study', index/80, [float(i == anchor) for i in range(3)], False)
            samples.append({bone.name: bone.matrix_basis.copy() for bone in rider.pose.bones})
        fitted.append(Cycle.fitted(samples))
    report['study_model'] += ' Rider contact is solved into three 120 Hz anchor clips before blending; no post-blend rider IK.'
    report['horse_repair_audit'] = {}
    hoof_names = ('Bip01 Finger0.L', 'Bip01 Finger0.R', 'Bip01 Toe0.L', 'Bip01 Toe0.R')
    for anchor, name in enumerate(('straight', 'left', 'right')):
        maximum = {bone: 0 for bone in hoof_names}
        locations = {}
        for i in range(80):
            composite.apply_basis(horse, cycles['horse'][anchor].sample(i/80))
            original = {bone: composite.bone_point(horse, bone) for bone in hoof_names}
            composite.apply_basis(horse, fitted_horse[anchor].sample(i/80))
            for bone in hoof_names:
                changed = composite.bone_point(horse, bone)
                delta = (changed-original[bone]).length
                if delta > maximum[bone]:
                    maximum[bone] = delta
                    locations[bone] = {'phase': i/80, 'original': list(original[bone]), 'changed': list(changed)}
        report['horse_repair_audit'][name] = {'maximum_hoof_landmark_displacement': maximum, 'locations': locations}

    for variant in ('current', 'study'):
        supports.key.value = float(variant == 'study')
        bpy.data.objects['Tether Lead'].hide_render = variant == 'study'
        for obj in reins.values():
            obj.hide_render = variant != 'study'
        report['loop_probe'][variant] = []
        for dt in (1/60, 1/600):
            probe = []
            for seconds in (-dt, 0, dt):
                saddle, _ = pose(variant, seconds/(2/3), [1, 0, 0])
                probe.append(pose_metrics(rider, saddle)['points'])
            report['loop_probe'][variant].append({'dt': dt, 'points': probe})
        rows = []
        for frame in range(0, len(trace), args.stride):
            row = trace[frame]
            phase = row['time']/(2/3)
            weights = row[variant+'_weights']
            saddle, shift = pose(variant, phase, weights)
            metrics = pose_metrics(rider, saddle)
            metrics.update({'frame': frame, 'time': row['time'], 'steer': row['steer'], 'yaw_rate': row['yaw_rate'],
                            'heading': row['heading'], 'path': [row['x'], row['y']], 'weights': weights,
                            'recentre_shift': list(shift), 'sole_tread_error': supports.contact_errors(),
                            'horse_body_clearance': clearance(rider, supports.body, bpy.data.objects['Horse Body']),
                            'hoof_points': {name: list(composite.bone_point(horse, name)) for name in
                                            ('Bip01 Finger0.L', 'Bip01 Finger0.R', 'Bip01 Toe0.L', 'Bip01 Toe0.R')}})
            rows.append(metrics)
            transform = z_rotation(row['heading']).to_4x4()
            transform.translation = Vector((row['x'], row['y'], 0))
            if variant == 'study':
                position_reins(reins, horse, rider, transform)
            horse.matrix_world = transform
            rider.matrix_world = transform @ rider.matrix_world
            target = transform.translation + Vector((0, 8, 90))
            camera.location = target + Vector((310, -380, 130))
            composite.look_at(camera, target)
            bpy.context.view_layer.update()
            if not args.measure_only and frame < len(trace)-1:
                directory = args.output / variant
                directory.mkdir(exist_ok=True)
                scene.render.filepath = str(directory / f'{frame:04}.png')
                bpy.ops.render.render(write_still=True)
            if frame % 120 == 0:
                print('CANTER PROGRESS', variant, frame, flush=True)
        report['variants'][variant] = rows
    (args.output / 'report.json').write_text(json.dumps(report, separators=(',', ':')) + '\n')
    print('CANTER COMPLETE', args.output, flush=True)


if __name__ == '__main__':
    main()
