#!/usr/bin/env bash
set -euo pipefail
project_dir=$(cd "$(dirname "$0")/.." && pwd)
work_dir="$project_dir/build/covered-hotrod"
texture_dir="$project_dir/mod/textures/drivables/clutter"
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
texconv=${TEXCONV:-/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe}
mkdir -p "$work_dir/source" "$texture_dir"
unzip -oq "$project_dir/assets/source/covered-hotrod/source.zip" -d "$work_dir/source"
cp "$work_dir/source/textures/Tent_avto_Base_color.png" "$work_dir/covered_hotrod_d.png"
cp "$work_dir/source/textures/Tent_avto_Normal_DirectX.png" "$work_dir/covered_hotrod_n.png"
"$texconv" -nologo -y -dx9 -w 1024 -h 1024 -m 0 -f BC1_UNORM -o "$(wslpath -w "$texture_dir")" \
	"$(wslpath -w "$work_dir/covered_hotrod_d.png")" </dev/null
"$texconv" -nologo -y -dx9 -w 1024 -h 1024 -m 0 -f BC3_UNORM -sepalpha --swizzle rgb0 -o "$(wslpath -w "$texture_dir")" \
	"$(wslpath -w "$work_dir/covered_hotrod_n.png")" </dev/null
"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_covered_hotrod.py")" -- \
	--input "$(wslpath -w "$work_dir/source/source/Tent avto.fbx")" \
	--textures "$(wslpath -w "$texture_dir")" --work "$(wslpath -w "$work_dir")" \
	--output "$(wslpath -w "$project_dir/mod/meshes/drivables/clutter/covered_hotrod.nif")"
