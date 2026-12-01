#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
work_dir="$project_dir/assets/work/motorcycle-rider"
source_dir="$project_dir/assets/work/wheelchair/rider_sources"
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
motorcycle="$project_dir/mod/meshes/drivables/motorcycle/motorcycle.nif"
template="$project_dir/assets/work/j3x-rider/j3x_sit_template.kf"
body_template="$project_dir/mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvSkateboardRider.kf"
arms_template="$project_dir/mod/meshes/characters/_1stperson/idleanims/drivables/SpecialIdle_DrvSkateboardArms.kf"
raw="$work_dir/SpecialIdle_DrvMotorcycleRider.raw.kf"
output="$project_dir/mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvMotorcycleRider.kf"
arms_output="$project_dir/mod/meshes/characters/_1stperson/idleanims/drivables/SpecialIdle_DrvMotorcycleArms.kf"

for required in "$source_dir/vanilla_skeleton.nif" "$source_dir/vanilla_vaultsuit.nif" "$template"; do
	if [ ! -f "$required" ]; then
		echo "missing source $required (run build_wheelchair_rider_assets.sh once for the vanilla sources)" >&2
		exit 1
	fi
done
mkdir -p "$work_dir" "$(dirname "$output")" "$(dirname "$arms_output")"

"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_motorcycle_rider_kf.py")" -- \
	--skeleton "$(wslpath -w "$source_dir/vanilla_skeleton.nif")" \
	--body "$(wslpath -w "$source_dir/vanilla_vaultsuit.nif")" \
	--template "$(wslpath -w "$template")" \
	--motorcycle "$(wslpath -w "$motorcycle")" \
	--output "$(wslpath -w "$raw")" \
	--blend "$(wslpath -w "$work_dir/motorcycle-rider-pose.blend")" \
	--preview-dir "$(wslpath -w "$work_dir")" \
	--preview-prefix solve \
	--report "$(wslpath -w "$work_dir/motorcycle-rider-report.json")" \
	2>&1 | sed 's/[[:space:]]*$//' | tee "$work_dir/motorcycle-rider-build.log"
sed -i 's/\r$//' "$work_dir/motorcycle-rider-report.json"

python3 "$project_dir/tools/finalize_motorcycle_rider_kf.py" \
	--raw "$raw" \
	--template "$body_template" \
	--arms-template "$arms_template" \
	--output "$output" \
	--arms-output "$arms_output"

"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_motorcycle_rider_kf.py")" -- \
	--skeleton "$(wslpath -w "$source_dir/vanilla_skeleton.nif")" \
	--body "$(wslpath -w "$source_dir/vanilla_vaultsuit.nif")" \
	--motorcycle "$(wslpath -w "$motorcycle")" \
	--final-kf "$(wslpath -w "$output")" \
	--preview-dir "$(wslpath -w "$work_dir")" \
	--preview-prefix final \
	2>&1 | sed 's/[[:space:]]*$//' | tee -a "$work_dir/motorcycle-rider-build.log"

python3 "$project_dir/tools/validate_motorcycle_rider_kf.py" \
	--kf "$output" \
	--arms "$arms_output" \
	--template "$body_template" \
	--skeleton "$source_dir/vanilla_skeleton.nif"
