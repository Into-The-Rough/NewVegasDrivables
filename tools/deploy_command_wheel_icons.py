#!/usr/bin/env python3

import argparse
from datetime import datetime
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time

from import_command_wheel_icons import ICONS, OUTPUT, ROOT, validate_texture
from prepare_generated_horse_icons import NAMES as GENERATED_HORSE_ICONS


DESTINATION = Path("/mnt/d/Modding/VNV/mods/New Vegas Drivables")


def game_is_running():
    result = subprocess.run([
        "/mnt/c/Windows/System32/tasklist.exe", "/FI", "IMAGENAME eq FalloutNV.exe", "/NH",
    ], capture_output=True, text=True, check=True, timeout=10)
    return "falloutnv.exe" in result.stdout.lower()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", type=Path, default=OUTPUT)
    parser.add_argument("--wait", action="store_true")
    args = parser.parse_args()
    assets = {}
    icons = [(wheel, name) for wheel, name, _, _ in ICONS]
    icons += [("horsewheel", name) for name in GENERATED_HORSE_ICONS]
    for wheel, name in icons:
        for state in ("off", "on"):
            relative = Path(wheel) / f"{name}_{state}.dds"
            source = args.source / relative
            validate_texture(source)
            assets[Path("textures/interface/drivables") / relative] = source.read_bytes()
    menu = Path("menus/Drivables/HorseCommandWheel.xml")
    assets[menu] = (ROOT / "mod" / menu).read_bytes()
    print(f"Prepared {len(assets) - 1} validated textures and wheel layout.", flush=True)
    waiting = False
    while True:
        try:
            running = game_is_running()
        except (subprocess.SubprocessError, OSError) as error:
            if not args.wait:
                raise
            print(f"Process check failed; deployment deferred: {error}", flush=True)
            time.sleep(5)
            continue
        if not running:
            break
        if not args.wait:
            raise SystemExit("New Vegas is running; use --wait to deploy after it closes.")
        if not waiting:
            print("Waiting for FalloutNV.exe to close.", flush=True)
            waiting = True
        time.sleep(5)
    backup = ROOT / "build/command-wheel-icons" / datetime.now().strftime("%Y%m%d-%H%M%S-%f")
    for relative, data in assets.items():
        destination = DESTINATION / relative
        destination.parent.mkdir(parents=True, exist_ok=True)
        if destination.exists():
            previous = backup / relative
            previous.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(destination, previous)
        with tempfile.NamedTemporaryFile(dir=destination.parent, delete=False) as temporary:
            temporary.write(data)
            pending = Path(temporary.name)
        try:
            os.replace(pending, destination)
        finally:
            pending.unlink(missing_ok=True)
    for relative, data in assets.items():
        installed = (DESTINATION / relative).read_bytes()
        if hashlib.sha256(installed).digest() != hashlib.sha256(data).digest():
            raise RuntimeError(f"deployed hash mismatch: {relative}")
    print(f"Installed {len(assets) - 1} textures and wheel layout; all SHA-256 hashes match.", flush=True)
    print(f"Previous textures: {backup}", flush=True)


if __name__ == "__main__":
    main()
