"""Blender entry point for the imported cars; reuse the established contact fitter."""
import importlib.util
import sys
import re
from pathlib import Path

import bpy
from mathutils import Matrix


def mirror_action(armature):
    action = armature.animation_data.action
    animated = set()
    for layer in action.layers:
        for strip in layer.strips:
            for slot in action.slots:
                bag = strip.channelbag(slot)
                if bag:
                    for curve in bag.fcurves:
                        match = re.match(r'pose.bones\["([^"]+)"\]', curve.data_path)
                        if match:
                            animated.add(match[1])
    reflect = Matrix.Diagonal((-1.0, 1.0, 1.0, 1.0))
    bones = sorted(armature.pose.bones, key=lambda bone: len(bone.parent_recursive))
    frames = range(int(bpy.context.scene.frame_start), int(bpy.context.scene.frame_end) + 1)
    samples = []
    for frame in frames:
        bpy.context.scene.frame_set(frame)
        bpy.context.view_layer.update()
        poses = {bone.name: bone.matrix.copy() for bone in bones}
        mirrored = {}
        for bone in bones:
            other = bone.name[:-2] + (".R" if bone.name.endswith(".L") else ".L") \
                if bone.name.endswith((".L", ".R")) else bone.name
            if other not in armature.data.bones:
                other = bone.name
            source = armature.data.bones[other].matrix_local
            target = armature.data.bones[bone.name].matrix_local
            mirrored[bone.name] = reflect @ poses[other] @ source.inverted() @ reflect @ target
        samples.append((frame, mirrored))
    previous = {}
    for frame, poses in samples:
        bpy.context.scene.frame_set(frame)
        for bone in bones:
            bone.matrix = poses[bone.name]
            bone.rotation_mode = "QUATERNION"
            q = bone.rotation_quaternion.copy()
            if bone.name in previous and q.dot(previous[bone.name]) < 0:
                q.negate()
                bone.rotation_quaternion = q
            previous[bone.name] = q
            if bone.name in animated:
                for channel in ("location", "rotation_quaternion", "scale"):
                    bone.keyframe_insert(channel, frame=frame, group=bone.name)
            bpy.context.view_layer.update()
    return action


def main():
    args = sys.argv[sys.argv.index("--") + 1:]
    mirror = "--mirror-driver" in args
    if mirror:
        args.remove("--mirror-driver")
    armature = next(obj for obj in bpy.context.scene.objects if obj.type == "ARMATURE")
    sequence = args[args.index("--sequence") + 1]
    armature.animation_data.action.name = sequence
    if mirror:
        mirror_action(armature)
    if "--reference-only" in args:
        output = args[args.index("--reference-only") + 1]
        bpy.ops.wm.save_as_mainfile(filepath=output)
        return
    path = Path(__file__).with_name("fit_type736_driver_idle.py")
    spec = importlib.util.spec_from_file_location("imported_driver_existing_fitter", path)
    fitter = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(fitter)
    sys.argv = [sys.argv[0], "--", *args]
    fitter.main()


if __name__ == "__main__":
    main()
