"""Shared scene conventions for the offline contact study."""
import math
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import render_hap_horse_rider_composite as comp
from horse_motion_import import install
from horse_riding_posture_study import evaluated_points
from build_pogo_rider_kf import set_global_rotation, solve_chain

WORK = ROOT / 'assets/work/horse-affinity'
HORSE = ROOT / 'mod/meshes/drivables/hap_horse'
PET = ROOT / 'mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvHorse_Pet.kf'
HORSE_MASK = ('Bip01 Neck', 'Bip01 Neck1', 'Bip01 Neck2', 'Bip01 Head',
              'Bip01 Ear L', 'Bip01 Ear R')


def smooth(value):
    x = min(1.0, max(0.0, value))
    return x*x*x*(10+x*(-15+6*x))


def snapshot(actor):
    return {b.name: b.matrix_basis.copy() for b in actor.pose.bones}


def mix(a, b, value):
    result = {}
    for name, start in a.items():
        p, q, s = start.decompose()
        end_p, end_q, end_s = b[name].decompose()
        result[name] = Matrix.LocRotScale(p.lerp(end_p, value),
                                         q.slerp(end_q, value), s.lerp(end_s, value))
    return result


def point(actor, name):
    return actor.matrix_world @ actor.pose.bones[name].head


def surface(obj):
    vertices = evaluated_points(obj)
    return BVHTree.FromPolygons(vertices, [tuple(p.vertices) for p in obj.data.polygons])


def rotate_world(actor, name, degrees, axis):
    bone = actor.pose.bones[name]
    rotation = actor.matrix_world.to_3x3()
    delta = Matrix.Rotation(math.radians(degrees), 3, axis)
    set_global_rotation(bone, rotation.inverted() @ delta @ rotation @ bone.matrix.to_3x3())
    bpy.context.view_layer.update()


def fit_wrist_skin(actor, relative_hand):
    fore = actor.pose.bones['Bip01 Forearm.R']
    hand = actor.pose.bones['Bip01 Hand.R']
    twist = actor.pose.bones['Bip01 ForeTwist.R']
    expected = fore.matrix.to_3x3() @ relative_hand
    delta = hand.matrix.to_quaternion() @ expected.to_quaternion().inverted()
    if delta.w < 0:
        delta.negate()
    axis = (hand.head-fore.head).normalized()
    angle = 2*math.atan2(Vector(delta[1:]).dot(axis), delta.w)
    #the vanilla body and hand cuff both weight foretwist; hand-only roll tears the join.
    set_global_rotation(twist, Matrix.Rotation(angle,3,axis) @ twist.matrix.to_3x3())
    bpy.context.view_layer.update()
    return angle


def player_placement(actor, anchor=(-39.5, 107, 0), yaw=-math.pi/2):
    #the nif bind root adds height and a quarter-turn before the engine-owned nonaccum.
    root = actor.pose.bones['Bip01'].head.copy()
    return Matrix.Translation(Vector(anchor)) @ Matrix.Rotation(yaw-math.pi/2, 4, 'Z') @ Matrix.Translation(-root)


def material(obj, colour):
    obj.color = (*colour, 1)
    obj.data.materials.clear()
    obj.data.materials.append(comp.make_material(obj.name+' study', colour))


def configure_render():
    scene = bpy.context.scene
    scene.render.engine = 'BLENDER_WORKBENCH'
    scene.render.resolution_x, scene.render.resolution_y = 960, 800
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = 'PNG'
    shade = scene.display.shading
    shade.light = 'STUDIO'
    shade.studio_light = 'paint.sl'
    shade.color_type = 'OBJECT'
    shade.show_shadows = True
    shade.show_cavity = True
    shade.cavity_type = 'BOTH'
    shade.background_type = 'WORLD'
    if scene.world is None:
        scene.world = bpy.data.worlds.new('Contact study')
    scene.world.color = (.045, .052, .066)
    bpy.ops.object.camera_add()
    scene.camera = bpy.context.object
    scene.camera.name = 'Contact camera'
    camera_at('three-quarter')
    return scene


def camera_at(view):
    camera = bpy.context.scene.camera
    target = Vector((-14, 43, 66))
    offsets = {'side': (-330, -5, 18), 'front': (-20, 350, 32),
               'three-quarter': (-265, 270, 80), 'contact': (-40, 330, 50)}
    if view == 'contact':
        target = Vector((-17, 97, 103))
    camera.location = target + Vector(offsets[view])
    camera.data.type = 'ORTHO'
    camera.data.ortho_scale = 225 if view != 'contact' else 70
    comp.look_at(camera, target)


def setup():
    install()
    for obj in list(bpy.data.objects):
        bpy.data.objects.remove(obj, do_unlink=True)
    scene = bpy.context.scene
    scene.niftools_scene.game = 'FALLOUT_NV'
    scene.niftools_scene.scale_correction = 1
    horse, horse_meshes = comp.import_rider(str(HORSE/'skeleton.nif'), str(HORSE/'horse_creature.nif'))
    horse.name = 'Horse'
    horse.animation_data_create()
    idle = comp.import_kf(horse, str(HORSE/'mtidle.kf'), sample_fps=960)
    base = comp.sample_basis(horse, idle, comp.frame_range(idle)[0])
    reins = comp.import_kf(horse, str(HORSE/'reins_stowed.kf'), sample_fps=960)
    stowed = comp.sample_basis(horse, reins, comp.frame_range(reins)[0])
    base.update({name: value for name, value in stowed.items() if name.startswith(('Reins_', 'DrvHorseRein'))})
    comp.apply_basis(horse, base)
    from horse_affinity_samples import import_sample
    player, meshes, sample_report = import_sample('vanilla_male')
    player.name = 'Player'
    player.animation_data_create()
    action = comp.import_kf(player, str(PET), sample_fps=960)
    player_base = comp.sample_basis(player, action, comp.frame_range(action)[0])
    comp.apply_basis(player, player_base)
    player.matrix_world = player_placement(player)
    for mesh in horse_meshes:
        material(mesh, (.29, .15, .072) if mesh.name.startswith('Horse') else (.08, .057, .034))
        #mounted rein shapes carry the nif hidden bit until the mounted owner shows them.
        if 'Tether' in mesh.name or mesh.name.startswith('Mounted Reins'):
            mesh.hide_render = True
            mesh.hide_set(True)
    for mesh in meshes:
        material(mesh, (.36, .47, .57))
    configure_render()
    return horse, player, horse_meshes, meshes, base, player_base
