#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
work_dir="$project_dir/assets/work/corvega"
source_dir="$work_dir/source"
texture_dir="$work_dir/textures_png"
mesh_dir="$project_dir/mod/meshes/drivables/corvega"
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
seven_zip=${SEVEN_ZIP:-/mnt/c/Program Files/7-Zip/7z.exe}

mkdir -p "$source_dir" "$texture_dir" "$mesh_dir"
rm -f "$work_dir/build_report.json" "$work_dir/validation_report.json"
unzip -oq "$project_dir/assets/source/corvega/source.zip" -d "$source_dir"
mkdir -p "$source_dir/model"
"$seven_zip" x -y "-o$(wslpath -w "$source_dir/model")" \
	"$(wslpath -w "$source_dir/source/CorvegaV8.rar")" >/dev/null

python3 "$project_dir/tools/make_corvega_textures.py" \
	--source "$source_dir/textures" --output "$texture_dir"
"$project_dir/tools/compile_buggy_replacement_textures.sh" corvega

"$blender" --background --python-exit-code 1 \
	--python "$(wslpath -w "$project_dir/tools/build_corvega.py")" -- \
	--input "$(wslpath -w "$source_dir/model/corvega_display.FBX")" \
	--textures "$(wslpath -w "$texture_dir")" \
	--blend "$(wslpath -w "$work_dir/corvega_rigged.blend")" \
	--skeleton "$(wslpath -w "$mesh_dir/skeleton.nif")" \
	--body "$(wslpath -w "$mesh_dir/corvega.nif")" \
	--hulk "$(wslpath -w "$mesh_dir/corvega_hulk.nif")" \
	--preview "$(wslpath -w "$work_dir/preview.png")" \
	--controls-preview "$(wslpath -w "$work_dir/controls_preview.png")" \
	--report "$(wslpath -w "$work_dir/build_report.json")"

test -s "$work_dir/build_report.json"
python3 "$project_dir/tools/add_tire_fx_nodes.py" --engine-x 128.59085 corvega
python3 "$project_dir/tools/build_skeleton_collision.py" corvega --force
python3 "$project_dir/tools/build_phys_proxy.py" corvega --box --mass 1850 \
	--clip 21 --compound-belly 49 --end-bevel 20
python3 "$project_dir/tools/build_phys_proxy.py" corvega \
	--hull kCorvegaSupportHull --mass 1850 --output corvega_parkedproxy.nif --static-layer
"$blender" --background --python-exit-code 1 \
	--python "$(wslpath -w "$project_dir/tools/validate_buggy_replacement.py")" -- \
	--skeleton "$(wslpath -w "$mesh_dir/skeleton.nif")" \
	--body "$(wslpath -w "$mesh_dir/corvega.nif")" \
	--hulk "$(wslpath -w "$mesh_dir/corvega_hulk.nif")" \
	--textures "$(wslpath -w "$project_dir/mod/textures/drivables")" \
	--build-report "$(wslpath -w "$work_dir/build_report.json")" \
	--config "$(wslpath -w "$project_dir/config/NewVegasDrivables.ini")" \
	--profile Vehicle10 \
	--cpp "$(wslpath -w "$project_dir/drivables/ParkedVehicles.cpp")" \
	--hull-name kCorvegaSupportHull \
	--hull-id 4 \
	--skeleton-collision \
	--vehicle-fx \
	--report "$(wslpath -w "$work_dir/validation_report.json")"
sed -i 's/\r$//' "$work_dir/validation_report.json"
test -s "$work_dir/validation_report.json"
python3 -c 'import json,sys; sys.exit(0 if json.load(open(sys.argv[1]))["passed"] else 1)' \
	"$work_dir/validation_report.json"
(cd "$project_dir" && python3 tools/split_corvega_hood.py)
(cd "$project_dir" && python3 tools/split_corvega_door.py)
python3 "$project_dir/tools/build_vehicle_onebody.py" corvega
python3 "$project_dir/tools/validate_corvega_door.py"

#a rotated or mistyped BSBound is invisible until you walk into the car, so the
#whole fleet is rechecked after any asset build
python3 "$project_dir/tools/validate_vehicle_bounds.py"
