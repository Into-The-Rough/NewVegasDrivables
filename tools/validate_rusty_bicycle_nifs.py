import argparse
import json
import sys

import nifgen.formats.nif as NifFormat
from nifgen.formats.nif import classes as NifClasses


EXPECTED_SKINS = {
    "BicycleFrame": "Body",
    "Crank_Geometry": "Crank",
    "SteeringAssembly": "SteerFL",
    "WheelFL_Geometry": "WheelFL",
    "WheelRL_Geometry": "WheelRL",
}


def parse_args():
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--skeleton", required=True)
    parser.add_argument("--body", required=True)
    parser.add_argument("--report", required=True)
    return parser.parse_args(args)


def load_nif(filepath):
    with open(filepath, "rb") as stream:
        return NifFormat.NifFile.from_stream(stream)


def blocks(data):
    return [block for root in data.roots for block in root.tree(unique=True)]


def validate_version(data, label, failures):
    actual = (int(data.version), int(data.user_version), int(data.bs_header.bs_version))
    expected = (0x14020007, 11, 34)
    if actual != expected:
        failures.append(f"{label} version is {actual}, expected {expected}")


def main():
    args = parse_args()
    failures = []
    skeleton = load_nif(args.skeleton)
    body = load_nif(args.body)
    skeleton.validate()
    body.validate()
    validate_version(skeleton, "skeleton", failures)
    validate_version(body, "body", failures)

    skeleton_blocks = blocks(skeleton)
    skeleton_nodes = {
        str(block.name): block
        for block in skeleton_blocks
        if isinstance(block, NifClasses.NiNode)
    }
    skeleton_parents = {
        child: block
        for block in skeleton_blocks
        if isinstance(block, NifClasses.NiNode)
        for child in block.children
        if child is not None
    }
    required_nodes = {
        "Bip01", "Base", "RotControl", "BodyAdjust", "Body",
		"Crank", "SteerAlign", "SteerFL", "BicycleGripL", "BicycleGripR",
		"WheelFL", "WheelRL", "Rider",
    }
    if len(skeleton.roots) != 1 or not isinstance(skeleton.roots[0], NifClasses.BSFadeNode):
        failures.append("skeleton root is not one BSFadeNode")
    elif str(skeleton.roots[0].name) != "skeleton":
        failures.append(f"skeleton root is named {skeleton.roots[0].name}")
    missing_nodes = sorted(required_nodes - set(skeleton_nodes))
    if missing_nodes:
        failures.append(f"skeleton is missing nodes: {', '.join(missing_nodes)}")
    else:
        rotation = skeleton_nodes["Bip01"].rotation
        actual_rotation = (
            float(rotation.m_11), float(rotation.m_12), float(rotation.m_13),
            float(rotation.m_21), float(rotation.m_22), float(rotation.m_23),
            float(rotation.m_31), float(rotation.m_32), float(rotation.m_33),
        )
        expected_rotation = (1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0)
        if any(abs(actual - expected) > 0.001 for actual, expected in zip(actual_rotation, expected_rotation)):
            failures.append(f"Bip01 is not identity: {actual_rotation}")
        rotation = skeleton_nodes["Base"].rotation
        actual_rotation = (
            float(rotation.m_11), float(rotation.m_12), float(rotation.m_13),
            float(rotation.m_21), float(rotation.m_22), float(rotation.m_23),
            float(rotation.m_31), float(rotation.m_32), float(rotation.m_33),
        )
        expected_rotation = (0.0, 1.0, 0.0, -1.0, 0.0, 0.0, 0.0, 0.0, 1.0)
        if any(abs(actual - expected) > 0.001 for actual, expected in zip(actual_rotation, expected_rotation)):
            failures.append(f"Base does not match the vehicle axis transform: {actual_rotation}")
        for name in ("BicycleGripL", "BicycleGripR"):
            parent = skeleton_parents.get(skeleton_nodes[name])
            if parent is None or str(parent.name) != "SteerFL":
                failures.append(f"{name} is not parented to SteerFL")

    bsx = [block for block in skeleton_blocks if isinstance(block, NifClasses.BSXFlags)]
    bounds = [block for block in skeleton_blocks if isinstance(block, NifClasses.BSBound)]
    collisions = [
        block for block in skeleton_blocks
        if isinstance(block, NifClasses.BhkBlendCollisionObject)
    ]
    rigid_bodies = [
        block for block in skeleton_blocks
        if isinstance(block, NifClasses.BhkRigidBody)
    ]
    constraints = [
        block for block in skeleton_blocks
        if isinstance(block, NifClasses.BhkConstraint)
    ]
    if len(bsx) != 1 or int(bsx[0].integer_data) != 16:
        failures.append("skeleton does not have the expected BSX flags")
    if len(bounds) != 1:
        failures.append("skeleton does not have one BSBound")
    if collisions or rigid_bodies or constraints:
        failures.append("skeleton contains a custom ragdoll or Havok rigid body")

    body_blocks = blocks(body)
    geometries = [
        block for block in body_blocks
        if isinstance(block, NifClasses.NiTriShape)
    ]
    body_nodes = [
        block for block in body_blocks
        if isinstance(block, NifClasses.NiNode)
    ]
    if len(body.roots) != 1 or str(body.roots[0].name) != "rusty_bicycle":
        failures.append("body root is not rusty_bicycle")
    if len(body_nodes) != 7:
        failures.append(f"body has {len(body_nodes)} nodes, expected one root and six flat bones")
    if len(geometries) != 5:
        failures.append(f"body has {len(geometries)} geometry blocks, expected five")

    geometry_report = {}
    vertices = 0
    triangles = 0
    for geometry in geometries:
        name = str(geometry.name)
        vertices += int(geometry.data.num_vertices)
        triangles += int(geometry.data.num_triangles)
        skin = geometry.skin_instance
        bone_names = [str(bone.name) for bone in skin.bones if bone] if skin else []
        geometry_report[name] = {
            "vertices": int(geometry.data.num_vertices),
            "triangles": int(geometry.data.num_triangles),
            "bones": bone_names,
            "skin": type(skin).__name__ if skin else None,
            "partition": type(skin.skin_partition).__name__ if skin and skin.skin_partition else None,
        }
        expected_bone = EXPECTED_SKINS.get(name)
        if expected_bone is None:
            failures.append(f"unexpected geometry {name}")
        elif bone_names != [expected_bone]:
            failures.append(f"{name} is skinned to {bone_names}, expected {expected_bone}")
        if not isinstance(skin, NifClasses.BSDismemberSkinInstance):
            failures.append(f"{name} does not use BSDismemberSkinInstance")
        if not skin or not skin.skin_partition:
            failures.append(f"{name} has no skin partition")

    if vertices != 3561 or triangles != 4970:
        failures.append(f"body totals are {vertices} vertices and {triangles} triangles, expected 3561 and 4970")
    rider_geometry = next((geometry for geometry in geometries if str(geometry.name) == "RiderProxy"), None)
    if rider_geometry is not None:
        failures.append("body still contains RiderProxy geometry")

    texture_sets = [
        block for block in body_blocks
        if isinstance(block, NifClasses.BSShaderTextureSet)
    ]
    expected_textures = {
        "textures\\drivables\\rusty_bicycle_d.dds",
        "textures\\drivables\\rusty_bicycle_n.dds",
    }
    texture_paths = {
        str(texture)
        for texture_set in texture_sets
        for texture in texture_set.textures
        if str(texture)
    }
    if len(texture_sets) != 5 or texture_paths != expected_textures:
        failures.append(f"body texture paths are {sorted(texture_paths)}")
    if any("thefrontier" in path.lower() for path in texture_paths):
        failures.append("body contains a Frontier texture reference")

    report = {
        "passed": not failures,
        "failures": failures,
        "version": "20.2.0.7",
        "user_version": 11,
        "bethesda_version": 34,
        "skeleton_nodes": sorted(skeleton_nodes),
        "skeleton_collision": {
            "bsbound": len(bounds),
            "blend_collision": len(collisions),
            "rigid_body": len(rigid_bodies),
            "constraints": len(constraints),
        },
        "body_nodes": [str(node.name) for node in body_nodes],
        "geometry": geometry_report,
        "vertices": vertices,
        "triangles": triangles,
        "textures": sorted(texture_paths),
    }
    with open(args.report, "w", encoding="utf-8") as stream:
        json.dump(report, stream, indent=2)
    print(json.dumps(report, indent=2))
    if failures:
        raise RuntimeError("; ".join(failures))


if __name__ == "__main__":
    main()
