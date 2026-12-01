#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
source_dir="$project_dir/assets/source/wheelchair/original"
work_dir="$project_dir/assets/work/wheelchair"
png_dir="$work_dir/textures_png"
mesh_dir="$project_dir/mod/meshes/drivables/wheelchair"
dds_dir="$project_dir/mod/textures/drivables"
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
texconv=${TEXCONV:-/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe}

mkdir -p "$png_dir" "$mesh_dir" "$dds_dir"
python3 "$project_dir/tools/make_unicycle_textures.py" \
	--albedo "$source_dir/DefaultMaterial_albedo.jpg" \
	--ao "$source_dir/DefaultMaterial_AO.jpg" \
	--normal "$source_dir/DefaultMaterial_normal.jpg" \
	--roughness "$source_dir/DefaultMaterial_roughness.jpg" \
	--diffuse "$png_dir/wheelchair_d.png" \
	--normal-gloss "$png_dir/wheelchair_n.png"

"$texconv" -nologo -y -dx9 -m 0 -f BC1_UNORM -o "$(wslpath -w "$dds_dir")" \
	"$(wslpath -w "$png_dir/wheelchair_d.png")" </dev/null >/dev/null
"$texconv" -nologo -y -dx9 -m 0 -f BC3_UNORM -sepalpha -o "$(wslpath -w "$dds_dir")" \
	"$(wslpath -w "$png_dir/wheelchair_n.png")" </dev/null >/dev/null

"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_wheelchair.py")" -- \
	--input "$(wslpath -w "$source_dir/model.dae")" \
	--diffuse "$(wslpath -w "$dds_dir/wheelchair_d.dds")" \
	--normal "$(wslpath -w "$dds_dir/wheelchair_n.dds")" \
	--blend "$(wslpath -w "$work_dir/wheelchair_rigged.blend")" \
	--skeleton "$(wslpath -w "$mesh_dir/skeleton.nif")" \
	--body "$(wslpath -w "$mesh_dir/wheelchair.nif")" \
	--preview "$(wslpath -w "$work_dir/preview.png")" \
	--controls-preview "$(wslpath -w "$work_dir/controls_preview.png")" \
	--report "$(wslpath -w "$work_dir/build_report.json")"

python3 "$project_dir/tools/add_tire_fx_nodes.py" wheelchair
python3 "$project_dir/tools/validate_wheelchair.py" \
	--skeleton "$mesh_dir/skeleton.nif" \
	--body "$mesh_dir/wheelchair.nif" \
	--textures "$dds_dir" \
	--report "$work_dir/validation_report.json"

#a rotated or mistyped BSBound is invisible until you walk into the car, so the
#whole fleet is rechecked after any asset build
python3 "$project_dir/tools/validate_vehicle_bounds.py"
