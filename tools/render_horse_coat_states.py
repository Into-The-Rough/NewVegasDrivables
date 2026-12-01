"""Render generated coat states on the unchanged authored horse body in Blender."""
import hashlib
import json
from pathlib import Path

import bpy
from mathutils import Vector


ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "assets/work/horse-coat-states"
TEXTURES = ROOT / "mod/textures/drivables/hap_horse"
OUT.mkdir(parents=True, exist_ok=True)
manifest = json.loads((ROOT / "docs/horse-affinity/coat-states-assets.json").read_text())
body = bpy.data.objects["Horse Body"]
uv_before = hashlib.sha256(b"".join(str(tuple(loop.uv)).encode()
    for loop in body.data.uv_layers.active.data)).hexdigest()
vertices_before = hashlib.sha256(b"".join(str(tuple(vertex.co)).encode()
    for vertex in body.data.vertices)).hexdigest()
material = body.active_material
assert material.name == "horse_body"
for mat in bpy.data.materials:
    if not mat.use_nodes:
        continue
    prefix = next((value for key, value in {
        "horse_body": "horse_body", "horse_eye": "horse_eye",
        "horse_hair": "horse_hair", "horse_saddle": "horse_saddle",
    }.items() if mat.name.startswith(key)), None)
    if not prefix:
        continue
    for node in mat.node_tree.nodes:
        if node.type != "TEX_IMAGE":
            continue
        suffix = "n" if node.name == "Normal" else "d"
        node.image = bpy.data.images.load(str(TEXTURES / f"{prefix}_{suffix}.dds"), check_existing=True)
        if suffix == "n":
            node.image.colorspace_settings.name = "Non-Color"
    shader = next(node for node in mat.node_tree.nodes if node.type == "BSDF_PRINCIPLED")
    shader.inputs["Roughness"].default_value = .48
    shader.inputs["Metallic"].default_value = 0
for name in ("Saddle", "Reins Head", "Tether Lead"):
    bpy.data.objects[name].hide_render = True
scene = bpy.context.scene
scene.render.engine = "CYCLES"
scene.cycles.samples = 18
scene.cycles.use_denoising = True
scene.render.resolution_x = 1000
scene.render.resolution_y = 750
scene.render.resolution_percentage = 100
scene.render.image_settings.file_format = "PNG"
scene.world.use_nodes = True
scene.world.node_tree.nodes["Background"].inputs[0].default_value = (.32, .35, .4, 1)
scene.world.node_tree.nodes["Background"].inputs[1].default_value = .65
scene.view_settings.view_transform = "AgX"
points = [body.matrix_world @ Vector(corner) for corner in body.bound_box]
low = Vector(tuple(min(point[i] for point in points) for i in range(3)))
high = Vector(tuple(max(point[i] for point in points) for i in range(3)))
centre = (low + high) / 2
extent = max(high - low)
bpy.ops.mesh.primitive_plane_add(size=extent * 200, location=(centre.x, centre.y, low.z - .25))
floor = bpy.context.object
floor_mat = bpy.data.materials.new("Coat state preview floor")
floor_mat.diffuse_color = (.13, .145, .16, 1)
floor.data.materials.append(floor_mat)
sun = bpy.data.lights.new("Coat state preview light", "SUN")
sun.energy = 2
sun.angle = .35
sun_obj = bpy.data.objects.new("Coat state preview light", sun)
scene.collection.objects.link(sun_obj)
sun_obj.rotation_euler = (.55, -.45, -.65)
camera_data = bpy.data.cameras.new("Coat state preview camera")
camera = bpy.data.objects.new("Coat state preview camera", camera_data)
scene.collection.objects.link(camera)
scene.camera = camera
camera_data.type = "ORTHO"
camera_data.ortho_scale = extent * 1.75
camera_data.clip_end = extent * 100
nodes = material.node_tree.nodes
links = material.node_tree.links
diffuse = nodes["Diffuse"]
normal = nodes["Normal"]
shader = next(node for node in nodes if node.type == "BSDF_PRINCIPLED")
dry_specular = shader.inputs["Specular IOR Level"].default_value
original_normal = nodes.new("ShaderNodeTexImage")
original_normal.image = bpy.data.images.load(str(TEXTURES / "horse_body_n.dds"), check_existing=True)
original_normal.image.colorspace_settings.name = "Non-Color"
divide = nodes.new("ShaderNodeMath")
divide.operation = "DIVIDE"
links.new(normal.outputs["Alpha"], divide.inputs[0])
links.new(original_normal.outputs["Alpha"], divide.inputs[1])
gain = nodes.new("ShaderNodeMath")
gain.operation = "MULTIPLY"
gain.inputs[1].default_value = dry_specular
links.new(divide.outputs[0], gain.inputs[0])
states = {"clean": (0, 0, 0), "light-dust": (1, 0, 0), "travelled": (2, 0, 0),
    "wet-legs": (0, 1, 2), "wet-belly": (0, 2, 2), "wet-full": (0, 3, 2), "drying": (0, 3, 1)}
for coat in ("brown", "white"):
    for view, offset in {"left": (2.4, -3.1, 1.0), "right": (-2.4, -3.1, 1.0)}.items():
        camera.location = centre + Vector(offset) * extent
        camera.rotation_euler = (centre - camera.location).to_track_quat("-Z", "Y").to_euler()
        for state, (dirt, wet, intensity) in states.items():
            entry = next(entry for entry in manifest["entries"] if entry.get("coat") == coat
                and (entry["dirt"], entry["extent"], entry["intensity"]) == (dirt, wet, intensity))
            diffuse.image = bpy.data.images.load(str(ROOT / "mod" / entry["diffuse"].replace("\\", "/")), check_existing=True)
            normal.image = bpy.data.images.load(str(ROOT / "mod" / entry["normal_path"].replace("\\", "/")), check_existing=True)
            normal.image.colorspace_settings.name = "Non-Color"
            for link in list(shader.inputs["Specular IOR Level"].links):
                links.remove(link)
            if wet in (1, 2):
                links.new(gain.outputs[0], shader.inputs["Specular IOR Level"])
            else:
                shader.inputs["Specular IOR Level"].default_value = dry_specular * (1.75 if intensity == 2 else 1.3 if intensity == 1 else 1)
            shader.inputs["Roughness"].default_value = (.30 if intensity == 2 else .408) if wet == 3 else .48
            scene.render.filepath = str(OUT / f"{coat}-{view}-{state}.png")
            bpy.ops.render.render(write_still=True)
assert uv_before == hashlib.sha256(b"".join(str(tuple(loop.uv)).encode()
    for loop in body.data.uv_layers.active.data)).hexdigest()
assert vertices_before == hashlib.sha256(b"".join(str(tuple(vertex.co)).encode()
    for vertex in body.data.vertices)).hexdigest()
(OUT / "render-report.json").write_text(json.dumps({
    "mesh": bpy.data.filepath, "body_vertices": len(body.data.vertices),
    "uv_unchanged": True, "vertices_unchanged": True, "states": states,
    "coats": ["brown", "white"], "views": ["left", "right"],
    "bounds_blender": [list(low), list(high)], "native_renderer_tested": False,
    "shader": "Blender PBR approximation; full-wet roughness .30/gain 1.75, partial normal-alpha relative specular gain",
}, indent=2) + "\n")
