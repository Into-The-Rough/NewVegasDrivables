"""Build current-placement comparisons and editable whole-body motion studies in Blender."""
import argparse
import configparser
import hashlib
import json
import math
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import render_hap_horse_rider_composite as composite
from render_hap_riding_polish import add_geometry, surface_distance
from horse_riding_preview_frame import SaddleFrame, node_matrix, z_rotation
from horse_riding_posture_study import Supports, apply_study, evaluated_points

HORSE = ROOT / 'mod/meshes/drivables/hap_horse'
RIDER = ROOT / 'mod/meshes/characters/_male/idleanims/drivables/horse_pack'
CLIPS = {'Canter': 'mtdodgeforward', 'Gallop': 'mtjumploopforward', 'Sprint': 'mtfastbackward',
         'CanterLeft': 'mtjumploopleft', 'CanterRight': 'mtjumploopright'}


def identity(path):
    return {'path': str(path), 'sha256': hashlib.sha256(path.read_bytes()).hexdigest()}


def pose_metrics(rider, saddle):
    point = lambda name: composite.bone_point(rider, 'Bip01 ' + name)
    pelvis = point('Pelvis')
    shoulder = (point('UpperArm.L') + point('UpperArm.R')) * .5
    values = {'torso_forward_degrees': math.degrees(math.atan2(shoulder.y - pelvis.y, shoulder.z - pelvis.z)),
              'pelvis_saddle_local': list(saddle.inverted() @ pelvis), 'limb_lengths': {}, 'knee_degrees': {},
              'points': {name: list(point(name)) for name in ('Pelvis', 'Spine', 'Neck', 'Head',
                        'Thigh.L', 'Calf.L', 'Foot.L', 'Hand.L', 'Thigh.R', 'Calf.R', 'Foot.R', 'Hand.R')}}
    for side in ('L', 'R'):
        hip, knee, ankle = [point(bone + '.' + side) for bone in ('Thigh', 'Calf', 'Foot')]
        values['limb_lengths'][side] = [(hip - knee).length, (ankle - knee).length]
        values['knee_degrees'][side] = 180 - math.degrees((hip - knee).angle(ankle - knee))
        shoulder, elbow, wrist = [point(bone + '.' + side) for bone in ('UpperArm', 'Forearm', 'Hand')]
        values['limb_lengths']['arm_' + side] = [(shoulder - elbow).length, (elbow - wrist).length]
    return values


def clearance(rider, body, horse_body):
    depsgraph = bpy.context.evaluated_depsgraph_get()
    bvh = BVHTree.FromObject(horse_body, depsgraph)
    points = evaluated_points(body)
    groups = ('Bip01 Pelvis', 'Bip01 Thigh.L', 'Bip01 Thigh.R', 'Bip01 Calf.L', 'Bip01 Calf.R')
    worst = {name: 1000 for name in groups}
    inverse = horse_body.matrix_world.inverted()
    for vertex in body.data.vertices:
        if not vertex.groups:
            continue
        dominant = max(vertex.groups, key=lambda group: group.weight)
        name = body.vertex_groups[dominant.group].name
        if name in worst:
            worst[name] = min(worst[name], surface_distance(bvh, inverse @ points[vertex.index]))
    return worst


def camera_at(camera, view):
    target = Vector((0, 8, 95))
    camera.data.type = 'ORTHO'
    camera.data.ortho_scale = 235 if view == 'side' else 195
    camera.location = target + {'side': Vector((320, -25, 25)), 'rear': Vector((0, -320, 40)),
                               'front': Vector((0, 320, 35))}[view]
    composite.look_at(camera, target)


def attachment_covariance(attachment, saddle):
    base = attachment.placement(saddle)
    maximum = 0
    for heading in (-1.1, .4):
        terrain = Matrix.Rotation(.13, 3, 'X') @ Matrix.Rotation(-.21, 3, 'Y')
        transform = (terrain @ z_rotation(heading)).to_4x4()
        actual = attachment.placement(transform @ saddle, heading, terrain)
        expected = transform @ base
        maximum = max(maximum, max(abs(a - b) for row, other in zip(actual, expected) for a, b in zip(row, other)))
    if maximum > .002:
        raise ValueError(f'attachment is not invariant under actor/terrain rotation: {maximum}')
    return maximum


