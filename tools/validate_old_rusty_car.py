import argparse
import json
import math
import struct
import sys
from pathlib import Path
from wreck_asset_contract import valid_hulk_collision

import nifgen.formats.nif as NifFormat
from nifgen.formats.nif import classes as NifClasses


EXPECTED_SKINS = {
    "OldRustyCarBody": "Body",
    "OldRustyCarDetail": "Body",
    "WheelFL_Geometry": "WheelFL",
    "WheelFL_Detail": "WheelFL",
    "WheelFR_Geometry": "WheelFR",
    "WheelFR_Detail": "WheelFR",
    "WheelRL_Geometry": "WheelRL",
    "WheelRL_Detail": "WheelRL",
    "WheelRR_Geometry": "WheelRR",
    "WheelRR_Detail": "WheelRR",
}

EXPECTED_TEXTURES = {
    "textures\\drivables\\old_rusty_car_d.dds",
    "textures\\drivables\\old_rusty_car_n.dds",
    "textures\\drivables\\old_rusty_car_detail_d.dds",
    "textures\\drivables\\old_rusty_car_detail_n.dds",
}


def load_nif(path):
    with open(path, "rb") as stream:
        return NifFormat.NifFile.from_stream(stream)


def blocks(data):
    return [block for root in data.roots for block in root.tree(unique=True)]


def texture_paths(data):
    return {
        str(texture)
        for block in blocks(data)
        if isinstance(block, NifClasses.BSShaderTextureSet)
        for texture in block.textures
        if str(texture)
    }


def validate_version(data, name, failures):
    version = (int(data.version), int(data.user_version), int(data.bs_header.bs_version))
    if version != (0x14020007, 11, 34):
        failures.append(f"{name} version is {version}")


