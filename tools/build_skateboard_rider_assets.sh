#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
work_dir="$project_dir/assets/work/skateboard"
source_dir="$work_dir/rider_sources"
mesh_bsa=${MESH_BSA:-/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Meshes.bsa}
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
body_template="$project_dir/mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvSkateboardRider.kf"
arms_template="$project_dir/mod/meshes/characters/_1stperson/idleanims/drivables/SpecialIdle_DrvSkateboardArms.kf"
raw="$work_dir/SpecialIdle_DrvSkateboardRider.raw.kf"
skateboard="$project_dir/mod/meshes/drivables/skateboard/skateboard.nif"

mkdir -p "$work_dir" "$source_dir"
python3 "$project_dir/tools/prepare_skateboard_rider_sources.py" \
	--bsa "$mesh_bsa" \
	--output-dir "$source_dir"

"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_skateboard_rider_kf.py")" -- \
	--skeleton "$(wslpath -w "$source_dir/vanilla_skeleton.nif")" \
	--idle "$(wslpath -w "$source_dir/vanilla_mtidle.kf")" \
	--output "$(wslpath -w "$raw")" \
	--blend "$(wslpath -w "$work_dir/skateboard-rider-pose.blend")" \
	2>&1 | sed 's/[[:space:]]*$//' | tee "$work_dir/skateboard-rider-build.log"

python3 "$project_dir/tools/finalize_skateboard_kfs.py" \
	--raw "$raw" \
	--body-template "$body_template" \
	--arms-template "$arms_template" \
	--body-output "$body_template" \
	--arms-output "$arms_template"

for view in front side three-quarter; do
	"$blender" --background --python "$(wslpath -w "$project_dir/tools/render_fallout_kf.py")" -- \
		--skeleton "$(wslpath -w "$source_dir/vanilla_skeleton.nif")" \
		--body "$(wslpath -w "$source_dir/vanilla_vaultsuit.nif")" \
		--kf "$(wslpath -w "$body_template")" \
		--bike "$(wslpath -w "$skateboard")" \
		--actor-z 2 \
		--view "$view" \
		--output "$(wslpath -w "$work_dir/skateboard-rider-$view.png")" \
		2>&1 | sed 's/[[:space:]]*$//' | tee -a "$work_dir/skateboard-rider-build.log"
done

python3 "$project_dir/tools/validate_skateboard_kfs.py" \
	--body "$body_template" \
	--arms "$arms_template" \
	--body-template "$body_template" \
	--skeleton "$source_dir/vanilla_skeleton.nif"