def bake(rider, name, samples):
    action = bpy.data.actions.new(name)
    action.use_fake_user = True
    rider.animation_data.action = action
    rider.rotation_mode = 'QUATERNION'
    previous = {}
    for frame, matrix, basis in samples:
        composite.apply_basis(rider, basis)
        rider.matrix_world = matrix
        rider.keyframe_insert('location', frame=frame)
        rider.keyframe_insert('rotation_quaternion', frame=frame)
        for bone in rider.pose.bones:
            bone.rotation_mode = 'QUATERNION'
            q = bone.rotation_quaternion.copy()
            if bone.name in previous and q.dot(previous[bone.name]) < 0:
                q.negate()
                bone.rotation_quaternion = q
            previous[bone.name] = q
            for prop in ('location', 'rotation_quaternion', 'scale'):
                bone.keyframe_insert(prop, frame=frame, group=bone.name)
    for layer in action.layers:
        for strip in layer.strips:
            for bag in strip.channelbags:
                for curve in bag.fcurves:
                    for key in curve.keyframe_points:
                        key.interpolation = 'LINEAR'
    rider.animation_data.action = None
    return action


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--gait', choices=CLIPS, default='Canter')
    parser.add_argument('--output', type=Path, default=ROOT / 'build/horse-riding-motion/studies')
    parser.add_argument('--stills-only', action='store_true')
    parser.add_argument('--measure-only', action='store_true')
    args = parser.parse_args(sys.argv[sys.argv.index('--') + 1:])
    output = args.output / args.gait.lower()
    output.mkdir(parents=True, exist_ok=True)
    for obj in list(bpy.data.objects):
        bpy.data.objects.remove(obj, do_unlink=True)
    scene = bpy.context.scene
    scene.niftools_scene.game = 'FALLOUT_NV'
    scene.niftools_scene.scale_correction = 1
    horse, horse_meshes = composite.import_rider(str(HORSE / 'skeleton.nif'), str(HORSE / 'horse_creature.nif'))
    horse.name = 'Horse'
    horse_idle = composite.import_kf(horse, str(HORSE / 'mtidle.kf'), sample_fps=120)
    horse_path = HORSE / 'locomotion' / (CLIPS[args.gait] + '.kf')
    horse_action = composite.import_kf(horse, str(horse_path), sample_fps=120)
    source = ROOT / 'assets/work/wheelchair/rider_sources'
    rider, rider_meshes = composite.import_rider(str(source / 'vanilla_skeleton.nif'), str(source / 'vanilla_vaultsuit.nif'))
    rider.name = 'Rider'
    for part in ('lefthand', 'righthand', 'headhuman'):
        rider_meshes.extend(add_geometry(rider, ROOT / 'build/horse-riding-polish/sources' / (part + '.nif')))
    path = RIDER / ('SpecialIdle_DrvHorse_Rider_' + args.gait + '.kf')
    current = composite.import_kf(rider, str(path), sample_fps=120)
    canter = current if args.gait == 'Canter' else composite.import_kf(rider,
        str(RIDER / 'SpecialIdle_DrvHorse_Rider_Canter.kf'), sample_fps=120)
    profile = configparser.ConfigParser(interpolation=None, strict=False)
    profile.read(ROOT / 'config/NewVegasDrivables.ini')
    profile = profile['Vehicle21']
    horse.animation_data.action = horse_idle
    composite.set_scene_frame(composite.frame_range(horse_idle)[0] + .5 * 30)
    idle_saddle = node_matrix(horse, profile['sMountNode'])
    attachment = SaddleFrame(idle_saddle, profile)
    basis = composite.sample_basis(rider, canter, composite.frame_range(canter)[0])
    composite.apply_basis(rider, basis)
    horse.animation_data.action = horse_idle
    composite.set_scene_frame(composite.frame_range(horse_idle)[0] + .5 * 30)
    attachment.place_rider(rider, node_matrix(horse, profile['sMountNode']))
    bpy.context.view_layer.update()
    saddle_mesh = next(obj for obj in horse_meshes if obj.name == 'Saddle')
    body = next(obj for obj in rider_meshes if obj.name == 'UpperBody')
    horse_body = next(obj for obj in horse_meshes if obj.name == 'Horse Body')
    supports = Supports(horse, saddle_mesh, rider, body)
    composite.colour_rider(rider_meshes)
    material = composite.make_material('Horse clay', (.24, .115, .052), .8)
    for mesh in horse_meshes:
        mesh.data.materials.clear()
        mesh.data.materials.append(material)
        mesh.color = (.32, .17, .085, 1)
    for mesh in rider_meshes:
        mesh.color = (.10, .32, .60, 1)
    camera = composite.configure_render()[-1]
    scene.render.resolution_x, scene.render.resolution_y = 720, 640
    scene.render.engine = 'BLENDER_WORKBENCH'
    scene.display.shading.light = 'STUDIO'
    scene.display.shading.studio_light = 'paint.sl'
    scene.display.shading.color_type = 'OBJECT'
    scene.display.shading.show_shadows = True
    scene.display.shading.show_cavity = True
    scene.display.shading.cavity_type = 'BOTH'
    scene.display.shading.background_type = 'WORLD'
    scene.world.color = (.055, .065, .08)
    rstart, rend = composite.frame_range(current)
    hstart, hend = composite.frame_range(horse_action)
    count = round((rend - rstart) / 30 * 60)
    horse.animation_data.action = horse_action
    heights = []
    for index in range(count):
        composite.set_scene_frame(hstart + index / count * (hend - hstart))
        heights.append(node_matrix(horse, profile['sMountNode']).translation.z)
    mean_height = sum(heights) / count
    paths = [path, horse_path, HORSE / 'skeleton.nif', HORSE / 'horse_creature.nif', HORSE / 'mtidle.kf',
             source / 'vanilla_skeleton.nif', source / 'vanilla_vaultsuit.nif', ROOT / 'config/NewVegasDrivables.ini',
             ROOT / 'drivables/HorseMount.cpp', Path(__file__), ROOT / 'tools/horse_riding_preview_frame.py',
             ROOT / 'tools/horse_riding_posture_study.py', ROOT / 'tools/render_hap_horse_rider_composite.py',
             ROOT / 'tools/render_hap_riding_polish.py', ROOT.parent / 'MorbidMotionsFNV/tools/retarget_to_fnv.py']
    paths.extend(ROOT / 'build/horse-riding-polish/sources' / (part + '.nif')
                 for part in ('lefthand', 'righthand', 'headhuman'))
    report = {'gait': args.gait, 'inputs': [identity(p) for p in paths], 'fps': 60, 'frame_count': count,
              'vehicle21_profile': dict(profile),
              'duration': count / 60, 'saddle_bias_degrees': math.degrees(attachment.bias),
              'saddle_follow': attachment.follow, 'idle_saddle_matrix': list(map(list, idle_saddle)),
              'attachment_rotation_covariance_error': attachment_covariance(attachment, idle_saddle),
              'support_study': supports.description, 'original_treads': {k: list(v) for k, v in supports.original_treads.items()},
              'limitations': ['Offline flat-ground settled attachment; native scheduling and rendering are not simulated.',
                              'Horse/rider phase is matched deliberately; no runtime phase correction is evaluated.',
                              'Study leathers are shortened; head/hand geometry is vanilla; reins are not reauthored.',
                              'The chosen lean and absorption amounts are design hypotheses, not approved tuning.'], 'variants': {}}
    variants = ('current',) if args.gait not in ('Canter', 'Gallop', 'Sprint') else ('current', 'study')
    horse_samples, baked_horse = [], None
    for variant in variants:
        supports.key.value = float(variant == 'study')
        rows, samples = [], []
        for index in range(count + 1):
            fraction = index / count
            frame = rstart + fraction * (rend - rstart)
            basis = composite.sample_basis(rider, current, frame)
            horse.animation_data.action = horse_action
            composite.set_scene_frame(hstart + fraction * (hend - hstart))
            if variant == 'current':
                horse_samples.append((index, horse.matrix_world.copy(),
                                      {bone.name: bone.matrix_basis.copy() for bone in horse.pose.bones}))
            composite.apply_basis(rider, basis)
            saddle = node_matrix(horse, profile['sMountNode'])
            target = attachment.place_rider(rider, saddle)
            bpy.context.view_layer.update()
            changes = apply_study(rider, supports, args.gait, saddle.translation.z, mean_height) if variant == 'study' else {}
            bpy.context.view_layer.update()
            row = {'seconds': fraction * count / 60, **changes, **pose_metrics(rider, saddle),
                   'sole_tread_error': supports.contact_errors(), 'pivot': list(target.translation),
                   'treads_saddle_local': {side: list(saddle.inverted() @ point) for side, point in supports.targets().items()}}
            row['horse_body_clearance'] = clearance(rider, body, horse_body)
            rows.append(row)
            samples.append((index, rider.matrix_world.copy(),
                            {bone.name: bone.matrix_basis.copy() for bone in rider.pose.bones}))
            if not args.measure_only and index < count:
                views = ['side', 'rear'] if not args.stills_only or index == 0 else []
                if index in (0, count // 4, count // 2, 3 * count // 4):
                    if 'rear' not in views:
                        views.append('rear')
                    views.append('front')
                for view in views:
                    camera_at(camera, view)
                    directory = output / variant / view
                    directory.mkdir(parents=True, exist_ok=True)
                    scene.render.filepath = str(directory / f'{index:03}.png')
                    bpy.ops.render.render(write_still=True)
        report['variants'][variant] = rows
        if baked_horse is None:
            baked_horse = bake(horse, args.gait + ' horse at 60 Hz', horse_samples)
        action = bake(rider, args.gait + ' ' + variant + ' with settled attachment', samples)
        rider.animation_data.action = action
        horse.animation_data.action = baked_horse
        maximum = 0
        for index in range(count + 1):
            composite.set_scene_frame(samples[index][0])
            for name, expected in rows[index]['points'].items():
                maximum = max(maximum, (composite.bone_point(rider, 'Bip01 ' + name) - Vector(expected)).length)
        report.setdefault('baked_max_landmark_error', {})[variant] = maximum
        if maximum > .002:
            raise ValueError(f'baked scene does not reproduce measured poses: {maximum}')
        scene.render.fps = 60
        scene.frame_start, scene.frame_end = 0, count - 1
        composite.set_scene_frame(0)
        camera_at(camera, 'side')
        bpy.ops.wm.save_as_mainfile(filepath=str(output / (variant + '.blend')))
        rider.animation_data.action = None
    (output / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    print('STUDY COMPLETE', output)


if __name__ == '__main__':
    main()