def validate_dds(path, size, mipmaps, fourcc, failures):
    data = path.read_bytes()
    if len(data) < 128 or data[:4] != b"DDS ":
        failures.append(f"{path.name} is not a DDS")
        return None
    height, width = struct.unpack_from("<II", data, 12)
    actual_mipmaps = struct.unpack_from("<I", data, 28)[0]
    actual_fourcc = data[84:88]
    if (width, height) != (size, size):
        failures.append(f"{path.name} is {width}x{height}, expected {size}x{size}")
    if actual_mipmaps != mipmaps:
        failures.append(f"{path.name} has {actual_mipmaps} mip levels, expected {mipmaps}")
    if actual_fourcc != fourcc:
        failures.append(f"{path.name} uses {actual_fourcc!r}, expected {fourcc!r}")
    return {
        "width": width,
        "height": height,
        "mipmaps": actual_mipmaps,
        "fourcc": actual_fourcc.decode("ascii"),
    }


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--skeleton", required=True)
    parser.add_argument("--body", required=True)
    parser.add_argument("--hulk", required=True)
    parser.add_argument("--textures", required=True)
    parser.add_argument("--report", required=True)
    values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    args = parser.parse_args(values)

    failures = []
    skeleton = load_nif(args.skeleton)
    body = load_nif(args.body)
    hulk = load_nif(args.hulk)
    for name, data in (("skeleton", skeleton), ("body", body), ("hulk", hulk)):
        data.validate()
        validate_version(data, name, failures)

    skeleton_blocks = blocks(skeleton)
    skeleton_nodes = {
        str(block.name): block for block in skeleton_blocks
        if isinstance(block, NifClasses.NiNode)
    }
    required_nodes = {
        "Bip01", "Base", "RotControl", "Body", "SteerFL", "SteerFR",
        "WheelFL", "WheelFR", "WheelRL", "WheelRR",
    }
    if not required_nodes.issubset(skeleton_nodes):
        failures.append(f"skeleton nodes are {sorted(skeleton_nodes)}")
    if len(skeleton.roots) != 1 or not isinstance(skeleton.roots[0], NifClasses.BSFadeNode):
        failures.append("skeleton root is not one BSFadeNode")
    bounds = [block for block in skeleton_blocks if isinstance(block, NifClasses.BSBound)]
    bound_report = None
    if len(bounds) != 1:
        failures.append(f"skeleton has {len(bounds)} BSBound blocks")
    else:
        bound = bounds[0]
        centre = [float(bound.center.x), float(bound.center.y), float(bound.center.z)]
        dimensions = [
            float(bound.dimensions.x),
            float(bound.dimensions.y),
            float(bound.dimensions.z),
        ]
        expected_centre = [0.0, -14.1735, 66.5157]
        expected_dimensions = [80.08195, 206.26431, 66.5157]
        if not all(math.isclose(actual, expected, abs_tol=0.02)
                for actual, expected in zip(centre, expected_centre)):
            failures.append(f"skeleton bound centre is {centre}, expected {expected_centre}")
        if not all(math.isclose(actual, expected, abs_tol=0.02)
                for actual, expected in zip(dimensions, expected_dimensions)):
            failures.append(f"skeleton bound dimensions are {dimensions}, expected {expected_dimensions}")
        bound_report = {"centre": centre, "dimensions": dimensions}
    skeleton_collisions = [block for block in skeleton_blocks
        if isinstance(block, NifClasses.BhkBlendCollisionObject)]
    skeleton_rigid_body_ts = [block for block in skeleton_blocks
        if isinstance(block, NifClasses.BhkRigidBodyT)]
    skeleton_rigid_bodies = [block for block in skeleton_blocks
        if isinstance(block, NifClasses.BhkRigidBody)
        and not isinstance(block, NifClasses.BhkRigidBodyT)]
    skeleton_lists = [block for block in skeleton_blocks
        if isinstance(block, NifClasses.BhkListShape)]
    skeleton_transforms = [block for block in skeleton_blocks
        if isinstance(block, NifClasses.BhkTransformShape)]
    skeleton_boxes = [block for block in skeleton_blocks
        if isinstance(block, NifClasses.BhkBoxShape)]
    skeleton_collision_counts = (
        len(skeleton_collisions), len(skeleton_rigid_body_ts),
        len(skeleton_rigid_bodies), len(skeleton_lists),
        len(skeleton_transforms), len(skeleton_boxes),
    )
    if skeleton_collision_counts != (2, 1, 1, 1, 3, 4):
        failures.append(f"skeleton collision is {skeleton_collision_counts}")
    for node_name in ("RotControl", "Body"):
        node = skeleton_nodes.get(node_name)
        if node is None or not isinstance(node.collision_object,
                NifClasses.BhkBlendCollisionObject):
            failures.append(f"{node_name} is missing blend collision")
    skeleton_fx = {}
    for node_name, value in (
            ("TireSmokeFL", 24), ("TireSmokeFR", 24),
            ("TireSmokeRL", 24), ("TireSmokeRR", 24),
            ("TireDustFL", 4), ("TireDustFR", 4),
            ("TireDustRL", 4), ("TireDustRR", 4),
            ("EngineSmoke", 5)):
        node = skeleton_nodes.get(node_name)
        if not isinstance(node, NifClasses.BSValueNode) \
                or int(node.value) != value \
                or not math.isclose(float(node.scale), 0.0, abs_tol=0.0001):
            failures.append(f"{node_name} is missing or invalid")
        else:
            skeleton_fx[node_name] = value

    body_geometries = [block for block in blocks(body) if isinstance(block, NifClasses.NiGeometry)]
    if len(body_geometries) != len(EXPECTED_SKINS):
        failures.append(f"body has {len(body_geometries)} geometry blocks")
    triangles = 0
    vertices = 0
    geometry_report = {}
    for geometry in body_geometries:
        name = str(geometry.name)
        triangles += int(geometry.data.num_triangles)
        vertices += int(geometry.data.num_vertices)
        bones = [str(bone.name) for bone in geometry.skin_instance.bones] if geometry.is_skin() else []
        expected = EXPECTED_SKINS.get(name)
        if expected is None or bones != [expected]:
            failures.append(f"{name} is skinned to {bones}, expected {expected}")
        geometry_report[name] = {
            "vertices": int(geometry.data.num_vertices),
            "triangles": int(geometry.data.num_triangles),
            "bones": bones,
        }
    if triangles != 13736:
        failures.append(f"body has {triangles} triangles")
    if vertices != 14333:
        failures.append(f"body has {vertices} vertices")
    if texture_paths(body) != EXPECTED_TEXTURES:
        failures.append(f"body textures are {sorted(texture_paths(body))}")

    hulk_blocks = blocks(hulk)
    hulk_geometries = [block for block in hulk_blocks if isinstance(block, NifClasses.NiGeometry)]
    hulk_triangles = sum(int(geometry.data.num_triangles) for geometry in hulk_geometries)
    if hulk_triangles != 13736:
        failures.append(f"hulk has {hulk_triangles} triangles")
    collision_objects = [block for block in hulk_blocks if isinstance(block, NifClasses.BhkCollisionObject)]
    rigid_bodies = [block for block in hulk_blocks if isinstance(block, NifClasses.BhkRigidBody)]
    box_shapes = [block for block in hulk_blocks if isinstance(block, NifClasses.BhkBoxShape)]
    if not valid_hulk_collision(collision_objects, rigid_bodies, box_shapes):
        failures.append(
            f"hulk collision is {len(collision_objects)}/{len(rigid_bodies)}/{len(box_shapes)}"
        )
    if texture_paths(hulk) != EXPECTED_TEXTURES:
        failures.append(f"hulk textures are {sorted(texture_paths(hulk))}")

    texture_dir = Path(args.textures)
    dds_report = {
        "old_rusty_car_d.dds": validate_dds(texture_dir / "old_rusty_car_d.dds", 1024, 11, b"DXT1", failures),
        "old_rusty_car_n.dds": validate_dds(texture_dir / "old_rusty_car_n.dds", 1024, 11, b"DXT5", failures),
        "old_rusty_car_detail_d.dds": validate_dds(texture_dir / "old_rusty_car_detail_d.dds", 512, 10, b"DXT1", failures),
        "old_rusty_car_detail_n.dds": validate_dds(texture_dir / "old_rusty_car_detail_n.dds", 512, 10, b"DXT5", failures),
    }
    report = {
        "passed": not failures,
        "failures": failures,
        "skeleton_nodes": sorted(skeleton_nodes),
        "skeleton_bound": bound_report,
        "skeleton_collision": {
            "blend_objects": len(skeleton_collisions),
            "rigid_body_t": len(skeleton_rigid_body_ts),
            "rigid_body": len(skeleton_rigid_bodies),
            "list_shapes": len(skeleton_lists),
            "transform_shapes": len(skeleton_transforms),
            "box_shapes": len(skeleton_boxes),
        },
        "skeleton_fx": skeleton_fx,
        "geometry": geometry_report,
        "triangles": triangles,
        "vertices": vertices,
        "body_textures": sorted(texture_paths(body)),
        "hulk_triangles": hulk_triangles,
        "hulk_collision": {
            "objects": len(collision_objects),
            "rigid_bodies": len(rigid_bodies),
            "box_shapes": len(box_shapes),
        },
        "hulk_textures": sorted(texture_paths(hulk)),
        "dds": dds_report,
    }
    Path(args.report).parent.mkdir(parents=True, exist_ok=True)
    Path(args.report).write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, indent=2))
    if failures:
        raise RuntimeError("; ".join(failures))


if __name__ == "__main__":
    main()
