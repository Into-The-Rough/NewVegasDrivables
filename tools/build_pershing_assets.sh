#!/usr/bin/env bash
set -euo pipefail

#the source archive is assets/source/pershing/m26pershing.zip, extracted into assets/work/pershing/source
project_dir=$(cd "$(dirname "$0")/.." && pwd)
work_dir="$project_dir/assets/work/pershing"
source_dir="$work_dir/source"
texture_dir="$work_dir/textures_png"
mesh_dir="$project_dir/mod/meshes/drivables/pershing"
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}

if [[ ! -s "$source_dir/M26Piersing.fbx" ]]; then
	mkdir -p "$source_dir"
	unzip -o -q "$project_dir/assets/source/pershing/m26pershing.zip" -d "$source_dir/outer"
	unzip -o -q "$source_dir/outer/source/M26Piersing.zip" -d "$source_dir/inner"
	cp "$source_dir/inner/M26Piersing.fbx" "$source_dir/"
	cp "$source_dir/inner/texturas/"*.png "$source_dir/"
	rm -rf "$source_dir/outer" "$source_dir/inner"
fi
mkdir -p "$texture_dir" "$mesh_dir"
rm -f "$work_dir/build_report.json" "$work_dir/validation_report.json"

(cd "$project_dir/tools" && python3 make_pershing_textures.py --source "$source_dir" --output "$texture_dir")
bash "$project_dir/tools/compile_texture_manifest.sh" "$texture_dir"

"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_pershing.py")" -- \
	--input "$(wslpath -w "$source_dir/M26Piersing.fbx")" \
	--textures "$(wslpath -w "$texture_dir")" \
	--blend "$(wslpath -w "$work_dir/pershing_rigged.blend")" \
	--skeleton "$(wslpath -w "$mesh_dir/skeleton.nif")" \
	--body "$(wslpath -w "$mesh_dir/pershing.nif")" \
	--hulk "$(wslpath -w "$mesh_dir/pershing_hulk.nif")" \
	--preview "$(wslpath -w "$work_dir/preview.png")" \
	--controls-preview "$(wslpath -w "$work_dir/controls_preview.png")" \
	--report "$(wslpath -w "$work_dir/build_report.json")"
test -s "$work_dir/build_report.json"

python3 "$project_dir/tools/add_tire_fx_nodes.py" pershing
python3 "$project_dir/tools/build_phys_proxy.py" pershing --report --mass 42000 --clip 24 --track-floor
python3 "$project_dir/tools/build_skeleton_collision.py" pershing --force
python3 "$project_dir/tools/build_vehicle_onebody.py" pershing
python3 "$project_dir/tools/add_tire_fx_nodes.py" --check pershing
python3 "$project_dir/tools/add_tire_fx_nodes.py" --check --onebody pershing
(cd "$project_dir/tools" && python3 build_dynamic_wrecks.py pershing)
python3 "$project_dir/tools/add_pershing_environment.py"

python3 "$project_dir/tools/validate_pershing.py" \
	--skeleton "$mesh_dir/skeleton.nif" \
	--body "$mesh_dir/pershing.nif" \
	--onebody "$mesh_dir/pershing_onebody.nif" \
	--hulk "$mesh_dir/pershing_hulk.nif" \
	--textures "$project_dir/mod/textures/drivables" \
	--build-report "$work_dir/build_report.json" \
	--report "$work_dir/validation_report.json"

#a rotated or mistyped BSBound is invisible until you walk into the tank, so the
#whole fleet is rechecked after any asset build
python3 "$project_dir/tools/validate_vehicle_bounds.py"
