#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
source_dir="$project_dir/assets/work/hotrod-replacement/source"
texture_dir="$project_dir/assets/work/hotrod-replacement/textures_png"
mesh_dir="$project_dir/mod/meshes/drivables/hotrod"
report_dir="$project_dir/assets/work/hotrod-replacement"
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}

mkdir -p "$source_dir" "$texture_dir" "$mesh_dir"
rm -f "$report_dir/build_report.json" "$report_dir/validation_report.json" \
	"$report_dir/wheel_well_clearance_report.json"
unzip -oq "$project_dir/assets/source/hotrod-replacement/source.zip" -d "$source_dir"
python3 "$project_dir/tools/make_hotrod_replacement_textures.py" \
    --source "$source_dir/textures" --output "$texture_dir"
"$project_dir/tools/compile_hotrod_replacement_textures.sh"

"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_hotrod_replacement.py")" -- \
    --input "$(wslpath -w "$source_dir/source/hotrod_completed_assembled.fbx")" \
    --textures "$(wslpath -w "$texture_dir")" \
    --blend "$(wslpath -w "$report_dir/hotrod_replacement_rigged.blend")" \
    --skeleton "$(wslpath -w "$mesh_dir/skeleton.nif")" \
    --body "$(wslpath -w "$mesh_dir/hotrod.nif")" \
    --hulk "$(wslpath -w "$mesh_dir/hotrodhulk.nif")" \
    --preview "$(wslpath -w "$report_dir/preview.png")" \
    --controls-preview "$(wslpath -w "$report_dir/controls_preview.png")" \
    --report "$(wslpath -w "$report_dir/build_report.json")"

test -s "$report_dir/build_report.json"
"$blender" --background "$(wslpath -w "$report_dir/hotrod_replacement_rigged.blend")" \
	--python "$(wslpath -w "$project_dir/tools/measure_wheel_well_clearance.py")" -- \
	--report "$(wslpath -w "$report_dir/wheel_well_clearance_report.json")" \
	--steer-max 24
sed -i 's/\r$//' "$report_dir/wheel_well_clearance_report.json"
test -s "$report_dir/wheel_well_clearance_report.json"
python3 "$project_dir/tools/add_tire_fx_nodes.py" hotrod
python3 "$project_dir/tools/build_phys_proxy.py" hotrod --box --mass 1500 \
	--clip 21 --compound-belly 47 --end-bevel 18
python3 "$project_dir/tools/build_phys_proxy.py" hotrod \
	--hull kHotrodSupportHull --mass 1500 --clip 21 \
	--output hotrod_parkedproxy.nif --static-layer
python3 "$project_dir/tools/build_skeleton_collision.py" hotrod --force
python3 "$project_dir/tools/build_vehicle_onebody.py" hotrod
python3 "$project_dir/tools/author_hotrod_exhaust.py"
python3 "$project_dir/tools/add_tire_fx_nodes.py" --check hotrod
python3 "$project_dir/tools/add_tire_fx_nodes.py" --check --onebody hotrod
"$blender" --background --python "$(wslpath -w "$project_dir/tools/validate_hotrod_replacement.py")" -- \
    --skeleton "$(wslpath -w "$mesh_dir/skeleton.nif")" \
    --body "$(wslpath -w "$mesh_dir/hotrod.nif")" \
    --hulk "$(wslpath -w "$mesh_dir/hotrodhulk.nif")" \
    --textures "$(wslpath -w "$project_dir/mod/textures/drivables")" \
    --build-report "$(wslpath -w "$report_dir/build_report.json")" \
	--well-report "$(wslpath -w "$report_dir/wheel_well_clearance_report.json")" \
    --config "$(wslpath -w "$project_dir/config/NewVegasDrivables.ini")" \
    --cpp "$(wslpath -w "$project_dir/drivables/ParkedVehicles.cpp")" \
    --report "$(wslpath -w "$report_dir/validation_report.json")"
test -s "$report_dir/validation_report.json"
python3 -c 'import json,sys; sys.exit(0 if json.load(open(sys.argv[1]))["passed"] else 1)' \
    "$report_dir/validation_report.json"

#a rotated or mistyped BSBound is invisible until you walk into the car, so the
#whole fleet is rechecked after any asset build
python3 "$project_dir/tools/validate_vehicle_bounds.py"
