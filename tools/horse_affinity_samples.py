import argparse
import hashlib
import io
import json
import sys
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
SAMPLES = ROOT / "assets/source/horse-affinity/samples"
GAME_DATA = Path("/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data")
SKELETON = "meshes/characters/_male/skeleton.nif"
SAMPLE_PARTS = {
    "vanilla_male": {
        "body": "meshes/characters/_male/upperbody.nif",
        "head": "meshes/characters/head/headhuman.nif",
        "right_hand": "meshes/characters/_male/righthand.nif",
        "left_hand": "meshes/characters/_male/lefthand.nif",
        "left_eye": "meshes/characters/head/eyelefthuman.nif",
        "right_eye": "meshes/characters/head/eyerighthuman.nif",
    },
    "vanilla_female": {
        "body": "meshes/characters/_male/femaleupperbody.nif",
        "head": "meshes/characters/head/headfemale.nif",
        "right_hand": "meshes/characters/_male/femalerighthand.nif",
        "left_hand": "meshes/characters/_male/femalelefthand.nif",
        "left_eye": "meshes/characters/head/eyelefthumanfemale.nif",
        "right_eye": "meshes/characters/head/eyerighthumanfemale.nif",
    },
    "combat_armour_male": {
        "body": "meshes/armor/combatarmor/m/outfitm.nif",
        "head": "meshes/characters/head/headhuman.nif",
        "right_hand": "meshes/characters/_male/righthand.nif",
        "left_hand": "meshes/characters/_male/lefthand.nif",
        "left_eye": "meshes/characters/head/eyelefthuman.nif",
        "right_eye": "meshes/characters/head/eyerighthuman.nif",
    },
}


def digest(data):
    return hashlib.sha256(data).hexdigest()


