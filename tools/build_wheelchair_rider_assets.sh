#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
work_dir="$project_dir/assets/work/wheelchair"
source_dir="$work_dir/rider_sources"
mesh_bsa=${MESH_BSA:-/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Meshes.bsa}
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
wheelchair="$project_dir/mod/meshes/drivables/wheelchair/wheelchair.nif"
template="$project_dir/mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvSkateboardRider.kf"
raw="$work_dir/SpecialIdle_DrvWheelchairRider.raw.kf"
output="$project_dir/mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvWheelchairRider.kf"

mkdir -p "$work_dir" "$source_dir" "$(dirname "$output")"
python3 "$project_dir/tools/prepare_wheelchair_rider_sources.py" \
	--bsa "$mesh_bsa" \
	--output-dir "$source_dir"

"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_wheelchair_rider_kf.py")" -- \
	--skeleton "$(wslpath -w "$source_dir/vanilla_skeleton.nif")" \
	--body "$(wslpath -w "$source_dir/vanilla_vaultsuit.nif")" \
	--chair-template "$(wslpath -w "$source_dir/wheelchair_chair_template.kf")" \
	--wheelchair "$(wslpath -w "$wheelchair")" \
	--output "$(wslpath -w "$raw")" \
	--blend "$(wslpath -w "$work_dir/wheelchair-rider-pose.blend")" \
	--preview "$(wslpath -w "$work_dir/wheelchair-rider-preview.png")" \
	--report "$(wslpath -w "$work_dir/wheelchair-rider-report.json")" \
	2>&1 | sed 's/[[:space:]]*$//' | tee "$work_dir/wheelchair-rider-build.log"
sed -i 's/\r$//' "$work_dir/wheelchair-rider-report.json"

python3 "$project_dir/tools/finalize_wheelchair_rider_kf.py" \
	--raw "$raw" \
	--template "$template" \
	--output "$output"
"$blender" --background --python "$(wslpath -w "$project_dir/tools/render_wheelchair_rider_kf.py")" -- \
	--skeleton "$(wslpath -w "$source_dir/vanilla_skeleton.nif")" \
	--body "$(wslpath -w "$source_dir/vanilla_vaultsuit.nif")" \
	--kf "$(wslpath -w "$output")" \
	--wheelchair "$(wslpath -w "$wheelchair")" \
	--preview "$(wslpath -w "$work_dir/wheelchair-rider-preview.png")" \
	2>&1 | sed 's/[[:space:]]*$//' | tee -a "$work_dir/wheelchair-rider-build.log"
python3 "$project_dir/tools/validate_wheelchair_rider_kf.py" \
	--kf "$output" \
	--template "$template" \
	--skeleton "$source_dir/vanilla_skeleton.nif" \
	--wheelchair "$wheelchair"
