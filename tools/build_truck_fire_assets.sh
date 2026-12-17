#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
work_dir="$project_dir/assets/work/truck_fire"
source_nif="$work_dir/source/NV_FireTruck.nif"
tire_nif="$project_dir/assets/work/truck_flatbed/source/Tire04.nif"
mesh_dir="$project_dir/mod/meshes/drivables/truck_fire"
game_bsa=${FNV_MESHES_BSA:-/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Meshes.bsa}
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}

mkdir -p "$work_dir/source" "$mesh_dir"
python3 "$project_dir/tools/extract_vanilla_mesh.py" --bsa "$game_bsa" \
	--path 'meshes\vehicles\nv_firetruck.nif' --output "$source_nif" \
	--sha256 685677a8e246fb52f410f9b15de5b18c9ad39ab0a30e843a0772310463431cc1
[ -s "$tire_nif" ] || python3 "$project_dir/tools/extract_truck_flatbed.py" --bsa "$game_bsa" \
	--output "$project_dir/assets/work/truck_flatbed/source/TruckFlatbed.nif" --tire-output "$tire_nif"

"$blender" --background --python-exit-code 1 \
	--python "$(wslpath -w "$project_dir/tools/build_truck_flatbed.py")" -- \
	--vehicle truck_fire \
	--input "$(wslpath -w "$source_nif")" \
	--tire "$(wslpath -w "$tire_nif")" \
	--blend "$(wslpath -w "$work_dir/truck_fire_rigged.blend")" \
	--skeleton "$(wslpath -w "$mesh_dir/skeleton.nif")" \
	--body "$(wslpath -w "$mesh_dir/truck_fire.nif")" \
	--hulk "$(wslpath -w "$mesh_dir/truck_fire_hulk.nif")" \
	--preview "$(wslpath -w "$work_dir/preview.png")" \
	--controls-preview "$(wslpath -w "$work_dir/controls_preview.png")" \
	--report "$(wslpath -w "$work_dir/build_report.json")"
test -s "$work_dir/build_report.json"

python3 "$project_dir/tools/add_tire_fx_nodes.py" truck_fire
"$blender" --background --python-exit-code 1 \
	--python "$(wslpath -w "$project_dir/tools/validate_truck_flatbed.py")" -- \
	--vehicle truck_fire \
	--source "$(wslpath -w "$source_nif")" \
	--tire-source "$(wslpath -w "$tire_nif")" \
	--skeleton "$(wslpath -w "$mesh_dir/skeleton.nif")" \
	--body "$(wslpath -w "$mesh_dir/truck_fire.nif")" \
	--hulk "$(wslpath -w "$mesh_dir/truck_fire_hulk.nif")" \
	--build-report "$(wslpath -w "$work_dir/build_report.json")" \
	--config "$(wslpath -w "$project_dir/config/NewVegasDrivables.ini")" \
	--cpp "$(wslpath -w "$project_dir/drivables/ParkedVehicles.cpp")" \
	--report "$(wslpath -w "$work_dir/validation_report.json")"

python3 "$project_dir/tools/build_phys_proxy.py" truck_fire \
	--hull kTruckFireSupportHull --mass 7500 --clip 37
python3 "$project_dir/tools/build_phys_proxy.py" truck_fire \
	--hull kTruckFireSupportHull --mass 7500 \
	--output truck_fire_parkedproxy.nif --static-layer
PYTHONHASHSEED=0 python3 "$project_dir/tools/build_vehicle_onebody.py" truck_fire
python3 "$project_dir/tools/correct_truck_wheel_sides.py" --vehicle truck_fire --check
test -s "$work_dir/validation_report.json"
python3 -c 'import json,sys; sys.exit(0 if json.load(open(sys.argv[1]))["passed"] else 1)' \
	"$work_dir/validation_report.json"
python3 "$project_dir/tools/validate_vehicle_bounds.py" truck_fire

#phase two, the flatbed's feature passes in the order the flatbed took them
python3 "$project_dir/tools/build_vehicle_door_props.py" truck_fire
python3 "$project_dir/tools/add_truck_fire_records.py"
python3 "$project_dir/tools/add_vehicle_headlights.py" truck_fire
python3 "$project_dir/tools/add_vehicle_headlamp_lenses.py" truck_fire
python3 "$project_dir/tools/build_fleet_rear_lights.py" --install
python3 "$project_dir/tools/build_fleet_bonnets.py" truck_fire --install
python3 "$project_dir/tools/add_fleet_bonnet_records.py"
python3 "$project_dir/tools/generate_pedestrian_bonnets.py" truck_fire
python3 "$project_dir/tools/build_vehicle_bumpers.py" --install --cars truck_fire
python3 "$project_dir/tools/add_bumper_records.py"
#the bumper and bonnet validators compare against the phase one commit, before the dent split
python3 "$project_dir/tools/validate_vehicle_bumpers.py" --installed --cars truck_fire
python3 "$project_dir/tools/validate_fleet_bonnets.py" truck_fire
PYTHONHASHSEED=0 python3 "$project_dir/tools/prepare_deformation_fleet.py" --install truck_fire
python3 "$project_dir/tools/build_fleet_dust.py" truck_fire --no-textures
PYTHONHASHSEED=0 python3 "$project_dir/tools/prepare_deformation_fleet.py" --install truck_fire
#the lamp fit casts against rigid shells, so it follows the dent preparation
python3 "$project_dir/tools/fit_vehicle_lamp_lights.py" truck_fire
python3 "$project_dir/tools/author_tyre_sparks.py" "$mesh_dir/truck_fire_onebody.nif"
PYTHONHASHSEED=0 python3 "$project_dir/tools/build_fleet_instruments.py"
python3 "$project_dir/tools/add_tow_hitches.py"
python3 "$project_dir/tools/build_dynamic_wrecks.py" truck_fire
python3 "$project_dir/tools/fit_stock_glass.py" truck_fire
(cd "$project_dir" && python3 tools/build_car_crush_assets.py \
	'meshes\drivables\truck_fire\truck_fire_onebody.nif' 'meshes\drivables\truck_fire\truck_fire_hulk.nif')
python3 "$project_dir/tools/make_esp.py" --no-deploy
