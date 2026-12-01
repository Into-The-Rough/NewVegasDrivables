#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
work_dir="$project_dir/assets/work/highwayman-bonnet"
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}

mkdir -p "$work_dir"
PYTHONHASHSEED=0 python3 "$project_dir/tools/build_highwayman_bonnet.py"
"$blender" --background --factory-startup --python-exit-code 1 \
    --python "$(wslpath -w "$project_dir/tools/build_highwayman_engine_bay.py")" \
    > "$work_dir/geometry_build.log" 2>&1
PYTHONHASHSEED=0 python3 "$project_dir/tools/build_highwayman_bonnet.py" \
    --input "$work_dir/highwayman_bonnet.nif" --details "$work_dir/engine_geometry.json"
PYTHONHASHSEED=0 python3 "$project_dir/tools/validate_highwayman_bonnet.py" --sweep \
    > "$work_dir/validation.log" 2>&1
"$blender" --background --factory-startup --python-exit-code 1 \
    --python "$(wslpath -w "$project_dir/tools/render_highwayman_bonnet.py")" \
    > "$work_dir/render.log" 2>&1
printf 'asset preview ready: %s\n' "$(wslpath -w "$work_dir")"
