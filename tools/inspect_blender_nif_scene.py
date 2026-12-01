import argparse
import json
import sys

import bpy


def parse_args():
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--skeleton", required=True)
    parser.add_argument("--body")
    parser.add_argument("--report", required=True)
    return parser.parse_args(args)


def matrix_rows(matrix):
    return [list(row) for row in matrix]


def main():
    args = parse_args()
    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.delete(use_global=False)
    bpy.context.scene.niftools_scene.game = "FALLOUT_NV"
    bpy.context.scene.niftools_scene.scale_correction = 1.0
    bpy.ops.import_scene.nif(
        filepath=args.skeleton,
        process="SKELETON_ONLY" if args.body else "EVERYTHING",
        animation=False,
        scale_correction=1.0,
    )
    armatures = [obj for obj in bpy.context.scene.objects if obj.type == "ARMATURE"]
    if args.body:
        if len(armatures) != 1:
            raise RuntimeError(f"expected one imported armature, got {len(armatures)}")
        bpy.ops.object.select_all(action="DESELECT")
        armatures[0].select_set(True)
        bpy.context.view_layer.objects.active = armatures[0]
        bpy.ops.import_scene.nif(
            filepath=args.body,
            process="GEOMETRY_ONLY",
            animation=False,
            scale_correction=1.0,
        )

    report = {
        "objects": [
            {
                "name": obj.name,
                "type": obj.type,
                "parent": obj.parent.name if obj.parent else None,
                "parent_type": obj.parent_type,
                "parent_bone": obj.parent_bone,
                "matrix_local": matrix_rows(obj.matrix_local),
                "rigid_body": {
                    "type": obj.rigid_body.type,
                    "collision_shape": obj.rigid_body.collision_shape,
                    "mass": obj.rigid_body.mass,
                } if obj.rigid_body else None,
                "modifiers": [
                    {
                        "name": modifier.name,
                        "type": modifier.type,
                        "object": modifier.object.name if modifier.type == "ARMATURE" and modifier.object else None,
                    }
                    for modifier in obj.modifiers
                ],
                "vertex_groups": [
                    {
                        "name": group.name,
                        "vertices": sum(
                            1 for vertex in obj.data.vertices
                            if any(link.group == group.index for link in vertex.groups)
                        ),
                    }
                    for group in obj.vertex_groups
                ] if obj.type == "MESH" else [],
            }
            for obj in bpy.context.scene.objects
        ],
        "armatures": [
            {
                "name": armature.name,
                "bones": [
                    {
                        "name": bone.name,
                        "parent": bone.parent.name if bone.parent else None,
                        "head": list(bone.head_local),
                        "tail": list(bone.tail_local),
                        "matrix_local": matrix_rows(bone.matrix_local),
                    }
                    for bone in armature.data.bones
                ],
            }
            for armature in armatures
        ],
    }
    with open(args.report, "w", encoding="utf-8") as stream:
        json.dump(report, stream, indent=2)
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
