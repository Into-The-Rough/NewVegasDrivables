#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)

python3 "$project_dir/tools/build_vehicle_onebody.py" \
	buggy hotrod old_rusty_car buggy_736 corvega truck_flatbed patrol_car death_car golf_cart
python3 "$project_dir/tools/author_hotrod_exhaust.py"
python3 "$project_dir/tools/author_sooty_exhaust.py"
python3 "$project_dir/tools/add_tire_fx_nodes.py" --check buggy hotrod
python3 "$project_dir/tools/add_tire_fx_nodes.py" --check --onebody buggy hotrod
python3 "$project_dir/tools/validate_wheel_guard_assets.py"
PYTHONHASHSEED=0 python3 "$project_dir/tools/prepare_deformation_fleet.py" --install
PYTHONHASHSEED=0 python3 "$project_dir/tools/build_dynamic_wrecks.py"
