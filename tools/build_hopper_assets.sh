#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
source_zip="$project_dir/assets/source/hopper/source.zip"
work_dir="$project_dir/assets/work/hopper"
source_dir="$work_dir/source"
png_dir="$work_dir/textures_png"
mesh_dir="$project_dir/mod/meshes/drivables/hopper"
dds_dir="$project_dir/mod/textures/drivables"
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
texconv=${TEXCONV:-/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe}

mkdir -p "$source_dir" "$png_dir" "$mesh_dir" "$dds_dir"
unzip -oq "$source_zip" -d "$source_dir"

python3 "$project_dir/tools/make_hopper_textures.py" \
	--albedo "$source_dir/textures/gltf_embedded_0.jpeg" \
	--paint "$project_dir/assets/source/hopper/fallout_rubber.png" \
	--diffuse "$png_dir/hopper_d.png" \
	--normal-gloss "$png_dir/hopper_n.png"

"$texconv" -nologo -y -dx9 -m 0 -f BC1_UNORM -o "$(wslpath -w "$dds_dir")" \
	"$(wslpath -w "$png_dir/hopper_d.png")" </dev/null >/dev/null
"$texconv" -nologo -y -dx9 -m 0 -f BC3_UNORM -sepalpha -o "$(wslpath -w "$dds_dir")" \
	"$(wslpath -w "$png_dir/hopper_n.png")" </dev/null >/dev/null

rm -f "$mesh_dir/skeleton.nif" "$mesh_dir/hopper.nif" \
	"$work_dir/hopper_rigged.blend" "$work_dir/preview.png" \
	"$work_dir/controls_preview.png" "$work_dir/build_report.json"

"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_hopper.py")" -- \
	--input "$(wslpath -w "$source_dir/source/model.glb")" \
	--diffuse "$(wslpath -w "$dds_dir/hopper_d.dds")" \
	--normal "$(wslpath -w "$dds_dir/hopper_n.dds")" \
	--blend "$(wslpath -w "$work_dir/hopper_rigged.blend")" \
	--skeleton "$(wslpath -w "$mesh_dir/skeleton.nif")" \
	--body "$(wslpath -w "$mesh_dir/hopper.nif")" \
	--preview "$(wslpath -w "$work_dir/preview.png")" \
	--controls-preview "$(wslpath -w "$work_dir/controls_preview.png")" \
	--report "$(wslpath -w "$work_dir/build_report.json")"

python3 "$project_dir/tools/build_skeleton_collision.py" hopper

test -s "$mesh_dir/skeleton.nif"
test -s "$mesh_dir/hopper.nif"
test -s "$work_dir/hopper_rigged.blend"
test -s "$work_dir/preview.png"
test -s "$work_dir/controls_preview.png"
test -s "$work_dir/build_report.json"

python3 "$project_dir/tools/validate_hopper.py" \
	--skeleton "$mesh_dir/skeleton.nif" \
	--body "$mesh_dir/hopper.nif" \
	--textures "$dds_dir" \
	--build-report "$work_dir/build_report.json" \
	--report "$work_dir/validation_report.json"

python3 "$project_dir/tools/validate_vehicle_bounds.py"
