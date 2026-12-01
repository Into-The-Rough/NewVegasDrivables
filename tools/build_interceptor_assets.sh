#!/usr/bin/env bash
set -euo pipefail
project_dir=$(cd "$(dirname "$0")/.." && pwd)
work_dir="$project_dir/assets/work/interceptor"
source_dir="$work_dir/source"
mesh_dir="$project_dir/mod/meshes/drivables/interceptor"
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
mkdir -p "$source_dir/model" "$mesh_dir" "$work_dir/textures_png"
unzip -oq "$project_dir/assets/source/interceptor/source.zip" -d "$source_dir"
unzip -oq "$source_dir/source/model.zip" -d "$source_dir/model"
python3 "$project_dir/tools/make_interceptor_textures.py" --source "$source_dir/textures" --output "$work_dir/textures_png"
bash "$project_dir/tools/compile_buggy_replacement_textures.sh" interceptor
"$blender" --background --python-exit-code 1 --python "$(wslpath -w "$project_dir/tools/build_interceptor.py")" -- \
    --input "$(wslpath -w "$source_dir/model/model.dae")" \
    --textures "$(wslpath -w "$work_dir/textures_png")" \
    --blend "$(wslpath -w "$work_dir/interceptor_rigged.blend")" \
    --skeleton "$(wslpath -w "$mesh_dir/skeleton.nif")" \
    --body "$(wslpath -w "$mesh_dir/interceptor.nif")" \
    --hulk "$(wslpath -w "$mesh_dir/interceptor_hulk.nif")" \
    --preview "$(wslpath -w "$work_dir/preview.png")" \
    --controls-preview "$(wslpath -w "$work_dir/controls_preview.png")" \
    --report "$(wslpath -w "$work_dir/build_report.json")"
python3 "$project_dir/tools/build_skeleton_collision.py" interceptor --force
python3 "$project_dir/tools/build_phys_proxy.py" interceptor --box --mass 1700 --clip 19 --compound-belly 34 --end-bevel 84 --end-floor 44
python3 "$project_dir/tools/build_phys_proxy.py" interceptor --report --mass 1700 --output interceptor_parkedproxy.nif --static-layer
python3 "$project_dir/tools/build_interceptor_onebody.py"
python3 "$project_dir/tools/build_interceptor_parts.py"
python3 "$project_dir/tools/validate_interceptor.py"
