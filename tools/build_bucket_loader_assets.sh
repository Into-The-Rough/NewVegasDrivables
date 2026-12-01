#!/usr/bin/env bash
set -euo pipefail
project_dir=$(cd "$(dirname "$0")/.." && pwd)
export PYTHONHASHSEED=0
python3 "$project_dir/tools/build_bucket_loader.py"
python3 "$project_dir/tools/build_bucket_loader_driver.py"
python3 "$project_dir/tools/build_bucket_loader_audio.py"
python3 "$project_dir/tools/validate_bucket_loader.py"
python3 "$project_dir/tools/build_bucket_loader_preview.py"
