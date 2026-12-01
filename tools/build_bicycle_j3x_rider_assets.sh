#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
work_dir="$project_dir/assets/work/bicycle-rider-j3x"
source_dir="$project_dir/assets/work/wheelchair/rider_sources"
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
bicycle="$project_dir/assets/game/rusty-bicycle/meshes/drivables/bicycle/rusty_bicycle.nif"
bicycle_skeleton="$project_dir/assets/game/rusty-bicycle/meshes/drivables/bicycle/skeleton.nif"
template="$project_dir/assets/work/j3x-rider/j3x_sit_template.kf"
body_template="$project_dir/mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvSkateboardRider.kf"
arms_template="$project_dir/mod/meshes/characters/_1stperson/idleanims/drivables/SpecialIdle_DrvSkateboardArms.kf"
raw="$work_dir/SpecialIdle_DrvBicycleRider.raw.kf"
output="$project_dir/mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvBicycleRider.kf"
arms_output="$project_dir/mod/meshes/characters/_1stperson/idleanims/drivables/SpecialIdle_DrvBicycleHandlebars.kf"

mkdir -p "$work_dir" "$(dirname "$output")" "$(dirname "$arms_output")"

"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_bicycle_j3x_rider_kf.py")" -- \
	--skeleton "$(wslpath -w "$source_dir/vanilla_skeleton.nif")" \
	--body "$(wslpath -w "$source_dir/vanilla_vaultsuit.nif")" \
	--template "$(wslpath -w "$template")" \
	--bicycle "$(wslpath -w "$bicycle")" \
	--output "$(wslpath -w "$raw")" \
	--blend "$(wslpath -w "$work_dir/bicycle-rider-pose.blend")" \
	--preview-prefix "$(wslpath -w "$work_dir/bicycle-rider-solve")" \
	--report "$(wslpath -w "$work_dir/bicycle-rider-report.json")" \
	2>&1 | sed 's/[[:space:]]*$//' | tee "$work_dir/bicycle-rider-build.log"
sed -i 's/\r$//' "$work_dir/bicycle-rider-report.json"

python3 "$project_dir/tools/finalize_bicycle_j3x_rider_kf.py" \
	--raw "$raw" \
	--body-template "$body_template" \
	--arms-template "$arms_template" \
	--body-output "$output" \
	--arms-output "$arms_output"

"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_bicycle_j3x_rider_kf.py")" -- \
	--skeleton "$(wslpath -w "$source_dir/vanilla_skeleton.nif")" \
	--body "$(wslpath -w "$source_dir/vanilla_vaultsuit.nif")" \
	--bicycle "$(wslpath -w "$bicycle")" \
	--kf "$(wslpath -w "$output")" \
	--preview-prefix "$(wslpath -w "$work_dir/bicycle-rider-final")" \
	2>&1 | sed 's/[[:space:]]*$//' | tee -a "$work_dir/bicycle-rider-build.log"

python3 "$project_dir/tools/validate_bicycle_j3x_rider_kf.py" \
	--kf "$output" \
	--arms "$arms_output" \
	--template "$body_template" \
	--skeleton "$source_dir/vanilla_skeleton.nif" \
	--bicycle-skeleton "$bicycle_skeleton"
