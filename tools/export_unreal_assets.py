"""Export meshes, textures, sounds and material parameters from an Unreal project.

Runs inside the Unreal editor commandlet, the geometry of uncooked assets only
exists there:

	UnrealEditor-Cmd.exe project.uproject -run=pythonscript
		-script="tools/export_unreal_assets.py" -ExportManifest="manifest.json"

The manifest lists asset paths and an output folder. Static and skeletal meshes
become FBX, textures TGA, sound waves WAV, material instances a JSON of their
parameter overrides. A report JSON next to the exports records every result."""

import json
import os
import re
import traceback

import unreal


def manifest_path():
	match = re.search(r'-ExportManifest="?([^"]+?)"?(?:\s|$)', unreal.SystemLibrary.get_command_line())
	if not match:
		raise RuntimeError("pass -ExportManifest=<json> on the command line")
	return match.group(1)


def export_task(asset, filename, exporter, options=None):
	task = unreal.AssetExportTask()
	task.set_editor_property("object", asset)
	task.set_editor_property("filename", filename)
	task.set_editor_property("exporter", exporter)
	task.set_editor_property("automated", True)
	task.set_editor_property("replace_identical", True)
	task.set_editor_property("prompt", False)
	if options is not None:
		task.set_editor_property("options", options)
	if not unreal.Exporter.run_asset_export_task(task):
		raise RuntimeError("export task failed: " + "; ".join(str(e) for e in task.get_editor_property("errors")))
	return filename


def fbx_options():
	options = unreal.FbxExportOption()
	options.set_editor_property("ascii", False)
	options.set_editor_property("collision", False)
	options.set_editor_property("level_of_detail", False)
	options.set_editor_property("vertex_color", True)
	options.set_editor_property("force_front_x_axis", False)
	return options


def material_parameters(instance):
	def rows(values, reader):
		result = {}
		for value in values:
			info = value.get_editor_property("parameter_info")
			result[str(info.get_editor_property("name"))] = reader(value.get_editor_property("parameter_value"))
		return result
	parent = instance.get_editor_property("parent")
	return {
		"parent": parent.get_path_name() if parent else None,
		"scalars": rows(instance.get_editor_property("scalar_parameter_values"), float),
		"vectors": rows(instance.get_editor_property("vector_parameter_values"),
			lambda c: [c.r, c.g, c.b, c.a]),
		"textures": rows(instance.get_editor_property("texture_parameter_values"),
			lambda t: t.get_path_name() if t else None),
	}


def export_one(path, output, texture_format="tga"):
	asset = unreal.EditorAssetLibrary.load_asset(path)
	if asset is None:
		raise RuntimeError("asset did not load")
	name = asset.get_name()
	if isinstance(asset, unreal.StaticMesh):
		return export_task(asset, os.path.join(output, name + ".fbx"), unreal.StaticMeshExporterFBX(), fbx_options())
	if isinstance(asset, unreal.SkeletalMesh):
		return export_task(asset, os.path.join(output, name + ".fbx"), unreal.SkeletalMeshExporterFBX(), fbx_options())
	if isinstance(asset, unreal.Texture2D):
		unreal.log("texture %s compression %s srgb %s size %dx%d" % (name,
			asset.get_editor_property("compression_settings"), asset.get_editor_property("srgb"),
			asset.blueprint_get_size_x(), asset.blueprint_get_size_y()))
		#the tga exporter asserts on formats it cannot write (normal maps), png takes them
		if texture_format == "png":
			return export_task(asset, os.path.join(output, name + ".png"), unreal.TextureExporterPNG())
		return export_task(asset, os.path.join(output, name + ".tga"), unreal.TextureExporterTGA())
	if isinstance(asset, unreal.SoundWave):
		return export_task(asset, os.path.join(output, name + ".wav"), unreal.SoundExporterWAV())
	if isinstance(asset, unreal.MaterialInstanceConstant):
		filename = os.path.join(output, name + ".json")
		with open(filename, "w", encoding="utf-8") as stream:
			json.dump(material_parameters(asset), stream, indent="\t")
		return filename
	raise RuntimeError("no exporter for " + type(asset).__name__)


def main():
	with open(manifest_path(), encoding="utf-8") as stream:
		manifest = json.load(stream)
	output = manifest["output"]
	texture_format = manifest.get("texture_format", "tga")
	os.makedirs(output, exist_ok=True)
	report = {"exported": {}, "failed": {}}
	for path in manifest["assets"]:
		try:
			report["exported"][path] = export_one(path, output, texture_format)
			unreal.log("exported " + path)
		except Exception:
			report["failed"][path] = traceback.format_exc()
			unreal.log_error("failed " + path)
	with open(os.path.join(output, "export_report.json"), "w", encoding="utf-8") as stream:
		json.dump(report, stream, indent="\t")
	unreal.log(f"export done: {len(report['exported'])} exported, {len(report['failed'])} failed")


main()