def extract_samples(game_data=GAME_DATA, destination=SAMPLES):
    from bsa_archive import BSAReader
    from pyffi.formats.nif import NifFormat

    archives = {
        name: BSAReader(game_data / name)
        for name in ("Fallout - Meshes.bsa", "Fallout - Textures.bsa", "Fallout - Textures2.bsa")
    }
    manifest = {
        "purpose": "package A private offline contact study; no native playback claim",
        "source": "locally installed Fallout: New Vegas vanilla game archives",
        "license": "proprietary game assets, private local review only; no redistribution grant",
        "source_game_data": str(game_data),
        "import": {
            "blender": "5.2",
            "addon": "Niftools",
            "scale_correction": 1.0,
            "blender_units_per_game_unit": 1.0,
            "skeleton": SKELETON,
            "geometry_mode": "GEOMETRY_ONLY with the skeleton selected",
            "body_morphs": "vanilla base meshes without player FaceGen or body replacers",
            "ignored_geometry": "dismemberment cap and meat shapes are hidden in the intact preview",
            "eyes": "original rigid eye geometry transformed through Niftools' native head bind, then assigned unit head weight in Blender only",
        },
        "samples": SAMPLE_PARTS,
        "files": [],
    }
    paths = {SKELETON}
    for sample in SAMPLE_PARTS.values():
        paths.update(sample.values())
    textures = set()

    def save(path):
        for archive_name, reader in archives.items():
            if not reader.has_file(path):
                continue
            content = reader.extract(path)
            target = destination / path
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(content)
            manifest["files"].append({
                "path": path,
                "archive": archive_name,
                "archive_member": path.replace("/", "\\"),
                "sha256": digest(content),
                "bytes": len(content),
                "modified": False,
            })
            return content
        raise FileNotFoundError(f"game archives do not contain {path}")

    for path in sorted(paths):
        content = save(path)
        data = NifFormat.Data()
        data.read(io.BytesIO(content))
        for block in data.get_global_iterator():
            if isinstance(block, NifFormat.BSShaderTextureSet):
                textures.update(bytes(value).decode().lower().replace("\\", "/")
                    for value in block.textures if bytes(value))
    for path in sorted(textures):
        save(path)
    (destination / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    return manifest


def select_only(armature):
    import bpy
    bpy.ops.object.select_all(action="DESELECT")
    armature.hide_set(False)
    armature.select_set(True)
    bpy.context.view_layer.objects.active = armature


def import_sample(name, destination=SAMPLES, armature=None):
    import bpy
    from mathutils import Matrix
    from bl_ext.user_default.io_scene_niftools.utils.math import blender_bind_to_nif_bind

    sample = SAMPLE_PARTS[name]
    scene = bpy.context.scene
    scene.niftools_scene.game = "FALLOUT_NV"
    scene.niftools_scene.scale_correction = 1.0
    if armature is not None and any(abs(value - 1.0) > 1e-6 for value in armature.scale):
        raise ValueError("the existing sample armature must use unit scale and game-unit import coordinates")
    if armature is None:
        bpy.ops.object.select_all(action="DESELECT")
        bpy.context.view_layer.objects.active = None
        before = set(scene.objects)
        bpy.ops.import_scene.nif(filepath=str(destination / SKELETON),
            process="SKELETON_ONLY", animation=False, scale_correction=1.0)
        created = [obj for obj in scene.objects if obj not in before and obj.type == "ARMATURE"]
        if len(created) != 1 or len(created[0].data.bones) != 65:
            raise RuntimeError("sample skeleton must import as one vanilla 65-bone armature")
        armature = created[0]
        armature.name = name
        for obj in scene.objects:
            if obj not in before and obj != armature:
                obj.hide_render = True
                obj.hide_set(True)
    meshes = []
    report = {"sample": name, "meshes": [], "hidden_dismemberment": []}
    for role, path in sample.items():
        select_only(armature)
        before = set(scene.objects)
        bpy.ops.import_scene.nif(filepath=str(destination / path),
            process="EVERYTHING" if role.endswith("_eye") else "GEOMETRY_ONLY",
            animation=False, scale_correction=1.0)
        created = [obj for obj in scene.objects if obj not in before]
        if any(obj.type == "ARMATURE" for obj in created):
            raise RuntimeError(f"{path} imported an unexpected second skeleton")
        for obj in created:
            if obj.type != "MESH":
                continue
            if obj.name.startswith("BSBound"):
                obj.hide_render = True
                obj.hide_set(True)
                continue
            obj["affinity_sample"] = name
            obj["affinity_role"] = role
            obj["affinity_source"] = path
            if role.endswith("_eye"):
                #the eye nif's root transform is relative to the native head node
                head_bind = blender_bind_to_nif_bind(armature.data.bones["Bip01 Head"].matrix_local)
                obj.data.transform(head_bind @ obj.matrix_world)
                obj.parent = armature
                obj.matrix_parent_inverse = Matrix.Identity(4)
                obj.matrix_basis = Matrix.Identity(4)
                group = obj.vertex_groups.new(name="Bip01 Head")
                group.add(list(range(len(obj.data.vertices))), 1.0, "REPLACE")
                modifier = obj.modifiers.new("HeadAttachment", "ARMATURE")
                modifier.object = armature
            is_cap = "meat" in obj.name.lower() or "cap" in obj.name.lower()
            if is_cap:
                obj.hide_render = True
                obj.hide_set(True)
                report["hidden_dismemberment"].append(obj.name)
            else:
                meshes.append(obj)
                modifiers = [m for m in obj.modifiers if m.type == "ARMATURE"]
                if len(modifiers) != 1 or modifiers[0].object != armature:
                    raise RuntimeError(f"{path}: {obj.name} is not skinned to the sample skeleton")
                report["meshes"].append({"name": obj.name, "role": role,
                    "vertices": len(obj.data.vertices), "source": path,
                    "skinned": True,
                    "attachment": "native head-node transform; rigid head weight" if role.endswith("_eye") else "original skin weights"})
    bpy.context.view_layer.update()
    scene.niftools_scene.game = "FALLOUT_NV"
    return armature, meshes, report


def preview_sample(name, destination):
    import bpy
    from mathutils import Vector

    scene = bpy.context.scene
    bpy.ops.object.camera_add(location=(170, 285, 150))
    camera = bpy.context.object
    camera.rotation_euler = (Vector((0, 0, 65)) - camera.location).to_track_quat("-Z", "Y").to_euler()
    camera.data.type = "ORTHO"
    camera.data.ortho_scale = 155
    scene.camera = camera
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.light = "STUDIO"
    scene.display.shading.color_type = "TEXTURE"
    scene.display.shading.show_shadows = True
    scene.display.shading.show_cavity = True
    scene.display.shading.background_type = "WORLD"
    scene.world.color = (0.055, 0.065, 0.08)
    scene.render.resolution_x = 1000
    scene.render.resolution_y = 1100
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"
    scene.render.filepath = str(destination / f"{name}.png")
    bpy.ops.wm.save_as_mainfile(filepath=str(destination / f"{name}.blend"))
    bpy.ops.render.render(write_still=True)


def inspect_samples(destination=SAMPLES, preview=False):
    import bpy
    results = []
    for name in SAMPLE_PARTS:
        bpy.ops.object.select_all(action="SELECT")
        bpy.ops.object.delete(use_global=False)
        armature, meshes, report = import_sample(name, destination)
        evaluated = bpy.context.evaluated_depsgraph_get()
        points = []
        for mesh in meshes:
            obj = mesh.evaluated_get(evaluated)
            points.extend(obj.matrix_world @ vertex.co for vertex in obj.data.vertices)
        report["bounds_game_units"] = [[min(point[i] for point in points),
            max(point[i] for point in points)] for i in range(3)]
        report["skeleton_bones"] = len(armature.data.bones)
        report["source_armature_scale"] = list(armature.scale)
        report["right_hand_bone_game_units"] = list(armature.pose.bones["Bip01 Hand.R"].head)
        report["head_bone_game_units"] = list(armature.pose.bones["Bip01 Head"].head)
        results.append(report)
        if preview:
            preview_sample(name, destination)
    (destination / "import-report.json").write_text(json.dumps({"samples": results,
        "scope": "offline mesh/import evidence, not native animation acceptance"}, indent=2) + "\n")
    print(json.dumps(results, indent=2))


def main():
    values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:]
    parser = argparse.ArgumentParser()
    parser.add_argument("--game-data", type=Path, default=GAME_DATA)
    parser.add_argument("--destination", type=Path, default=SAMPLES)
    parser.add_argument("--inspect", action="store_true")
    parser.add_argument("--preview", action="store_true")
    args = parser.parse_args(values)
    if args.inspect:
        inspect_samples(args.destination, args.preview)
    else:
        report = extract_samples(args.game_data, args.destination)
        print(f"extracted {len(report['files'])} private game inputs to {args.destination}")


if __name__ == "__main__":
    main()
