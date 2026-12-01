#!/usr/bin/env bash
set -euo pipefail
project_dir=$(cd "$(dirname "$0")/.." && pwd)
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
windows_python=${BLENDER_PYTHON:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/5.2/python/bin/python.exe}
cd "$project_dir"
mkdir -p assets/work/fo4-tank mod/meshes/drivables/fo4-tank
"$windows_python" "$(wslpath -w "$project_dir/tools/build_fo4_tank_extract.py")"
python3 tools/build_fo4_tank_prepare.py
bash tools/compile_texture_manifest.sh assets/work/fo4-tank/textures_png
WSLENV="${WSLENV:+$WSLENV:}PYTHONHASHSEED" PYTHONHASHSEED=0 "$blender" --background --python "$(wslpath -w "$project_dir/tools/build_fo4_tank.py")" > assets/work/fo4-tank/build.log 2>&1
PYTHONHASHSEED=0 python3 tools/build_fo4_tank_finish.py
