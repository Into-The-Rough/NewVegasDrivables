#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
source_dir="$project_dir/assets/source/fallout-2-highwayman/original"
work_dir="$project_dir/assets/work/highwayman"
png_dir="$work_dir/textures_png"
mesh_dir="$project_dir/mod/meshes/drivables/highwayman"
dds_dir="$project_dir/mod/textures/drivables"
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
texconv=${TEXCONV:-/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe}

mkdir -p "$png_dir" "$mesh_dir" "$dds_dir"
python3 "$project_dir/tools/make_highwayman_textures.py" \
	--source "$source_dir/textures" \
	--output "$png_dir"

for atlas in 0 1 2 3; do
	suffix="_$atlas"
	if [[ $atlas == 0 ]]; then
		suffix=""
	fi
	for texture in "highwayman${suffix}_d" "highwayman${suffix}_hulk_d"; do
		format=BC1_UNORM
		if [[ $atlas == 2 ]]; then
			format=BC3_UNORM
		fi
		"$texconv" -nologo -y -dx9 -m 0 -f "$format" -sepalpha \
			-o "$(wslpath -w "$dds_dir")" "$(wslpath -w "$png_dir/$texture.png")" \
			</dev/null >/dev/null
	done
	texture="highwayman${suffix}_n"
	"$texconv" -nologo -y -dx9 -m 0 -f BC3_UNORM -sepalpha \
		-o "$(wslpath -w "$dds_dir")" "$(wslpath -w "$png_dir/$texture.png")" \
		</dev/null >/dev/null
	texture="highwayman${suffix}_m"
	"$texconv" -nologo -y -dx9 -m 0 -f BC1_UNORM \
		-o "$(wslpath -w "$dds_dir")" "$(wslpath -w "$png_dir/$texture.png")" \
		</dev/null >/dev/null
done

"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_highwayman.py")" -- \
	--input "$(wslpath -w "$source_dir/model.dae")" \
	--textures "$(wslpath -w "$dds_dir")" \
	--blend "$(wslpath -w "$work_dir/highwayman_rigged.blend")" \
	--skeleton "$(wslpath -w "$mesh_dir/skeleton.nif")" \
	--body "$(wslpath -w "$mesh_dir/highwayman.nif")" \
	--hulk "$(wslpath -w "$mesh_dir/highwayman_hulk.nif")" \
	--preview "$(wslpath -w "$work_dir/preview.png")" \
	--controls-preview "$(wslpath -w "$work_dir/controls_preview.png")" \
	--report "$(wslpath -w "$work_dir/build_report.json")"
sed -i 's/\r$//' "$work_dir/build_report.json"

"$blender" --background "$(wslpath -w "$work_dir/highwayman_rigged.blend")" \
	--python "$(wslpath -w "$project_dir/tools/measure_wheel_well_clearance.py")" -- \
	--report "$(wslpath -w "$work_dir/wheel_well_clearance_report.json")"
sed -i 's/\r$//' "$work_dir/wheel_well_clearance_report.json"

python3 "$project_dir/tools/add_highwayman_footrest_sockets.py"
python3 "$project_dir/tools/add_tire_fx_nodes.py" highwayman
python3 "$project_dir/tools/build_phys_proxy.py" highwayman --box --mass 1600 \
	--clip 22 --compound-belly 48 --end-bevel 18
python3 "$project_dir/tools/build_phys_proxy.py" highwayman --box --mass 1600 \
	--output highwayman_parkedproxy.nif --static-layer

python3 "$project_dir/tools/validate_highwayman.py" \
	--skeleton "$mesh_dir/skeleton.nif" \
	--body "$mesh_dir/highwayman.nif" \
	--hulk "$mesh_dir/highwayman_hulk.nif" \
	--textures "$dds_dir" \
	--build-report "$work_dir/build_report.json" \
	--report "$work_dir/validation_report.json"

python3 "$project_dir/tools/merge_highwayman_onebody.py"
python3 "$project_dir/tools/split_highwayman_door.py"
python3 "$project_dir/tools/unskin_highwayman_onebody.py"
python3 "$project_dir/tools/repair_car_doors.py" highwayman
python3 "$project_dir/tools/validate_highwayman_door.py"
python3 "$project_dir/tools/build_fleet_punctures.py" highwayman
python3 "$project_dir/tools/build_highwayman_bonnet.py" \
	--output "$mesh_dir/highwayman_onebody.nif" \
	--details "$project_dir/assets/work/highwayman-bonnet/engine_geometry.json"
