#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)

python3 "$project_dir/tools/build_phys_proxy.py" hotrod --box --mass 1500 \
	--clip 21 --compound-belly 47 --end-bevel 18
python3 "$project_dir/tools/build_phys_proxy.py" hotrod \
	--hull kHotrodSupportHull --mass 1500 --clip 21 \
	--output hotrod_parkedproxy.nif --static-layer
python3 "$project_dir/tools/build_phys_proxy.py" highwayman --box --mass 1600 \
	--clip 22 --compound-belly 48 --end-bevel 18
python3 "$project_dir/tools/fit_sedan_clearance.py" highwayman
python3 "$project_dir/tools/build_car_crush_assets.py" 'meshes\drivables\highwayman\highwayman_onebody.nif'
python3 "$project_dir/tools/build_phys_proxy.py" old_rusty_car --box --mass 1500 \
	--clip 21 --compound-belly 47 --end-bevel 18
python3 "$project_dir/tools/build_phys_proxy.py" corvega --box --mass 1850 \
	--clip 21 --compound-belly 49 --end-bevel 20
python3 "$project_dir/tools/build_phys_proxy.py" death_car --box --mass 1600 \
	--clip 30 --compound-belly 58 --end-bevel 20
python3 "$project_dir/tools/build_phys_proxy.py" patrol_car --box --mass 1500 \
	--clip 26 --compound-belly 50 --end-bevel 18
python3 "$project_dir/tools/build_vehicle_onebody.py" \
	hotrod old_rusty_car corvega death_car patrol_car
