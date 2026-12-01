#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
work_dir="$project_dir/assets/work/golf_cart"
source_dir="$work_dir/source"
mesh_dir="$project_dir/mod/meshes/drivables/golf_cart"
game_bsa=${FNV_MESHES_BSA:-/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Meshes.bsa}
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}

mkdir -p "$source_dir" "$mesh_dir"
python3 "$project_dir/tools/extract_golf_cart.py" \
	--bsa "$game_bsa" --output-dir "$source_dir"

"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_golf_cart.py")" -- \
	--input "$(wslpath -w "$source_dir/NV_GolfCart_01.nif")" \
	--input-hulk "$(wslpath -w "$source_dir/NV_GolfCart_03.nif")" \
	--blend "$(wslpath -w "$work_dir/golf_cart_rigged.blend")" \
	--skeleton "$(wslpath -w "$mesh_dir/skeleton.nif")" \
	--body "$(wslpath -w "$mesh_dir/golf_cart.nif")" \
	--hulk "$(wslpath -w "$mesh_dir/golf_cart_hulk.nif")" \
	--preview "$(wslpath -w "$work_dir/preview.png")" \
	--controls-preview "$(wslpath -w "$work_dir/controls_preview.png")" \
	--report "$(wslpath -w "$work_dir/build_report.json")"

test -s "$work_dir/build_report.json"
sed -i 's/\r$//' "$work_dir/build_report.json"
python3 "$project_dir/tools/add_tire_fx_nodes.py" golf_cart
python3 "$project_dir/tools/build_skeleton_collision.py" golf_cart --force
python3 "$project_dir/tools/build_phys_proxy.py" golf_cart --report --mass 350 --clip 13
python3 "$project_dir/tools/build_vehicle_onebody.py" golf_cart

"$blender" --background --python "$(wslpath -w "$project_dir/tools/validate_golf_cart.py")" -- \
	--source "$(wslpath -w "$source_dir/NV_GolfCart_01.nif")" \
	--skeleton "$(wslpath -w "$mesh_dir/skeleton.nif")" \
	--body "$(wslpath -w "$mesh_dir/golf_cart.nif")" \
	--hulk "$(wslpath -w "$mesh_dir/golf_cart_hulk.nif")" \
	--build-report "$(wslpath -w "$work_dir/build_report.json")" \
	--config "$(wslpath -w "$project_dir/config/NewVegasDrivables.ini")" \
	--esp "$(wslpath -w "$project_dir/dist/New Vegas Drivables.esm")" \
	--report "$(wslpath -w "$work_dir/validation_report.json")"
test -s "$work_dir/validation_report.json"
sed -i 's/\r$//' "$work_dir/validation_report.json"
python3 -c 'import json,sys; sys.exit(0 if json.load(open(sys.argv[1]))["passed"] else 1)' \
	"$work_dir/validation_report.json"
python3 "$project_dir/tools/validate_wheel_guard_assets.py" golf_cart

#a rotated or mistyped BSBound is invisible until you walk into the car, so the
#whole fleet is rechecked after any asset build
python3 "$project_dir/tools/validate_vehicle_bounds.py"
