#!/usr/bin/env bash
set -euo pipefail
project_dir=$(cd "$(dirname "$0")/.." && pwd)
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
"$blender" --background --python-exit-code 1 --python "$(wslpath -w "$project_dir/tools/build_street_cleaner.py")" -- --root "$(wslpath -w "$project_dir")"
test -s "$project_dir/assets/work/street_cleaner/build_report.json"
python3 "$project_dir/tools/build_street_cleaner_finish.py"
python3 "$project_dir/tools/build_street_cleaner_driver.py"
python3 "$project_dir/tools/build_street_cleaner_audio.py"
python3 "$project_dir/tools/validate_street_cleaner.py"
