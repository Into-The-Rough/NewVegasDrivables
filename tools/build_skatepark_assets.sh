#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
data_dir=${FNV_DATA:-/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data}
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
archive=${SKATEPARK_SOURCE:-$project_dir/assets/source/skatepark-kit/source.zip}
work_dir="$project_dir/assets/work/skatepark"
mesh_dir="$project_dir/mod/meshes/drivables/skatepark"
textures=$(mktemp -d)
trap 'rm -rf "$textures"' EXIT

(cd "$project_dir/tools" && python3 build_skatepark_textures.py)
cp "$project_dir/mod/textures/drivables/skatepark/"skatepark_*.dds "$textures/"

python3 - "$data_dir" "$textures" "$project_dir/tools" <<'PY'
import sys
sys.path.insert(0, sys.argv[3])
from bsa_archive import BSAReader
data, out = sys.argv[1], sys.argv[2]
readers = [BSAReader(f"{data}/{name}") for name in ("Fallout - Textures.bsa", "Fallout - Textures2.bsa")]
for path in (r"textures\architecture\wood shack\boards.dds", r"textures\architecture\wood shack\boards_n.dds",
		r"textures\architecture\trainstation\stationwoodply.dds", r"textures\architecture\trainstation\stationwoodply_n.dds",
		r"textures\architecture\wasteland\concreteslab01.dds", r"textures\architecture\wasteland\concreteslab01_n.dds"):
	reader = next(r for r in readers if r.has_file(path))
	with open(f"{out}/{path.rsplit(chr(92), 1)[1]}", "wb") as stream:
		stream.write(reader.extract(path))
PY

mkdir -p "$work_dir" "$mesh_dir"
"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_skatepark.py")" -- \
	--source "$(wslpath -w "$archive")" \
	--textures "$(wslpath -w "$textures")" \
	--meshes "$(wslpath -w "$mesh_dir")" \
	--work "$(wslpath -w "$work_dir")"
(cd "$project_dir/tools" && python3 add_skatepark.py)
