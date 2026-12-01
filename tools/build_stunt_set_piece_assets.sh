#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
data_dir=${FNV_DATA:-/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data}
blender=${BLENDER:-/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe}
work_dir="$project_dir/assets/work/stunt-set-pieces"
textures=${STUNT_TEXTURES:-$(mktemp -d)}
[ -n "${STUNT_TEXTURES:-}" ] || trap 'rm -rf "$textures"' EXIT

python3 "$project_dir/tools/build_stunt_set_piece_textures.py"
cp "$project_dir/mod/textures/drivables/stunts/"stunt_*.dds "$textures/"
python3 - "$data_dir" "$textures" "$project_dir/tools" <<'PY'
import sys
sys.path.insert(0, sys.argv[3])
from bsa_archive import BSAReader
data, out = sys.argv[1], sys.argv[2]
readers = [BSAReader(f"{data}/{name}") for name in ("Fallout - Textures.bsa", "Fallout - Textures2.bsa")]
for path in (r"textures\architecture\trainstation\stationwoodply.dds", r"textures\architecture\trainstation\stationwoodply_n.dds",
		r"textures\architecture\nellis afb\nvnellisafbhangarroof_d.dds", r"textures\architecture\nellis afb\nvnellisafbhangarroof_n.dds",
		r"textures\architecture\wasteland\radiotower01_twr.dds", r"textures\architecture\wasteland\radiotower01_twr_n.dds"):
	reader = next(r for r in readers if r.has_file(path))
	with open(f"{out}/{path.rsplit(chr(92), 1)[1]}", "wb") as stream:
		stream.write(reader.extract(path))
PY

mkdir -p "$work_dir" "$project_dir/mod/meshes/drivables/stunts"
"$blender" --background --python "$(wslpath -w "$project_dir/tools/build_stunt_set_pieces.py")" -- \
	--textures "$(wslpath -w "$textures")" \
	--meshes "$(wslpath -w "$project_dir/mod/meshes/drivables/stunts")" \
	--work "$(wslpath -w "$work_dir")" "$@"
