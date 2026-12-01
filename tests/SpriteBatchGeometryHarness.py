"""Exercise SpriteBatchGeometry.cpp ownership; native layout is checked separately."""
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/SpriteBatchGeometry.cpp").read_text()
source = re.sub(r'^#include (?!"SpriteBatchGeometry.h").*\n', '', source, flags=re.M)
# The host fixture uses 64-bit pointers. Win32 layout assertions remain in the DLL build.
source = re.sub(r'^\s*static_assert\([^\n]+\);\n', '\n', source, flags=re.M)
with tempfile.TemporaryDirectory(prefix="sprite-batch-") as temporary:
    folder = Path(temporary)
    (folder / "SpriteBatchGeometryProduction.inl").write_text(source)
    binary = folder / "test"
    subprocess.run(["g++", "-std=c++20", "-O1", "-g", "-Wall", "-Wextra", "-Werror",
                    "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie",
                    "-I", str(folder), "-I", str(root / "drivables"),
                    str(root / "tests/SpriteBatchGeometryHarness.cpp"), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
