"""Compare production CarCrushField.h coverage with an exhaustive grid scan."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="crush-cover-") as temporary:
    executable = Path(temporary) / "cover"
    for flags in (("-O2",), ("-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer")):
        subprocess.run(["g++", "-std=c++17", *flags, str(ROOT / "tests/CarCrushCoverHarness.cpp"), "-o", str(executable)], check=True)
        subprocess.run([str(executable), str(ROOT / "mod/meshes/drivables/effects/carcrush")], check=True)