python3 "$project_dir/tools/build_highwayman_bonnet_prop.py"
python3 "$project_dir/tools/validate_highwayman_door.py"
python3 "$project_dir/tools/validate_wheel_guard_assets.py" highwayman
bash "$project_dir/tools/build_headlight_cone_texture.sh"
bash "$project_dir/tools/build_rear_lamp_textures.sh"
"$blender" --background "$(wslpath -w "$work_dir/highwayman_rigged.blend")" \
	--python "$(wslpath -w "$project_dir/tools/bake_highwayman_body.py")" -- \
	--source "$(wslpath -w "$source_dir/textures")" \
	--photo "$(wslpath -w "$project_dir/assets/source/polyhaven-rusty-metal-02/rusty_metal_02_diff_2k.jpg")" \
	--output "$(wslpath -w "$project_dir/assets/work/highwayman-body")"
python3 "$project_dir/tools/make_highwayman_body.py"
python3 "$project_dir/tools/make_highwayman_clean.py"
python3 "$project_dir/tools/make_highwayman_showroom.py"
python3 "$project_dir/tools/apply_highwayman_body.py"
python3 "$project_dir/tools/build_highwayman_lamps.py"
mkdir -p "$project_dir/assets/work/highwayman-blower"
"$blender" --background --python-exit-code 1 --python "$(wslpath -w "$project_dir/tools/build_highwayman_blower.py")" -- \
	--output "$(wslpath -w "$project_dir/assets/work/highwayman-blower")"
python3 "$project_dir/tools/make_highwayman_blower.py"
python3 "$project_dir/tools/remap_highwayman_plate.py"
#wheel sheets: the donor wheels are projected onto the wheel mapping, then composed
for archive in classic-wheel wheel-lowpoly; do
	[ -d "$project_dir/assets/source/$archive/original" ] || unzip -q "$project_dir/assets/source/$archive/$archive.zip" -d "$project_dir/assets/source/$archive/original"
done
mkdir -p "$project_dir/assets/work/highwayman-wheels"
"$blender" --background --python "$(wslpath -w "$project_dir/tools/bake_highwayman_wheels.py")" -- \
	"$(wslpath -w "$project_dir/assets/source/classic-wheel/original/source/Minor Tyre.glb")" \
	"$(wslpath -w "$project_dir/assets/work/highwayman-wheels/classic.npz")" 2048 auto "19.4:16.5,27:27"
"$blender" --background --python "$(wslpath -w "$project_dir/tools/bake_highwayman_wheels.py")" -- \
	"$(wslpath -w "$project_dir/assets/source/wheel-lowpoly/original/source/hoxsvl_wheel_v1.fbx")" \
	"$(wslpath -w "$project_dir/assets/work/highwayman-wheels/scan.npz")" 2048 auto "11.5:16.5,27:27"
python3 "$project_dir/tools/make_highwayman_wheels.py"
python3 "$project_dir/tools/remap_highwayman_wheels.py"
python3 "$project_dir/tools/build_highwayman_panes.py"
python3 "$project_dir/tools/build_tint_films.py" highwayman
python3 "$project_dir/tools/add_highwayman_livery.py"
python3 "$project_dir/tools/validate_highwayman_fuel_cap.py"
python3 "$project_dir/tools/add_highwayman_environment.py"
python3 "$project_dir/tools/reduce_engine_bay_textures.py" --output "$dds_dir"
python3 "$project_dir/tools/reduce_highwayman_normals.py" --output "$dds_dir"
python3 "$project_dir/tools/reduce_environment_masks.py" --output "$dds_dir" \
	--names highwayman_1_m.dds highwayman_2_m.dds highwayman_3_m.dds highwayman_body_m.dds

python3 "$project_dir/tools/build_highwayman_glass.py" --output "$project_dir/mod"
PYTHONHASHSEED=0 python3 "$project_dir/tools/highwayman_cabin_lining.py"
python3 "$project_dir/tools/fit_sedan_clearance.py" highwayman
PYTHONHASHSEED=0 python3 "$project_dir/tools/build_car_crush_assets.py" 'meshes\drivables\highwayman\highwayman_onebody.nif' \
	'meshes\drivables\highwayman\highwayman_hulk.nif'

#a rotated or mistyped BSBound is invisible until you walk into the car, so the
#whole fleet is rechecked after any asset build
python3 "$project_dir/tools/validate_vehicle_bounds.py"
