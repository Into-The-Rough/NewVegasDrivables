#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 1 ]]; then
    echo "usage: $0 apocalyptic-off-road-buggy|buggy-type-736" >&2
    exit 2
fi

project_dir=$(cd "$(dirname "$0")/.." && pwd)
png_dir="$project_dir/assets/work/$1/textures_png"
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

echo "compiled $1 textures"
