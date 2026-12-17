#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
source_zip="$project_dir/assets/source/motor_chariot/source.zip"
work_dir="$project_dir/assets/work/motor_chariot"
vanilla_dir="$work_dir/vanilla_textures"
mesh_dir="$project_dir/mod/meshes/drivables/motor_chariot"
dds_dir="$project_dir/mod/textures/drivables"
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
texture_bsa=${TEXTURE_BSA:-/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Textures.bsa}
source_dir=$(mktemp -d)
trap 'rm -rf "$source_dir"' EXIT

mkdir -p "$work_dir" "$vanilla_dir" "$mesh_dir" "$dds_dir"
unzip -oq "$source_zip" -d "$source_dir"
cart="$source_dir/textures/DryWellsReloaded/vehicles/BrahminCart/V2"
PYTHONPATH="$project_dir/tools" python3 - "$cart" "$dds_dir" <<'PYTHON'
import sys
from pathlib import Path
from cap_texture_sizes import capped

cart, dds = map(Path, sys.argv[1:])
for suffix in ("d", "n"):
    data = (cart / f"Cart02_{suffix}.dds").read_bytes()
    (dds / f"motor_chariot_cart_{suffix}.dds").write_bytes(capped(data, 1024) or data)
PYTHON
cp "$cart/Tires02_d.dds" "$dds_dir/motor_chariot_tyres_d.dds"
cp "$cart/Tires02_n.dds" "$dds_dir/motor_chariot_tyres_n.dds"

python3 "$project_dir/tools/extract_vanilla_textures.py" \
	--bsa "$texture_bsa" \
	--output "$vanilla_dir" \
	textures/vehicles/motorcycle01.dds textures/vehicles/motorcycle01_n.dds \
	textures/clutter/skeleton/brahminskeleton.dds textures/clutter/skeleton/brahminskeleton_n.dds \
	textures/creatures/brahmin/brahmin.dds textures/creatures/brahmin/brahmin_n.dds \
	textures/dungeons/utility/utilitywalkways01.dds textures/dungeons/utility/utilitywalkways01_n.dds \
	textures/architecture/wasteland/nvjacobstownwall.dds

python3 "$project_dir/tools/convert_motor_chariot_nif.py" \
	--input "$source_dir/meshes/DryWellsReloaded/vehicles/motocheriot3.nif" \
	--output "$work_dir/motor_chariot.obj" \
	--report "$work_dir/conversion_report.json"

rm -f "$mesh_dir/skeleton.nif" "$mesh_dir/motor_chariot.nif" \
	"$work_dir/motor_chariot_rigged.blend" "$work_dir/preview.png" \
	"$work_dir/controls_preview.png" "$work_dir/build_report.json" \
	"$work_dir/validation_report.json"

"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_motor_chariot.py")" -- \
	--input "$(wslpath -w "$work_dir/motor_chariot.obj")" \
	--conversion-report "$(wslpath -w "$work_dir/conversion_report.json")" \
	--textures "$(wslpath -w "$dds_dir")" \
	--vanilla-textures "$(wslpath -w "$vanilla_dir")" \
	--blend "$(wslpath -w "$work_dir/motor_chariot_rigged.blend")" \
	--skeleton "$(wslpath -w "$mesh_dir/skeleton.nif")" \
	--body "$(wslpath -w "$mesh_dir/motor_chariot.nif")" \
	--preview "$(wslpath -w "$work_dir/preview.png")" \
	--controls-preview "$(wslpath -w "$work_dir/controls_preview.png")" \
	--report "$(wslpath -w "$work_dir/build_report.json")"

python3 "$project_dir/tools/build_skeleton_collision.py" motor_chariot --slices 4
python3 "$project_dir/tools/add_tire_fx_nodes.py" motor_chariot
python3 "$project_dir/tools/build_special_onebody.py" motor_chariot
(cd "$project_dir/tools" && python3 add_motor_chariot_rear_lamps.py)
python3 "$project_dir/tools/add_vehicle_headlights.py" motor_chariot
python3 "$project_dir/tools/add_vehicle_headlamp_lenses.py" motor_chariot
(cd "$project_dir/tools" && python3 build_motor_chariot_hulk.py)
(cd "$project_dir/tools" && python3 build_dynamic_wrecks.py motor_chariot)
(cd "$project_dir/tools" && python3 build_fleet_punctures.py motor_chariot)
PYTHONHASHSEED=0 python3 "$project_dir/tools/build_motor_chariot_instruments.py"
PYTHONHASHSEED=0 python3 "$project_dir/tools/build_car_crush_assets.py" 'meshes\drivables\motor_chariot\motor_chariot_onebody.nif'

test -s "$mesh_dir/skeleton.nif"
test -s "$mesh_dir/motor_chariot.nif"
test -s "$mesh_dir/motor_chariot_onebody.nif"
test -s "$mesh_dir/motor_chariot_hulk.nif"
test -s "$work_dir/motor_chariot_rigged.blend"
test -s "$work_dir/preview.png"
test -s "$work_dir/controls_preview.png"
test -s "$work_dir/build_report.json"

python3 "$project_dir/tools/validate_motor_chariot.py" \
	--skeleton "$mesh_dir/skeleton.nif" \
	--body "$mesh_dir/motor_chariot.nif" \
	--onebody "$mesh_dir/motor_chariot_onebody.nif" \
	--textures "$dds_dir" \
	--build-report "$work_dir/build_report.json" \
	--conversion-report "$work_dir/conversion_report.json" \
	--report "$work_dir/validation_report.json"

python3 "$project_dir/tools/validate_vehicle_bounds.py"
