#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
archive=${STUNT_RAMP_SOURCE:-$project_dir/assets/source/stunt-ramp/source.zip}
work_dir="$project_dir/assets/work/stunt-ramp"
source_dir="$work_dir/source"
png_dir="$work_dir/textures_png"
mesh_dir="$project_dir/mod/meshes/drivables"
texture_dir="$project_dir/mod/textures/drivables"
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
texconv=${TEXCONV:-/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe}
convert=${IMAGEMAGICK_CONVERT:-convert}

mkdir -p "$source_dir" "$png_dir" "$mesh_dir" "$texture_dir"
unzip -q -o "$archive" -d "$source_dir"

"$convert" "$source_dir/textures/c266a3b5ecbfd90491f061b2bd6ee50d(1).jpg_2K_202607311020.jpeg" \
	-resize '2048x1024!' "$png_dir/stunt_ramp_planks.png"
"$convert" "$source_dir/textures/91_cracked paint wood PBR texture-seamless.jpeg" \
	-resize '1024x1024!' "$png_dir/stunt_ramp_frame.png"
"$convert" -size 8x8 'xc:#8080ff' "$png_dir/stunt_ramp_n.png"

for texture in stunt_ramp_planks stunt_ramp_frame; do
	"$texconv" -nologo -y -dx9 -m 0 -f BC1_UNORM \
		-o "$(wslpath -w "$texture_dir")" "$(wslpath -w "$png_dir/$texture.png")" \
		</dev/null >/dev/null
done
"$texconv" -nologo -y -dx9 -m 0 -f BC3_UNORM -sepalpha \
	-o "$(wslpath -w "$texture_dir")" "$(wslpath -w "$png_dir/stunt_ramp_n.png")" \
	</dev/null >/dev/null

"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_stunt_ramp.py")" -- \
	--input "$(wslpath -w "$source_dir/source/Wooden Ramp.fbx")" \
	--textures "$(wslpath -w "$texture_dir")" \
	--blend "$(wslpath -w "$work_dir/stunt_ramp_fallout_nv.blend")" \
	--output "$(wslpath -w "$mesh_dir/stunt_ramp.nif")" \
	--report "$(wslpath -w "$work_dir/build_report.json")"
test -s "$mesh_dir/stunt_ramp.nif"
test -s "$work_dir/build_report.json"

python3 "$project_dir/tools/add_stunt_ramp.py" "$project_dir/dist/New Vegas Drivables.esm"
python3 "$project_dir/tools/validate_stunt_ramp.py" \
	--nif "$mesh_dir/stunt_ramp.nif" \
	--esp "$project_dir/dist/New Vegas Drivables.esm" \
	--report "$work_dir/build_report.json"
