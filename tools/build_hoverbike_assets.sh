#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
source_zip="$project_dir/assets/source/hoverbike/source.zip"
work_dir="$project_dir/assets/work/hoverbike"
png_dir="$work_dir/textures_png"
mesh_dir="$project_dir/mod/meshes/drivables/hoverbike"
dds_dir="$project_dir/mod/textures/drivables"
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
texconv=${TEXCONV:-/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe}
source_dir=$(mktemp -d)
trap 'rm -rf "$source_dir"' EXIT

mkdir -p "$png_dir" "$mesh_dir" "$dds_dir"
unzip -oq "$source_zip" -d "$source_dir"
mkdir -p "$source_dir/model"
unzip -oq "$source_dir/source/model.zip" -d "$source_dir/model"

python3 "$project_dir/tools/convert_hoverbike_dae.py" \
	--input "$source_dir/model/model/model.dae" \
	--output "$work_dir/hoverbike.obj" \
	--report "$work_dir/conversion_report.json"

python3 "$project_dir/tools/make_hoverbike_textures.py" \
	--source "$source_dir/textures" \
	--output "$png_dir" \
	--grubby-reference "$work_dir/grubby_reference.png"

"$texconv" -nologo -y -dx9 -m 0 -f BC1_UNORM -o "$(wslpath -w "$dds_dir")" \
	"$(wslpath -w "$png_dir/hoverbike_d.png")" </dev/null >/dev/null
"$texconv" -nologo -y -dx9 -m 0 -f BC3_UNORM -sepalpha -o "$(wslpath -w "$dds_dir")" \
	"$(wslpath -w "$png_dir/hoverbike_n.png")" </dev/null >/dev/null

rm -f "$mesh_dir/skeleton.nif" "$mesh_dir/hoverbike.nif" \
	"$work_dir/hoverbike_rigged.blend" "$work_dir/preview.png" \
	"$work_dir/controls_preview.png" "$work_dir/build_report.json" \
	"$work_dir/validation_report.json"

"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_hoverbike.py")" -- \
	--input "$(wslpath -w "$work_dir/hoverbike.obj")" \
	--diffuse "$(wslpath -w "$dds_dir/hoverbike_d.dds")" \
	--normal "$(wslpath -w "$dds_dir/hoverbike_n.dds")" \
	--blend "$(wslpath -w "$work_dir/hoverbike_rigged.blend")" \
	--skeleton "$(wslpath -w "$mesh_dir/skeleton.nif")" \
	--body "$(wslpath -w "$mesh_dir/hoverbike.nif")" \
	--preview "$(wslpath -w "$work_dir/preview.png")" \
	--controls-preview "$(wslpath -w "$work_dir/controls_preview.png")" \
	--report "$(wslpath -w "$work_dir/build_report.json")"

python3 "$project_dir/tools/build_skeleton_collision.py" hoverbike --slices 4
python3 "$project_dir/tools/build_hoverbike_phys_proxy.py"

test -s "$mesh_dir/skeleton.nif"
test -s "$mesh_dir/hoverbike.nif"
test -s "$mesh_dir/hoverbike_physproxy.nif"
test -s "$mesh_dir/hoverbike_parkedproxy.nif"
test -s "$work_dir/hoverbike_rigged.blend"
test -s "$work_dir/preview.png"
test -s "$work_dir/controls_preview.png"
test -s "$work_dir/build_report.json"

python3 "$project_dir/tools/validate_hoverbike.py" \
	--skeleton "$mesh_dir/skeleton.nif" \
	--body "$mesh_dir/hoverbike.nif" \
	--proxy "$mesh_dir/hoverbike_physproxy.nif" \
	--parked-proxy "$mesh_dir/hoverbike_parkedproxy.nif" \
	--textures "$dds_dir" \
	--build-report "$work_dir/build_report.json" \
	--conversion-report "$work_dir/conversion_report.json" \
	--report "$work_dir/validation_report.json"

python3 "$project_dir/tools/validate_vehicle_bounds.py"
