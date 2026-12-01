#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
work_dir="$project_dir/assets/work/motor_chariot-rider"
source_dir="$work_dir/rider_sources"
mesh_bsa=${MESH_BSA:-/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Meshes.bsa}
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
template="$project_dir/mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvMotorcycleRider.kf"
chariot="$project_dir/mod/meshes/drivables/motor_chariot/motor_chariot.nif"
chariot_skeleton="$project_dir/mod/meshes/drivables/motor_chariot/skeleton.nif"
targets="$project_dir/assets/work/motor_chariot/build_report.json"
idle_dir="$project_dir/mod/meshes/characters/_male/idleanims/drivables"
#fDriverSeatZ in [Vehicle33], the deck the runtime stands the driver body on
seat_height=28.82

mkdir -p "$work_dir" "$source_dir" "$idle_dir"
python3 "$project_dir/tools/prepare_skateboard_rider_sources.py" \
	--bsa "$mesh_bsa" \
	--output-dir "$source_dir"

#centre idle plus the two steer-pull variants the plugin swaps by steer direction
for variant in "" left right; do
suffix=""
case "$variant" in left) suffix=Left;; right) suffix=Right;; esac
raw="$work_dir/SpecialIdle_DrvChariotRider$suffix.raw.kf"
output="$idle_dir/SpecialIdle_DrvChariotRider$suffix.kf"
variant_arg=()
[ -n "$variant" ] && variant_arg=(--variant "$variant")

"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_motor_chariot_rider_kf.py")" -- \
	"${variant_arg[@]}" \
	--skeleton "$(wslpath -w "$source_dir/vanilla_skeleton.nif")" \
	--body "$(wslpath -w "$source_dir/vanilla_vaultsuit.nif")" \
	--template "$(wslpath -w "$template")" \
	--vehicle "$(wslpath -w "$chariot")" \
	--targets-report "$(wslpath -w "$targets")" \
	--output "$(wslpath -w "$raw")" \
	--blend "$(wslpath -w "$work_dir/chariot-rider-pose.blend")" \
	--preview-dir "$(wslpath -w "$work_dir")" \
	--preview-prefix "solve$suffix" \
	--report "$(wslpath -w "$work_dir/chariot-rider-report$suffix.json")" \
	2>&1 | sed 's/[[:space:]]*$//' | tee "$work_dir/chariot-rider-build$suffix.log"
sed -i 's/\r$//' "$work_dir/chariot-rider-report$suffix.json"

python3 "$project_dir/tools/finalize_motor_chariot_rider_kf.py" \
	"${variant_arg[@]}" \
	--raw "$raw" \
	--template "$template" \
	--targets-report "$targets" \
	--seat-height "$seat_height" \
	--output "$output"

"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_motor_chariot_rider_kf.py")" -- \
	"${variant_arg[@]}" \
	--skeleton "$(wslpath -w "$source_dir/vanilla_skeleton.nif")" \
	--body "$(wslpath -w "$source_dir/vanilla_vaultsuit.nif")" \
	--vehicle "$(wslpath -w "$chariot")" \
	--targets-report "$(wslpath -w "$targets")" \
	--final-kf "$(wslpath -w "$output")" \
	--preview-dir "$(wslpath -w "$work_dir")" \
	--preview-prefix "final$suffix" \
	2>&1 | sed 's/[[:space:]]*$//' | tee -a "$work_dir/chariot-rider-build$suffix.log"

python3 "$project_dir/tools/validate_motor_chariot_rider_kf.py" \
	"${variant_arg[@]}" \
	--kf "$output" \
	--template "$template" \
	--skeleton "$source_dir/vanilla_skeleton.nif" \
	--chariot-skeleton "$chariot_skeleton" \
	--targets-report "$targets" \
	--seat-height "$seat_height"
done
