#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
archive="$project_dir/assets/source/jerry-can/source.zip"
icon_source="$project_dir/assets/source/jerry-can/jerry_can_icon.png"
work_dir="$project_dir/assets/work/coolant-can"
source_dir="$work_dir/source"
model_dir="$source_dir/model_archive"
png_dir="$work_dir/textures_png"
mesh_dir="$project_dir/mod/meshes/drivables/clutter"
texture_dir="$project_dir/mod/textures/drivables/clutter"
icon_dir="$project_dir/mod/textures/drivables/interface/icons"
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
texconv=${TEXCONV:-/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe}
font=${COOLANT_FONT:-/mnt/c/Windows/Fonts/segoeprb.ttf}

mkdir -p "$source_dir" "$model_dir" "$png_dir" "$mesh_dir" "$texture_dir" "$icon_dir"
unzip -oq "$archive" -d "$source_dir"
unzip -oq "$source_dir/source/model.zip" -d "$model_dir"

python3 "$project_dir/tools/make_coolant_can_textures.py" \
	--dae "$model_dir/model/model.dae" \
	--albedo "$source_dir/textures/Material__24_albedo.jpeg" \
	--normal "$source_dir/textures/Material__24_normal.png" \
	--font "$font" \
	--diffuse-out "$png_dir/coolant_can_d.png" \
	--normal-out "$png_dir/coolant_can_n.png"

"$texconv" -nologo -y -dx9 -m 0 -f BC1_UNORM -o "$(wslpath -w "$texture_dir")" \
	"$(wslpath -w "$png_dir/coolant_can_d.png")" </dev/null >/dev/null
"$texconv" -nologo -y -dx9 -m 0 -f BC3_UNORM -sepalpha -o "$(wslpath -w "$texture_dir")" \
	"$(wslpath -w "$png_dir/coolant_can_n.png")" </dev/null >/dev/null

"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_jerry_can.py")" -- \
	--input "$(wslpath -w "$model_dir/model/model.dae")" \
	--diffuse "$(wslpath -w "$texture_dir/coolant_can_d.dds")" \
	--normal "$(wslpath -w "$texture_dir/coolant_can_n.dds")" \
	--blend "$(wslpath -w "$work_dir/coolant_can_fallout_nv.blend")" \
	--output "$(wslpath -w "$mesh_dir/coolant_can.nif")" \
	--preview "$(wslpath -w "$work_dir/preview.png")" \
	--report "$(wslpath -w "$work_dir/build_report.json")" \
	--root DrvCoolantCan

test -s "$icon_source"
python3 "$project_dir/tools/make_coolant_can_icon.py" --source "$icon_source" --output "$png_dir/coolant_can.png"
"$texconv" -nologo -y -dx9 -m 0 -f BC3_UNORM -sepalpha -o "$(wslpath -w "$icon_dir")" \
	"$(wslpath -w "$png_dir/coolant_can.png")" </dev/null >/dev/null

python3 "$project_dir/tools/validate_coolant_can.py" \
	--nif "$mesh_dir/coolant_can.nif" \
	--textures "$texture_dir" \
	--icon "$icon_dir/coolant_can.dds" \
	--esp "$project_dir/dist/New Vegas Drivables.esm" \
	--report "$work_dir/build_report.json"
