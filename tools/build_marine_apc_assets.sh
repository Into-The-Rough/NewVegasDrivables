#!/usr/bin/env bash
set -euo pipefail
project_dir=$(cd "$(dirname "$0")/.." && pwd)
work_dir="$project_dir/assets/work/marine-apc"
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
mkdir -p "$work_dir"
"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_marine_apc_extract.py")" > "$work_dir/extract.log" 2>&1
python3 "$project_dir/tools/build_marine_apc_textures.py"
bash "$project_dir/tools/compile_texture_manifest.sh" "$work_dir/textures_png"
PYTHONHASHSEED=0 python3 "$project_dir/tools/build_marine_apc.py"
python3 "$project_dir/tools/build_fleet_dust.py" marine-apc --no-textures
PYTHONHASHSEED=0 python3 "$project_dir/tools/build_marine_apc_validate.py"
PYTHONHASHSEED=0 python3 "$project_dir/tools/build_marine_apc_ramp_validate.py"
"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_marine_apc_preview.py")" > "$work_dir/preview.log" 2>&1
test -s "$work_dir/validation_report.json"
test -s "$work_dir/controls_preview.png"
