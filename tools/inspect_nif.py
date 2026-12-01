import argparse
import json
import sys

import nifgen.formats.nif as NifFormat


def parse_args():
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--input", required=True)
    parser.add_argument("--report", required=True)
    return parser.parse_args(args)


def value(item):
    if hasattr(item, "value"):
        return item.value
    try:
        return int(item)
    except (TypeError, ValueError):
        return str(item)


def main():
    args = parse_args()
    with open(args.input, "rb") as stream:
        data = NifFormat.NifFile.from_stream(stream)

    blocks = []
    seen = set()
    for root in data.roots:
        for block in root.tree(unique=True):
            if id(block) in seen:
                continue
            seen.add(id(block))
            item = {
                "type": type(block).__name__,
                "name": str(getattr(block, "name", "")),
            }
            if hasattr(block, "translation"):
                item["translation"] = [
                    float(block.translation.x),
                    float(block.translation.y),
                    float(block.translation.z),
                ]
            if hasattr(block, "rotation"):
                rotation = block.rotation
                item["rotation"] = [
                    [float(rotation.m_11), float(rotation.m_12), float(rotation.m_13)],
                    [float(rotation.m_21), float(rotation.m_22), float(rotation.m_23)],
                    [float(rotation.m_31), float(rotation.m_32), float(rotation.m_33)],
                ]
            if hasattr(block, "scale"):
                item["scale"] = float(block.scale)
            if hasattr(block, "num_vertices"):
                item["vertices"] = int(block.num_vertices)
            if hasattr(block, "num_triangles"):
                item["triangles"] = int(block.num_triangles)
            if hasattr(block, "shader_flags"):
                item["shader_flags"] = value(block.shader_flags)
            if hasattr(block, "shader_flags_1"):
                item["shader_flags_1"] = value(block.shader_flags_1)
            if hasattr(block, "shader_flags_2"):
                item["shader_flags_2"] = value(block.shader_flags_2)
            if hasattr(block, "textures"):
                item["textures"] = [str(texture) for texture in block.textures]
            if hasattr(block, "integer_data"):
                item["integer_data"] = int(block.integer_data)
            if hasattr(block, "center"):
                center = block.center
                if all(hasattr(center, axis) for axis in "xyz"):
                    item["center"] = [float(center.x), float(center.y), float(center.z)]
            if hasattr(block, "dimensions"):
                dimensions = block.dimensions
                if all(hasattr(dimensions, axis) for axis in "xyz"):
                    item["dimensions"] = [
                        float(dimensions.x),
                        float(dimensions.y),
                        float(dimensions.z),
                    ]
            if hasattr(block, "radius"):
                item["radius"] = float(block.radius)
            if hasattr(block, "havok_filter"):
                item["collision_layer"] = value(block.havok_filter.layer)
                item["collision_filter_flags"] = value(block.havok_filter.flags)
            if hasattr(block, "rigid_body_info"):
                info = block.rigid_body_info
                item["mass"] = float(info.mass)
                item["motion_system"] = value(info.motion_system)
                item["quality_type"] = value(info.quality_type)
                item["friction"] = float(info.friction)
                item["restitution"] = float(info.restitution)
                item["rigid_body_translation"] = [
                    float(info.translation.x),
                    float(info.translation.y),
                    float(info.translation.z),
                ]
            if hasattr(block, "bones") and hasattr(block, "num_bones"):
                item["bones"] = [
                    str(getattr(bone, "name", ""))
                    for bone in block.bones[:int(block.num_bones)]
                    if bone
                ]
            if hasattr(block, "skeleton_root") and block.skeleton_root:
                item["skeleton_root"] = str(getattr(block.skeleton_root, "name", ""))
            if hasattr(block, "children") and hasattr(block, "num_children"):
                item["children"] = [
                    str(getattr(child, "name", ""))
                    for child in block.children[:int(block.num_children)]
                    if child
                ]
            if hasattr(block, "flags"):
                item["flags"] = value(block.flags)
            if hasattr(block, "target") and block.target:
                item["target"] = str(getattr(block.target, "name", ""))
            blocks.append(item)

    report = {
        "version": int(data.version),
        "user_version": int(data.user_version),
        "bs_version": int(data.bs_header.bs_version),
        "roots": [str(root.name) for root in data.roots],
        "blocks": blocks,
    }
    with open(args.report, "w", encoding="utf-8") as stream:
        json.dump(report, stream, indent=2)
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
