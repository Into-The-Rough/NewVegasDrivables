#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
source_svg="$project_dir/assets/source/headlight_cone.svg"
output_dir="$project_dir/mod/textures/drivables"
texconv=${TEXCONV:-/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe}
work_dir=$(mktemp -d)
trap 'rm -rf "$work_dir"' EXIT

mkdir -p "$output_dir"
convert -background none "$source_svg" "$work_dir/headlight_cone.png"
"$texconv" -nologo -y -dx9 -m 0 -f BC3_UNORM -sepalpha \
	-o "$(wslpath -w "$output_dir")" "$(wslpath -w "$work_dir/headlight_cone.png")" \
	</dev/null >/dev/null
