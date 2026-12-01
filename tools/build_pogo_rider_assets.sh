#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
work_dir="$project_dir/assets/work/pogo-rider"
source_dir="$work_dir/rider_sources"
mesh_bsa=${MESH_BSA:-/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Meshes.bsa}
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
template="$project_dir/mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvMotorcycleRider.kf"
pogo="$project_dir/mod/meshes/drivables/pogo/pogo.nif"
pogo_skeleton="$project_dir/mod/meshes/drivables/pogo/skeleton.nif"
targets="$project_dir/assets/work/pogo/build_report.json"
raw="$work_dir/SpecialIdle_DrvPogoRider.raw.kf"
output="$project_dir/mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvPogoRider.kf"

mkdir -p "$work_dir" "$source_dir" "$(dirname "$output")"
python3 "$project_dir/tools/prepare_skateboard_rider_sources.py" \
	--bsa "$mesh_bsa" \
	--output-dir "$source_dir"

python3 "$project_dir/tools/pogo_hand_grip.py" --template "$template" \
	--skeleton "$source_dir/vanilla_skeleton.nif" --archive "$mesh_bsa" \
	--output "$source_dir/pogo_grip_template.kf"

"$blender" --background --python-exit-code 1 --python "$(wslpath -w "$project_dir/tools/build_pogo_rider_kf.py")" -- \
	--skeleton "$(wslpath -w "$source_dir/vanilla_skeleton.nif")" \
	--body "$(wslpath -w "$source_dir/vanilla_vaultsuit.nif")" \
	--template "$(wslpath -w "$source_dir/pogo_grip_template.kf")" \
	--pogo "$(wslpath -w "$pogo")" \
	--targets-report "$(wslpath -w "$targets")" \
	--output "$(wslpath -w "$raw")" \
	--blend "$(wslpath -w "$work_dir/pogo-rider-pose.blend")" \
	--preview-dir "$(wslpath -w "$work_dir")" \
	--preview-prefix solve \
	--report "$(wslpath -w "$work_dir/pogo-rider-report.json")" \
	2>&1 | sed 's/[[:space:]]*$//' | tee "$work_dir/pogo-rider-build.log"
sed -i 's/\r$//' "$work_dir/pogo-rider-report.json"

python3 "$project_dir/tools/finalize_pogo_rider_kf.py" \
	--pogo-skeleton "$pogo_skeleton" \
	--raw "$raw" \
	--template "$template" \
	--output "$output"

"$blender" --background --python-exit-code 1 --python "$(wslpath -w "$project_dir/tools/build_pogo_rider_kf.py")" -- \
	--skeleton "$(wslpath -w "$source_dir/vanilla_skeleton.nif")" \
	--body "$(wslpath -w "$source_dir/vanilla_vaultsuit.nif")" \
	--pogo "$(wslpath -w "$pogo")" \
	--targets-report "$(wslpath -w "$targets")" \
	--final-kf "$(wslpath -w "$output")" \
	--preview-dir "$(wslpath -w "$work_dir")" \
	--preview-prefix final \
	2>&1 | sed 's/[[:space:]]*$//' | tee -a "$work_dir/pogo-rider-build.log"

MESH_BSA="$mesh_bsa" python3 "$project_dir/tools/build_special_onebody.py" pogo
python3 "$project_dir/tools/build_car_crush_assets.py" 'meshes\drivables\pogo\pogo_onebody.nif'
python3 "$project_dir/tools/validate_pogo_rider_kf.py" \
	--kf "$output" \
	--template "$template" \
	--skeleton "$source_dir/vanilla_skeleton.nif" \
	--pogo-skeleton "$pogo_skeleton" \
	--model "$project_dir/mod/meshes/drivables/pogo/pogo_onebody.nif" \
	--archive "$mesh_bsa"
