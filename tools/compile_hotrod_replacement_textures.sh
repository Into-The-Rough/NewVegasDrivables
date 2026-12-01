#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
png_dir="$project_dir/assets/work/hotrod-replacement/textures_png"
dds_dir="$project_dir/mod/textures/drivables"
texconv=${TEXCONV:-/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe}

mkdir -p "$dds_dir"

while IFS='|' read -r filename compression usage; do
    options=(-nologo -y -dx9 -m 0 -f "$compression" -o "$(wslpath -w "$dds_dir")")
    if [[ "$usage" == normal ]]; then
        options+=(-sepalpha)
    fi
    "$texconv" "${options[@]}" "$(wslpath -w "$png_dir/$filename")" </dev/null >/dev/null
done < "$png_dir/manifest.txt"

echo "compiled replacement hotrod textures"
