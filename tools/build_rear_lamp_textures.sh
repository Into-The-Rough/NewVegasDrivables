#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
output_dir="$project_dir/mod/textures/drivables"
texconv=${TEXCONV:-/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe}
work_dir=$(mktemp -d)
trap 'rm -rf "$work_dir"' EXIT

mkdir -p "$output_dir"
for texture in rear_lamp_d rear_lamp_glow; do
	convert -background none "$project_dir/assets/source/$texture.svg" \
		"$work_dir/$texture.png"
	"$texconv" -nologo -y -dx9 -m 0 -f BC3_UNORM -sepalpha \
		-o "$(wslpath -w "$output_dir")" "$(wslpath -w "$work_dir/$texture.png")" \
		</dev/null >/dev/null
done

glow_mean=$(convert "$output_dir/rear_lamp_glow.dds" -format '%[fx:mean]' info:)
awk -v mean="$glow_mean" 'BEGIN { exit !(mean > 0.9) }' \
	|| { echo "rear lamp glow texture is empty" >&2; exit 1; }
