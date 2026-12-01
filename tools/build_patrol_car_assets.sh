#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
work_dir="$project_dir/assets/work/patrol_car"
source_dir="$work_dir/source"
mesh_dir="$project_dir/mod/meshes/drivables/patrol_car"
donor_blend="$project_dir/assets/work/old-rusty-car/old_rusty_car_rigged.blend"
game_bsa=${FNV_MESHES_BSA:-/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Meshes.bsa}
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}

mkdir -p "$source_dir" "$mesh_dir"
python3 "$project_dir/tools/extract_patrol_car.py" \
	--bsa "$game_bsa" --output-dir "$source_dir"

"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_patrol_car.py")" -- \
	--input "$(wslpath -w "$source_dir/NV_NHP-Patrol-Car.nif")" \
	--input-hulk "$(wslpath -w "$source_dir/NV_NHP-Patrol-CarAltC.nif")" \
	--donor-blend "$(wslpath -w "$donor_blend")" \
	--blend "$(wslpath -w "$work_dir/patrol_car_rigged.blend")" \
	--skeleton "$(wslpath -w "$mesh_dir/skeleton.nif")" \
	--body "$(wslpath -w "$mesh_dir/patrol_car.nif")" \
	--hulk "$(wslpath -w "$mesh_dir/patrol_car_hulk.nif")" \
	--preview "$(wslpath -w "$work_dir/preview.png")" \
	--controls-preview "$(wslpath -w "$work_dir/controls_preview.png")" \
	--report "$(wslpath -w "$work_dir/build_report.json")"

test -s "$work_dir/build_report.json"
sed -i 's/\r$//' "$work_dir/build_report.json"
python3 "$project_dir/tools/add_tire_fx_nodes.py" patrol_car
python3 "$project_dir/tools/build_phys_proxy.py" patrol_car --box --mass 1500 \
	--clip 26 --compound-belly 50 --end-bevel 18
python3 "$project_dir/tools/build_vehicle_onebody.py" patrol_car
python3 "$project_dir/tools/author_sooty_exhaust.py" patrol_car
bash "$project_dir/tools/build_rear_lamp_textures.sh"

"$blender" --background --python "$(wslpath -w "$project_dir/tools/validate_patrol_car.py")" -- \
	--source "$(wslpath -w "$source_dir/NV_NHP-Patrol-Car.nif")" \
	--skeleton "$(wslpath -w "$mesh_dir/skeleton.nif")" \
	--body "$(wslpath -w "$mesh_dir/patrol_car.nif")" \
	--hulk "$(wslpath -w "$mesh_dir/patrol_car_hulk.nif")" \
	--build-report "$(wslpath -w "$work_dir/build_report.json")" \
	--config "$(wslpath -w "$project_dir/config/NewVegasDrivables.ini")" \
	--esp "$(wslpath -w "$project_dir/dist/New Vegas Drivables.esm")" \
	--report "$(wslpath -w "$work_dir/validation_report.json")"
test -s "$work_dir/validation_report.json"
sed -i 's/\r$//' "$work_dir/validation_report.json"
python3 -c 'import json,sys; sys.exit(0 if json.load(open(sys.argv[1]))["passed"] else 1)' \
	"$work_dir/validation_report.json"
python3 "$project_dir/tools/validate_wheel_guard_assets.py" patrol_car

#a rotated or mistyped BSBound is invisible until you walk into the car, so the
#whole fleet is rechecked after any asset build
python3 "$project_dir/tools/validate_vehicle_bounds.py"
