#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
work_dir="$project_dir/assets/work/pillion-rider"
source_dir="$project_dir/assets/work/wheelchair/rider_sources"
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
motorcycle="$project_dir/mod/meshes/drivables/motorcycle/motorcycle.nif"
template="$project_dir/mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvMotorcycleRider.kf"
raw="$work_dir/SpecialIdle_DrvPillion.raw.kf"
output="$project_dir/mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvPillion.kf"

for required in "$source_dir/vanilla_skeleton.nif" "$source_dir/vanilla_vaultsuit.nif" "$template"; do
	if [ ! -f "$required" ]; then
		echo "missing source $required (run build_wheelchair_rider_assets.sh once for the vanilla sources)" >&2
		exit 1
	fi
done
mkdir -p "$work_dir" "$(dirname "$output")"

"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_pillion_rider_kf.py")" -- \
	--skeleton "$(wslpath -w "$source_dir/vanilla_skeleton.nif")" \
	--body "$(wslpath -w "$source_dir/vanilla_vaultsuit.nif")" \
	--template "$(wslpath -w "$template")" \
	--motorcycle "$(wslpath -w "$motorcycle")" \
	--output "$(wslpath -w "$raw")" \
	--blend "$(wslpath -w "$work_dir/pillion-rider-pose.blend")" \
	--preview-dir "$(wslpath -w "$work_dir")" \
	--preview-prefix solve \
	--report "$(wslpath -w "$work_dir/pillion-rider-report.json")" \
	2>&1 | sed 's/[[:space:]]*$//' | tee "$work_dir/pillion-rider-build.log"
sed -i 's/\r$//' "$work_dir/pillion-rider-report.json"

python3 "$project_dir/tools/finalize_pillion_rider_kf.py" \
	--raw "$raw" \
	--template "$template" \
	--output "$output"

"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_pillion_rider_kf.py")" -- \
	--skeleton "$(wslpath -w "$source_dir/vanilla_skeleton.nif")" \
	--body "$(wslpath -w "$source_dir/vanilla_vaultsuit.nif")" \
	--motorcycle "$(wslpath -w "$motorcycle")" \
	--final-kf "$(wslpath -w "$output")" \
	--preview-dir "$(wslpath -w "$work_dir")" \
	--preview-prefix final \
	2>&1 | sed 's/[[:space:]]*$//' | tee -a "$work_dir/pillion-rider-build.log"

python3 "$project_dir/tools/validate_pillion_rider_kf.py" \
	--kf "$output" \
	--template "$template" \
	--skeleton "$source_dir/vanilla_skeleton.nif"
