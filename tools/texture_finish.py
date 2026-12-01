#!/usr/bin/env python3
"""Rewrite a single-level PIL DDS as one the game loads without converting it.

usage: python3 tools/texture_finish.py dxt1|mips <file.dds>...

dxt1 compresses flat colour with a full mip chain, mips keeps the pixels exact as X8R8G8B8 with a full chain.
"""
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TEXCONV = ROOT.parent / "concrete-barriers-fnv/tools/vendor/texconv.exe"
#an rgb24 dds is converted to 32-bit on every load, d3dx builds the missing mips as well
FORMATS = {"dxt1": "BC1_UNORM", "mips": "B8G8R8X8_UNORM"}


def windows(path):
    return subprocess.run(["wslpath", "-w", str(path)], capture_output=True, text=True, check=True).stdout.strip()


def finish(path, kind):
    path = Path(path).resolve()
    subprocess.run([str(TEXCONV), "-nologo", "-y", "-dx9", "-m", "0", "-f", FORMATS[kind], "-o", windows(path.parent),
        windows(path)], check=True, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL)


if __name__ == "__main__":
    if len(sys.argv) < 3 or sys.argv[1] not in FORMATS:
        sys.exit(__doc__)
    for name in sys.argv[2:]:
        finish(name, sys.argv[1])
