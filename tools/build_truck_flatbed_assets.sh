#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
work_dir="$project_dir/assets/work/truck_flatbed"
source_nif="$work_dir/source/TruckFlatbed.nif"
tire_nif="$work_dir/source/Tire04.nif"
mesh_dir="$project_dir/mod/meshes/drivables/truck_flatbed"
game_bsa=${FNV_MESHES_BSA:-/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Meshes.bsa}
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}

mkdir -p "$work_dir/source" "$mesh_dir"
python3 "$project_dir/tools/extract_truck_flatbed.py" \
	--bsa "$game_bsa" --output "$source_nif" --tire-output "$tire_nif"

"$blender" --background --python-exit-code 1 \
	--python "$(wslpath -w "$project_dir/tools/build_truck_flatbed.py")" -- \
	--input "$(wslpath -w "$source_nif")" \
	--tire "$(wslpath -w "$tire_nif")" \
	--blend "$(wslpath -w "$work_dir/truck_flatbed_rigged.blend")" \
	--skeleton "$(wslpath -w "$mesh_dir/skeleton.nif")" \
	--body "$(wslpath -w "$mesh_dir/truck_flatbed.nif")" \
	--hulk "$(wslpath -w "$mesh_dir/truck_flatbed_hulk.nif")" \
	--preview "$(wslpath -w "$work_dir/preview.png")" \
	--controls-preview "$(wslpath -w "$work_dir/controls_preview.png")" \
	--report "$(wslpath -w "$work_dir/build_report.json")"

python3 "$project_dir/tools/add_tire_fx_nodes.py" truck_flatbed
"$blender" --background --python-exit-code 1 \
	--python "$(wslpath -w "$project_dir/tools/validate_truck_flatbed.py")" -- \
	--source "$(wslpath -w "$source_nif")" \
	--tire-source "$(wslpath -w "$tire_nif")" \
	--skeleton "$(wslpath -w "$mesh_dir/skeleton.nif")" \
	--body "$(wslpath -w "$mesh_dir/truck_flatbed.nif")" \
	--hulk "$(wslpath -w "$mesh_dir/truck_flatbed_hulk.nif")" \
	--build-report "$(wslpath -w "$work_dir/build_report.json")" \
	--config "$(wslpath -w "$project_dir/config/NewVegasDrivables.ini")" \
	--cpp "$(wslpath -w "$project_dir/drivables/ParkedVehicles.cpp")" \
	--report "$(wslpath -w "$work_dir/validation_report.json")"

test -s "$work_dir/build_report.json"
python3 "$project_dir/tools/build_phys_proxy.py" truck_flatbed \
	--hull kTruckFlatbedSupportHull --mass 6000 --clip 37
python3 "$project_dir/tools/build_phys_proxy.py" truck_flatbed \
	--hull kTruckFlatbedSupportHull --mass 6000 \
	--output truck_flatbed_parkedproxy.nif --static-layer
python3 "$project_dir/tools/build_vehicle_onebody.py" truck_flatbed
python3 "$project_dir/tools/correct_truck_wheel_sides.py" --check
test -s "$work_dir/validation_report.json"
python3 -c 'import json,sys; sys.exit(0 if json.load(open(sys.argv[1]))["passed"] else 1)' \
	"$work_dir/validation_report.json"

#a rotated or mistyped BSBound is invisible until you walk into the car, so the
#whole fleet is rechecked after any asset build
python3 "$project_dir/tools/validate_vehicle_bounds.py" truck_flatbed
