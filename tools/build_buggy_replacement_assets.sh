#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 1 ]]; then
    echo "usage: $0 apocalyptic|type736" >&2
    exit 2
fi

project_dir=$(cd "$(dirname "$0")/.." && pwd)
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}

case "$1" in
    apocalyptic)
        asset=apocalyptic-off-road-buggy
        mesh_dir="$project_dir/mod/meshes/drivables/buggy"
        body_name=buggy.nif
        hulk_name=buggy_hulk.nif
        profile=Vehicle1
        hull_name=kBuggySupportHull
        hull_id=2
        fx_target=buggy
        ;;
    type736)
        asset=buggy-type-736
        mesh_dir="$project_dir/mod/meshes/drivables/buggy_736"
        body_name=buggy_736.nif
        hulk_name=buggy_736_hulk.nif
        profile=Vehicle9
        hull_name=kBuggy736SupportHull
        hull_id=3
        fx_target=buggy_736
        ;;
    *)
        echo "unknown variant: $1" >&2
        exit 2
        ;;
esac

source_dir="$project_dir/assets/work/$asset/source"
texture_dir="$project_dir/assets/work/$asset/textures_png"
report_dir="$project_dir/assets/work/$asset"
mkdir -p "$source_dir" "$texture_dir" "$mesh_dir"
rm -f "$report_dir/build_report.json" "$report_dir/validation_report.json" \
    "$report_dir/wheel_well_clearance_report.json"
unzip -oq "$project_dir/assets/source/$asset/source.zip" -d "$source_dir"

if [[ "$1" == apocalyptic ]]; then
    mkdir -p "$source_dir/source_unpacked"
    unzip -oq "$source_dir/source/Buggy.zip" -d "$source_dir/source_unpacked"
    input="$source_dir/source_unpacked/Buggy.fbx"
else
    input="$source_dir/source/Buggy_Low_Sketchfab.fbx"
fi

python3 "$project_dir/tools/make_buggy_replacement_textures.py" \
    --variant "$1" --source "$source_dir" --output "$texture_dir"
"$project_dir/tools/compile_buggy_replacement_textures.sh" "$asset"

"$blender" --background --python-exit-code 1 --python "$(wslpath -w "$project_dir/tools/build_buggy_replacement.py")" -- \
    --variant "$1" \
    --input "$(wslpath -w "$input")" \
    --textures "$(wslpath -w "$texture_dir")" \
    --blend "$(wslpath -w "$report_dir/${asset}_rigged.blend")" \
    --skeleton "$(wslpath -w "$mesh_dir/skeleton.nif")" \
    --body "$(wslpath -w "$mesh_dir/$body_name")" \
    --hulk "$(wslpath -w "$mesh_dir/$hulk_name")" \
    --preview "$(wslpath -w "$report_dir/preview.png")" \
    --controls-preview "$(wslpath -w "$report_dir/controls_preview.png")" \
    --report "$(wslpath -w "$report_dir/build_report.json")"

test -s "$report_dir/build_report.json"
well_args=()
if [[ "$1" == apocalyptic ]]; then
    "$blender" --background "$(wslpath -w "$report_dir/${asset}_rigged.blend")" \
        --python "$(wslpath -w "$project_dir/tools/measure_wheel_well_clearance.py")" -- \
        --report "$(wslpath -w "$report_dir/wheel_well_clearance_report.json")" \
        --steer-max 24 --max-travel 30 --expect-open-wheels \
        --linkage-compression 8 --linkage-droop 6
    test -s "$report_dir/wheel_well_clearance_report.json"
    well_args=(--well-report "$(wslpath -w "$report_dir/wheel_well_clearance_report.json")")
fi
python3 "$project_dir/tools/add_tire_fx_nodes.py" "$fx_target"
if [[ "$1" == apocalyptic ]]; then
	python3 "$project_dir/tools/build_phys_proxy.py" buggy \
		--hull kBuggySupportHull --mass 1200 --clip 28
    python3 "$project_dir/tools/build_vehicle_onebody.py" buggy
	python3 "$project_dir/tools/add_tire_fx_nodes.py" --check buggy
	python3 "$project_dir/tools/add_tire_fx_nodes.py" --check --onebody buggy
else
	python3 "$project_dir/tools/build_phys_proxy.py" buggy_736 \
		--hull kBuggy736SupportHull --mass 1300 --clip 22
    python3 "$project_dir/tools/build_vehicle_onebody.py" buggy_736
	bash "$project_dir/tools/build_rear_lamp_textures.sh"
fi
"$blender" --background --python-exit-code 1 --python "$(wslpath -w "$project_dir/tools/validate_buggy_replacement.py")" -- \
    --skeleton "$(wslpath -w "$mesh_dir/skeleton.nif")" \
    --body "$(wslpath -w "$mesh_dir/$body_name")" \
    --hulk "$(wslpath -w "$mesh_dir/$hulk_name")" \
    --textures "$(wslpath -w "$project_dir/mod/textures/drivables")" \
    --build-report "$(wslpath -w "$report_dir/build_report.json")" \
    "${well_args[@]}" \
    --config "$(wslpath -w "$project_dir/config/NewVegasDrivables.ini")" \
    --profile "$profile" \
    --cpp "$(wslpath -w "$project_dir/drivables/ParkedVehicles.cpp")" \
    --hull-name "$hull_name" \
    --hull-id "$hull_id" \
    --skeleton-collision \
    --vehicle-fx \
    --report "$(wslpath -w "$report_dir/validation_report.json")"
test -s "$report_dir/validation_report.json"

#a rotated or mistyped BSBound is invisible until you walk into the car, so the
#whole fleet is rechecked after any asset build
python3 "$project_dir/tools/validate_vehicle_bounds.py"
