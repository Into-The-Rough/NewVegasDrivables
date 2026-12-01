#!/usr/bin/env bash
#compiles every PNG listed in a bake folder's manifest.txt (name|format|usage) to DDS
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
png_dir=$1
dds_dir="$project_dir/mod/textures/drivables"
texconv=${TEXCONV:-/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe}

mkdir -p "$dds_dir"

while IFS='|' read -r filename compression usage; do
    options=(-nologo -y -dx9 -m 0 -f "$compression" -o "$(wslpath -w "$dds_dir")")
    if [[ "$usage" == normal ]]; then
        options+=(-sepalpha)
    fi
    "$texconv" "${options[@]}" "$(wslpath -w "$png_dir/$filename")" </dev/null >/dev/null
    case "$filename" in
        highwayman_[123]_n.png|highwayman_body_n.png|highwayman_clean_[23]_n.png|highwayman_clean_body_n.png)
            python3 "$project_dir/tools/reduce_highwayman_normals.py" --output "$dds_dir" --names "${filename%.png}.dds"
            ;;
        highwayman_[123]_m.png|highwayman_body_m.png|alien_craft_a_m.png)
            python3 "$project_dir/tools/reduce_environment_masks.py" --output "$dds_dir" --names "${filename%.png}.dds"
            ;;
    esac
done < "$png_dir/manifest.txt"

if rg -q '^highwayman_2_(hulk_d|[dnm])\.png\|' "$png_dir/manifest.txt"; then
    python3 "$project_dir/tools/build_highwayman_glass.py" --output "$project_dir/mod" --textures-only
fi

echo "compiled $(wc -l < "$png_dir/manifest.txt") textures from $png_dir"
