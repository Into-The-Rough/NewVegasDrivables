#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
work_dir="$project_dir/assets/work/death_car"
source_dir="$work_dir/source"
mesh_dir="$project_dir/mod/meshes/drivables/death_car"
wheel_donor="$project_dir/mod/meshes/drivables/hotrod/hotrod.nif"
game_bsa=${FNV_MESHES_BSA:-/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Meshes.bsa}
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}

mkdir -p "$source_dir" "$mesh_dir"
python3 "$project_dir/tools/extract_death_car.py" \
	--bsa "$game_bsa" --output-dir "$source_dir"

"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_death_car.py")" -- \
	--input "$(wslpath -w "$source_dir/DeathCar.nif")" \
	--donor "$(wslpath -w "$wheel_donor")" \
	--blend "$(wslpath -w "$work_dir/death_car_rigged.blend")" \
	--skeleton "$(wslpath -w "$mesh_dir/skeleton.nif")" \
	--body "$(wslpath -w "$mesh_dir/death_car.nif")" \
	--hulk "$(wslpath -w "$mesh_dir/death_car_hulk.nif")" \
	--preview "$(wslpath -w "$work_dir/preview.png")" \
	--controls-preview "$(wslpath -w "$work_dir/controls_preview.png")" \
	--report "$(wslpath -w "$work_dir/build_report.json")"

test -s "$work_dir/build_report.json"
sed -i 's/\r$//' "$work_dir/build_report.json"
python3 "$project_dir/tools/add_tire_fx_nodes.py" death_car
python3 "$project_dir/tools/build_skeleton_collision.py" death_car --force
python3 "$project_dir/tools/build_phys_proxy.py" death_car --box --mass 1600 \
	--clip 30 --compound-belly 58 --end-bevel 20
python3 "$project_dir/tools/build_vehicle_onebody.py" death_car
python3 "$project_dir/tools/author_sooty_exhaust.py" death_car
bash "$project_dir/tools/build_rear_lamp_textures.sh"

"$blender" --background --python "$(wslpath -w "$project_dir/tools/validate_death_car.py")" -- \
	--source "$(wslpath -w "$source_dir/DeathCar.nif")" \
	--donor "$(wslpath -w "$wheel_donor")" \
	--skeleton "$(wslpath -w "$mesh_dir/skeleton.nif")" \
	--body "$(wslpath -w "$mesh_dir/death_car.nif")" \
	--hulk "$(wslpath -w "$mesh_dir/death_car_hulk.nif")" \
	--build-report "$(wslpath -w "$work_dir/build_report.json")" \
	--config "$(wslpath -w "$project_dir/config/NewVegasDrivables.ini")" \
	--esp "$(wslpath -w "$project_dir/dist/New Vegas Drivables.esm")" \
	--report "$(wslpath -w "$work_dir/validation_report.json")"
test -s "$work_dir/validation_report.json"
sed -i 's/\r$//' "$work_dir/validation_report.json"
python3 -c 'import json,sys; sys.exit(0 if json.load(open(sys.argv[1]))["passed"] else 1)' \
	"$work_dir/validation_report.json"
python3 "$project_dir/tools/validate_wheel_guard_assets.py" death_car

#a rotated or mistyped BSBound is invisible until you walk into the car, so the
#whole fleet is rechecked after any asset build
python3 "$project_dir/tools/validate_vehicle_bounds.py"
