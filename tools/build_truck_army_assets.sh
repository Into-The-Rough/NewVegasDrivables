#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
work_dir="$project_dir/assets/work/truck_army"
source_nif="$work_dir/source/TruckArmy02Static.nif"
tire_nif="$project_dir/assets/work/truck_flatbed/source/Tire04.nif"
mesh_dir="$project_dir/mod/meshes/drivables/truck_army"
game_bsa=${FNV_MESHES_BSA:-/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Meshes.bsa}
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}

mkdir -p "$work_dir/source" "$mesh_dir"
python3 "$project_dir/tools/extract_vanilla_mesh.py" --bsa "$game_bsa" \
	--path 'meshes\vehicles\truckarmy02static.nif' --output "$source_nif" \
	--sha256 56b30393cdf3b48ac7c9eea0d34f592747705f06c38ceb3ebcf78e103cb6fcee
[ -s "$tire_nif" ] || python3 "$project_dir/tools/extract_truck_flatbed.py" --bsa "$game_bsa" \
	--output "$project_dir/assets/work/truck_flatbed/source/TruckFlatbed.nif" --tire-output "$tire_nif"

"$blender" --background --python-exit-code 1 \
	--python "$(wslpath -w "$project_dir/tools/build_truck_flatbed.py")" -- \
	--vehicle truck_army \
	--input "$(wslpath -w "$source_nif")" \
	--tire "$(wslpath -w "$tire_nif")" \
	--blend "$(wslpath -w "$work_dir/truck_army_rigged.blend")" \
	--skeleton "$(wslpath -w "$mesh_dir/skeleton.nif")" \
	--body "$(wslpath -w "$mesh_dir/truck_army.nif")" \
	--hulk "$(wslpath -w "$mesh_dir/truck_army_hulk.nif")" \
	--preview "$(wslpath -w "$work_dir/preview.png")" \
	--controls-preview "$(wslpath -w "$work_dir/controls_preview.png")" \
	--report "$(wslpath -w "$work_dir/build_report.json")"
test -s "$work_dir/build_report.json"

python3 "$project_dir/tools/add_tire_fx_nodes.py" truck_army
"$blender" --background --python-exit-code 1 \
	--python "$(wslpath -w "$project_dir/tools/validate_truck_flatbed.py")" -- \
	--vehicle truck_army \
	--source "$(wslpath -w "$source_nif")" \
	--tire-source "$(wslpath -w "$tire_nif")" \
	--skeleton "$(wslpath -w "$mesh_dir/skeleton.nif")" \
	--body "$(wslpath -w "$mesh_dir/truck_army.nif")" \
	--hulk "$(wslpath -w "$mesh_dir/truck_army_hulk.nif")" \
	--build-report "$(wslpath -w "$work_dir/build_report.json")" \
	--config "$(wslpath -w "$project_dir/config/NewVegasDrivables.ini")" \
	--cpp "$(wslpath -w "$project_dir/drivables/ParkedVehicles.cpp")" \
	--report "$(wslpath -w "$work_dir/validation_report.json")"

python3 "$project_dir/tools/build_phys_proxy.py" truck_army \
	--hull kTruckArmySupportHull --mass 6500 --clip 37
python3 "$project_dir/tools/build_phys_proxy.py" truck_army \
	--hull kTruckArmySupportHull --mass 6500 \
	--output truck_army_parkedproxy.nif --static-layer
PYTHONHASHSEED=0 python3 "$project_dir/tools/build_vehicle_onebody.py" truck_army
python3 "$project_dir/tools/correct_truck_wheel_sides.py" --vehicle truck_army --check
test -s "$work_dir/validation_report.json"
python3 -c 'import json,sys; sys.exit(0 if json.load(open(sys.argv[1]))["passed"] else 1)' \
	"$work_dir/validation_report.json"
python3 "$project_dir/tools/validate_vehicle_bounds.py" truck_army

#phase two, the flatbed's feature passes in the order the flatbed took them
python3 "$project_dir/tools/build_vehicle_door_props.py" truck_army
python3 "$project_dir/tools/add_vehicle_headlights.py" truck_army
python3 "$project_dir/tools/add_vehicle_headlamp_lenses.py" truck_army
python3 "$project_dir/tools/build_fleet_rear_lights.py" --install
python3 "$project_dir/tools/build_fleet_bonnets.py" truck_army --install
python3 "$project_dir/tools/add_fleet_bonnet_records.py"
python3 "$project_dir/tools/generate_pedestrian_bonnets.py" truck_army
python3 "$project_dir/tools/build_vehicle_bumpers.py" --install --cars truck_army
python3 "$project_dir/tools/add_bumper_records.py"
#the bumper and bonnet validators compare against the phase one commit, before the dent split
python3 "$project_dir/tools/validate_vehicle_bumpers.py" --installed --cars truck_army
python3 "$project_dir/tools/validate_fleet_bonnets.py" truck_army
PYTHONHASHSEED=0 python3 "$project_dir/tools/prepare_deformation_fleet.py" --install truck_army
python3 "$project_dir/tools/build_fleet_dust.py" truck_army --no-textures
PYTHONHASHSEED=0 python3 "$project_dir/tools/prepare_deformation_fleet.py" --install truck_army
#the lamp fit casts against rigid shells, so it follows the dent preparation
python3 "$project_dir/tools/fit_vehicle_lamp_lights.py" truck_army
python3 "$project_dir/tools/author_tyre_sparks.py" "$mesh_dir/truck_army_onebody.nif"
PYTHONHASHSEED=0 python3 "$project_dir/tools/build_fleet_instruments.py"
python3 "$project_dir/tools/add_tow_hitches.py"
python3 "$project_dir/tools/build_dynamic_wrecks.py" truck_army
python3 "$project_dir/tools/fit_stock_glass.py" truck_army
(cd "$project_dir" && python3 tools/build_car_crush_assets.py \
	'meshes\drivables\truck_army\truck_army_onebody.nif' 'meshes\drivables\truck_army\truck_army_hulk.nif')
python3 "$project_dir/tools/make_esp.py" --no-deploy
