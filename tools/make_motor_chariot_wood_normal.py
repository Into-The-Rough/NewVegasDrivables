#!/usr/bin/env python3
"""The motor chariot's wood normal map from the vanilla diffuse it shares.

usage: python3 tools/make_motor_chariot_wood_normal.py [strength] [--write]
"""
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from bsa_archive import BSAReader

BSA = "/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Textures.bsa"
SOURCE = "textures/architecture/wasteland/nvjacobstownwall.dds"
TEXCONV = str(ROOT.parent / "concrete-barriers-fnv/tools/vendor/texconv.exe")
STRENGTH = float(sys.argv[1]) if len(sys.argv) > 1 and sys.argv[1] != "--write" else 4.0
work = Path(tempfile.mkdtemp(prefix="chariot-wood-n-"))
out_dir = ROOT / "mod/textures/drivables"

src = work / "src" / "nvjacobstownwall.dds"
src.parent.mkdir(exist_ok=True)
src.write_bytes(BSAReader(BSA).extract(SOURCE))
diffuse = Image.open(src).convert("RGB")
lum = np.asarray(diffuse.convert("L").filter(ImageFilter.GaussianBlur(1.0)), float) / 255
#central differences with wrap, the sampler wraps
gx = (np.roll(lum, -1, 1) - np.roll(lum, 1, 1)) * 0.5
gy = (np.roll(lum, -1, 0) - np.roll(lum, 1, 0)) * 0.5
#vanilla fnv green: +y is up the sheet, so ny = +dh/dv = -dh/drow
n = np.dstack((-gx * STRENGTH, -gy * STRENGTH, np.ones_like(lum)))
n /= np.linalg.norm(n, axis=2, keepdims=True)
rgb = np.clip(np.rint((n * 0.5 + 0.5) * 255), 0, 255).astype(np.uint8)
#alpha is the specular mask, dull wood like vanilla wood sheets
alpha = np.clip(np.rint(14 + lum * 36), 0, 255).astype(np.uint8)
png = work / "motor_chariot_wood_n.png"
Image.fromarray(np.dstack((rgb, alpha)), "RGBA").save(png)
tilt = np.degrees(np.arccos(n[..., 2]))
strip = tilt[:, :64]
print(f"strength {STRENGTH} tilt mean {tilt.mean():.2f} p95 {np.percentile(tilt, 95):.2f} "
	f"strip mean {strip.mean():.2f} p95 {np.percentile(strip, 95):.2f} alpha mean {alpha.mean() / 255:.3f}")
if "--write" in sys.argv:
	win = lambda p: subprocess.run(["wslpath", "-w", str(p)], capture_output=True, text=True, check=True).stdout.strip()
	subprocess.run([TEXCONV, "-nologo", "-y", "-dx9", "-m", "0", "-f", "BC3_UNORM", "-sepalpha",
		"-o", win(out_dir), win(png)], check=True, stdin=subprocess.DEVNULL)
