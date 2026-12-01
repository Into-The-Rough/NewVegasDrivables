#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
archive="$project_dir/assets/source/jerry-can/source.zip"
icon_source="$project_dir/assets/source/jerry-can/jerry_can_icon.png"
work_dir="$project_dir/assets/work/jerry-can"
source_dir="$work_dir/source"
model_dir="$source_dir/model_archive"
png_dir="$work_dir/textures_png"
mesh_dir="$project_dir/mod/meshes/drivables/clutter"
texture_dir="$project_dir/mod/textures/drivables/clutter"
icon_dir="$project_dir/mod/textures/drivables/interface/icons"
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
texconv=${TEXCONV:-/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe}
convert=${IMAGEMAGICK_CONVERT:-convert}

mkdir -p "$source_dir" "$model_dir" "$png_dir" "$mesh_dir" "$texture_dir" "$icon_dir"
unzip -oq "$archive" -d "$source_dir"
unzip -oq "$source_dir/source/model.zip" -d "$model_dir"

"$convert" "$source_dir/textures/Material__24_albedo.jpeg" "$png_dir/jerry_can_d.png"
"$convert" "$source_dir/textures/Material__24_normal.png" \
	\( "$source_dir/textures/Material__24_roughness.jpeg" -colorspace Gray -negate \) \
	-alpha off -compose CopyOpacity -composite "$png_dir/jerry_can_n.png"

"$texconv" -nologo -y -dx9 -m 0 -f BC1_UNORM -o "$(wslpath -w "$texture_dir")" \
	"$(wslpath -w "$png_dir/jerry_can_d.png")" </dev/null >/dev/null
"$texconv" -nologo -y -dx9 -m 0 -f BC3_UNORM -sepalpha -o "$(wslpath -w "$texture_dir")" \
	"$(wslpath -w "$png_dir/jerry_can_n.png")" </dev/null >/dev/null

"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_jerry_can.py")" -- \
	--input "$(wslpath -w "$model_dir/model/model.dae")" \
	--diffuse "$(wslpath -w "$texture_dir/jerry_can_d.dds")" \
	--normal "$(wslpath -w "$texture_dir/jerry_can_n.dds")" \
	--blend "$(wslpath -w "$work_dir/jerry_can_fallout_nv.blend")" \
	--output "$(wslpath -w "$mesh_dir/jerry_can.nif")" \
	--preview "$(wslpath -w "$work_dir/preview.png")" \
	--report "$(wslpath -w "$work_dir/build_report.json")"

test -s "$icon_source"
"$convert" "$icon_source" -resize '112x112' -gravity center -background none -extent 128x128 \
	"$png_dir/jerry_can_icon_source.png"
"$convert" "$png_dir/jerry_can_icon_source.png" -alpha extract "$png_dir/jerry_can_icon_source_alpha.png"
"$convert" "$png_dir/jerry_can_icon_source.png" -alpha off -colorspace Gray "$png_dir/jerry_can_icon_luma.png"
"$convert" "$png_dir/jerry_can_icon_luma.png" "$png_dir/jerry_can_icon_source_alpha.png" \
	-compose Multiply -composite "$png_dir/jerry_can_icon_alpha.png"
"$convert" -size 128x128 xc:white "$png_dir/jerry_can_icon_alpha.png" \
	-alpha off -compose CopyOpacity -composite "$png_dir/jerry_can.png"
"$texconv" -nologo -y -dx9 -m 0 -f BC3_UNORM -sepalpha -o "$(wslpath -w "$icon_dir")" \
	"$(wslpath -w "$png_dir/jerry_can.png")" </dev/null >/dev/null

python3 "$project_dir/tools/replace_jerry_can_assets.py" "$project_dir/dist/New Vegas Drivables.esm"
python3 "$project_dir/tools/validate_jerry_can.py" \
	--nif "$mesh_dir/jerry_can.nif" \
	--textures "$texture_dir" \
	--icon "$icon_dir/jerry_can.dds" \
	--esp "$project_dir/dist/New Vegas Drivables.esm" \
	--report "$work_dir/build_report.json"
