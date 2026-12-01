#!/usr/bin/env bash
set -euo pipefail
project_dir=$(cd "$(dirname "$0")/.." && pwd)
cd "$project_dir/tools"
python3 make_jeep_army_textures.py
python3 build_jeep_army.py
python3 fit_jeep_army_nose_collision.py
python3 build_jeep_army_features.py
python3 build_prop_dust.py jeep_army --rebuild
python3 register_imported_car_parts.py
python3 add_jeep_army_records.py
python3 validate_jeep_army.py
