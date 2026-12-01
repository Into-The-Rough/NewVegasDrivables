#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
work_dir="$project_dir/assets/work/car-repair-tools"
source_dir="$work_dir/source"
png_dir="$work_dir/textures_png"
texture_dir="$project_dir/mod/textures/drivables/clutter"
icon_dir="$project_dir/mod/textures/drivables/interface/icons"
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
texconv=${TEXCONV:-/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe}

mkdir -p "$source_dir/model_archive" "$png_dir" "$texture_dir" "$icon_dir"
unzip -oq "$project_dir/assets/source/car-repair-tools/source.zip" -d "$source_dir"
unzip -oq "$source_dir/source/model.zip" -d "$source_dir/model_archive"
python3 "$project_dir/tools/prepare_car_repair_tools_textures.py" \
	--source "$source_dir/model_archive/model/textures" --output "$png_dir"
for material in toolbox metal latch; do
	"$texconv" -nologo -y -dx9 -m 0 -f BC1_UNORM -o "$(wslpath -w "$texture_dir")" \
		"$(wslpath -w "$png_dir/car_repair_tools_${material}_d.png")" </dev/null >/dev/null
	"$texconv" -nologo -y -dx9 -m 0 -f BC3_UNORM -sepalpha -o "$(wslpath -w "$texture_dir")" \
		"$(wslpath -w "$png_dir/car_repair_tools_${material}_n.png")" </dev/null >/dev/null
done
"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_car_repair_tools.py")" -- \
	--input "$(wslpath -w "$source_dir/model_archive/model/model.dae")" \
	--textures "$(wslpath -w "$texture_dir")" --work "$(wslpath -w "$work_dir")" \
	--output "$(wslpath -w "$project_dir/mod/meshes/drivables/clutter/car_repair_tools.nif")"
python3 "$project_dir/tools/prepare_car_repair_tools_textures.py" --icon \
	--source "$work_dir/icon_render.png" --output "$png_dir"
"$texconv" -nologo -y -dx9 -m 0 -f BC3_UNORM -sepalpha -o "$(wslpath -w "$icon_dir")" \
	"$(wslpath -w "$png_dir/car_repair_tools.png")" </dev/null >/dev/null
