#!/usr/bin/env bash
#exports the NYC Formula project's car through the Unreal editor commandlet
set -euo pipefail
project_dir=$(cd "$(dirname "$0")/.." && pwd)
engine=${UNREAL_ENGINE:-/mnt/c/Program Files/Epic Games/UE_5.8}
editor="$engine/Engine/Binaries/Win64/UnrealEditor-Cmd.exe"
work="$project_dir/assets/work/nyc_formula"
test -x "$editor"
"$editor" "$(wslpath -w "$work/project/NYC_Formula.uproject")" \
	-run=pythonscript -script="$(wslpath -w "$project_dir/tools/export_unreal_assets.py")" \
	-ExportManifest="$(wslpath -w "$work/export_manifest.json")" \
	-unattended -nopause -nosplash -stdout -FullStdOutLogOutput \
	2>&1 | sed 's/\r$//' | tee "$work/export.log" | grep -E "LogPython|export|Error|error" | grep -v "LogShaderCompilers" || true
test -s "$work/export/export_report.json"
python3 - "$work/export/export_report.json" <<'PY'
import json, sys
report = json.load(open(sys.argv[1]))
print(f"{len(report['exported'])} exported, {len(report['failed'])} failed")
for path, error in report["failed"].items():
	print("FAILED", path, error.strip().splitlines()[-1])
PY
