#!/usr/bin/env bash
set -euo pipefail
project_dir=$(cd "$(dirname "$0")/.." && pwd)
cd "$project_dir"
python3 tools/prepare_apc_cover.py
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
WSLENV="${WSLENV:+$WSLENV:}PYTHONHASHSEED" PYTHONHASHSEED=0 \
    "$blender" --background --python-exit-code 1 --python \
    "$(wslpath -w "$project_dir/tools/build_apc_cover.py")" > build/apc-cover/build.log 2>&1
PYTHONHASHSEED=0 python3 tests/APCCoverAssets.py
