#!/usr/bin/env bash
set -euo pipefail
project_dir=$(cd "$(dirname "$0")/.." && pwd)
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
texconv=${TEXCONV:-/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe}
cd "$project_dir"
variant=${1:-commonwealth}
args=()
work=assets/work/tank-camouflage
if [[ "$variant" == pershing ]]; then
    args=(--pershing)
    work=assets/work/pershing-camouflage
fi
python3 tools/prepare_tank_camouflage.py "${args[@]}"
texture_dir="$project_dir/mod/textures/drivables/clutter"
mkdir -p "$texture_dir" mod/meshes/drivables/clutter
if [[ "$variant" == commonwealth ]]; then
for name in tank_camouflage_d tank_camouflage_n; do
    "$texconv" -nologo -y -dx9 -m 0 -f BC3_UNORM -sepalpha \
        -o "$(wslpath -w "$texture_dir")" \
        "$(wslpath -w "$project_dir/assets/work/tank-camouflage/$name.png")"
done
fi
WSLENV="${WSLENV:+$WSLENV:}PYTHONHASHSEED" PYTHONHASHSEED=0 \
    "$blender" --background --python-exit-code 1 --python \
    "$(wslpath -w "$project_dir/tools/build_tank_camouflage.py")" -- "${args[@]}" \
    > "$work/build.log" 2>&1
PYTHONHASHSEED=0 python3 tools/finish_tank_camouflage.py "${args[@]}"
