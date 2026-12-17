#!/usr/bin/env bash
set -euo pipefail
project_dir=$(cd "$(dirname "$0")/.." && pwd)
work_dir="$project_dir/assets/work/desoto"
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
seven_zip=${SEVEN_ZIP:-/mnt/c/Program Files/7-Zip/7z.exe}
mkdir -p "$work_dir/source/model" "$project_dir/mod/meshes/drivables/desoto"
unzip -oq "$project_dir/assets/source/desoto/source.zip" -d "$work_dir/source"
"$seven_zip" x -y "-o$(wslpath -w "$work_dir/source/model")" "$(wslpath -w "$work_dir/source/source/oldcar2.rar.rar")" >/dev/null
python3 "$project_dir/tools/make_desoto_textures.py"
"$project_dir/tools/compile_buggy_replacement_textures.sh" desoto
"$blender" --background --factory-startup --python-exit-code 1 --python "$(wslpath -w "$project_dir/tools/build_desoto.py")"
python3 "$project_dir/tools/build_desoto_runtime_assets.py"
python3 "$project_dir/tools/build_desoto_features.py"
python3 "$project_dir/tools/build_desoto_shared_engine.py"
PYTHONHASHSEED=0 python3 "$project_dir/tools/build_car_crush_assets.py" 'meshes\drivables\desoto\desoto_onebody.nif'
python3 "$project_dir/tools/validate_desoto.py"
python3 "$project_dir/tools/validate_desoto_features.py"
