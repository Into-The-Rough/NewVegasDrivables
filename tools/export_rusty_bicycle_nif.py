import argparse
import os
import sys

import bpy


def parse_args():
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", required=True)
    parser.add_argument("--diffuse", required=True)
    parser.add_argument("--normal", required=True)
    return parser.parse_args(args)


def configure_material(diffuse_path, normal_path):
    material = bpy.data.materials.get("rusty_bicycle")
    if material is None:
        raise RuntimeError("rusty_bicycle material is missing")

    material.use_nodes = True
    nodes = material.node_tree.nodes
    nodes.clear()
    output = nodes.new("ShaderNodeOutputMaterial")
    shader = nodes.new("ShaderNodeBsdfPrincipled")
    diffuse = nodes.new("ShaderNodeTexImage")
    normal = nodes.new("ShaderNodeTexImage")
    normal_map = nodes.new("ShaderNodeNormalMap")

    diffuse.name = "Diffuse"
    diffuse.image = bpy.data.images.load(diffuse_path, check_existing=False)
    normal.name = "Normal"
    normal.image = bpy.data.images.load(normal_path, check_existing=False)
    normal.image.colorspace_settings.name = "Non-Color"
    shader.inputs["Roughness"].default_value = 0.72
    shader.inputs["Specular IOR Level"].default_value = 0.32

    links = material.node_tree.links
    links.new(diffuse.outputs["Color"], shader.inputs["Base Color"])
    links.new(normal.outputs["Color"], normal_map.inputs["Color"])
    links.new(normal_map.outputs["Normal"], shader.inputs["Normal"])
    links.new(shader.outputs["BSDF"], output.inputs["Surface"])
    #niftools 1.0 still probes the blender 4.x normal socket index
    links.new(normal.outputs["Color"], shader.inputs[5])

    material.nif_shader.bs_shadertype = "BSShaderPPLightingProperty"
    material.nif_shader.specular = True
    material.nif_shader.remappable_textures = True
    material.nif_shader.z_buffer_test = True
    material.nif_shader.z_buffer_write = True


def main():
    args = parse_args()
    os.makedirs(os.path.dirname(args.output), exist_ok=True)
    scene = bpy.context.scene
    scene.niftools_scene.game = "FALLOUT_NV"
    scene.niftools_scene.scale_correction = 1.0
    configure_material(args.diffuse, args.normal)

    bpy.ops.object.select_all(action="SELECT")
    result = bpy.ops.export_scene.nif(
        filepath=args.output,
        animation="GEOM_NIF",
        stripify=False,
        scale_correction=1.0,
        force_dds=True,
        use_selected=False,
        use_visible=True,
        use_renderable=False,
        use_active_collection=False,
        plugin_log_level="INFO",
        pyffi_log_level="WARNING",
    )
    if "FINISHED" not in result:
        raise RuntimeError(f"NIF export failed: {result}")


if __name__ == "__main__":
    main()
