import json
import os
import unreal

#run as an unreal python commandlet in a scratch project containing the pack
output = os.environ["DRV_BIKE_EXPORT"]
os.makedirs(output, exist_ok=True)
report = {}
for name in ("anim_Kick_Left_Slow", "anim_Kick_Right_Slow"):
    asset = unreal.EditorAssetLibrary.load_asset("/Game/Bike_Rampage_Animation/Animations/" + name)
    if asset is None:
        raise RuntimeError("could not load " + name)
    task = unreal.AssetExportTask()
    task.object = asset
    task.filename = os.path.join(output, name + ".fbx")
    task.exporter = unreal.AnimSequenceExporterFBX()
    task.automated = True
    task.replace_identical = True
    task.prompt = False
    options = unreal.FbxExportOption()
    options.ascii = False
    options.export_local_time = True
    task.options = options
    ok = unreal.Exporter.run_asset_export_task(task)
    report[name] = {"ok": ok, "errors": [str(error) for error in task.errors]}
    if not ok or task.errors:
        raise RuntimeError(str(report[name]))
with open(os.path.join(output, "export.json"), "w") as file:
    json.dump(report, file, indent=2)
