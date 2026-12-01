#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
source_zip="$project_dir/assets/source/pogo/source.zip"
work_dir="$project_dir/assets/work/pogo"
png_dir="$work_dir/textures_png"
mesh_dir="$project_dir/mod/meshes/drivables/pogo"
dds_dir="$project_dir/mod/textures/drivables"
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
texconv=${TEXCONV:-/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe}
source_dir=$(mktemp -d)
trap 'rm -rf "$source_dir"' EXIT

mkdir -p "$png_dir" "$mesh_dir" "$dds_dir"
unzip -oq "$source_zip" -d "$source_dir"

python3 "$project_dir/tools/make_pogo_textures.py" \
	--source "$project_dir/assets/source/pogo/fallout_paint.png" \
	--output "$png_dir"

for name in pogo pogo_rubber pogo_metal; do
	"$texconv" -nologo -y -dx9 -m 0 -f BC1_UNORM -o "$(wslpath -w "$dds_dir")" \
		"$(wslpath -w "$png_dir/${name}_d.png")" </dev/null >/dev/null
	"$texconv" -nologo -y -dx9 -m 0 -f BC3_UNORM -sepalpha -o "$(wslpath -w "$dds_dir")" \
		"$(wslpath -w "$png_dir/${name}_n.png")" </dev/null >/dev/null
done

rm -f "$mesh_dir/skeleton.nif" "$mesh_dir/pogo.nif" \
	"$work_dir/pogo_rigged.blend" "$work_dir/preview.png" \
	"$work_dir/controls_preview.png" "$work_dir/build_report.json" \
	"$work_dir/validation_report.json"

"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_pogo.py")" -- \
	--input "$(wslpath -w "$source_dir/source/Pogo-Stick-FBX-01.fbx")" \
	--textures "$(wslpath -w "$dds_dir")" \
	--blend "$(wslpath -w "$work_dir/pogo_rigged.blend")" \
	--skeleton "$(wslpath -w "$mesh_dir/skeleton.nif")" \
	--body "$(wslpath -w "$mesh_dir/pogo.nif")" \
	--preview "$(wslpath -w "$work_dir/preview.png")" \
	--controls-preview "$(wslpath -w "$work_dir/controls_preview.png")" \
	--report "$(wslpath -w "$work_dir/build_report.json")"

python3 "$project_dir/tools/build_skeleton_collision.py" pogo --slices 1

test -s "$mesh_dir/skeleton.nif"
test -s "$mesh_dir/pogo.nif"
test -s "$work_dir/pogo_rigged.blend"
test -s "$work_dir/preview.png"
test -s "$work_dir/controls_preview.png"
test -s "$work_dir/build_report.json"

python3 "$project_dir/tools/validate_pogo.py" \
	--skeleton "$mesh_dir/skeleton.nif" \
	--body "$mesh_dir/pogo.nif" \
	--textures "$dds_dir" \
	--build-report "$work_dir/build_report.json" \
	--report "$work_dir/validation_report.json"

python3 "$project_dir/tools/validate_vehicle_bounds.py"
