#!/usr/bin/env python3

import argparse
import base64
from pathlib import Path
import subprocess
import tempfile

from PIL import Image

from import_command_wheel_icons import ICONS, ROOT, TEXCONV, fit_pair, validate_texture, windows_path


SOURCE = ROOT / "assets/source/generated-horse-icons"
OUTPUT = ROOT / "assets/work/command-wheel-icons/generated"
NAMES = ("ride", "active", "wait", "untether", "saddlebags", "stimpak")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--install", action="store_true",
                        help="also copy the prepared textures into the repository mod folder")
    args = parser.parse_args()
    pngs = OUTPUT / "png"
    pngs.mkdir(parents=True, exist_ok=True)
    for name in NAMES:
        with Image.open(SOURCE / f"{name}.png") as source:
            if source.mode != "RGBA" or source.getchannel("A").getextrema() != (0, 255):
                raise ValueError(f"expected transparent generated artwork: {name}")
            #the hud supplies the colour; retain generated coverage when packing the mask
            mask = Image.new("RGBA", source.size, (255, 255, 255, 0))
            mask.putalpha(source.getchannel("A"))
            fitted = fit_pair(mask, mask, name)[1]
            fitted.save(pngs / f"{name}.png")
    with tempfile.TemporaryDirectory() as directory:
        temporary = Path(directory)
        subprocess.run([
            str(TEXCONV), "-nologo", "-y", "-dx9", "-w", "512", "-h", "512",
            "-m", "1", "-f", "BC3_UNORM", "-sepalpha", "-if", "FANT",
            "-o", windows_path(temporary),
            *[windows_path(pngs / f"{name}.png") for name in NAMES],
        ], check=True)
        for name in NAMES:
            validate_texture(temporary / f"{name}.dds")
        textures = OUTPUT / "horsewheel"
        textures.mkdir(parents=True, exist_ok=True)
        for name in NAMES:
            for state in ("off", "on"):
                filename = f"{name}_{state}.dds"
                data = (temporary / f"{name}.dds").read_bytes()
                (textures / filename).write_bytes(data)
                if args.install and not any(wheel == "horsewheel" and name == imported
                                            for wheel, imported, _, _ in ICONS):
                    destination = ROOT / "mod/textures/interface/drivables/horsewheel"
                    destination.mkdir(parents=True, exist_ok=True)
                    (destination / filename).write_bytes(data)
    cards = []
    for name in NAMES:
        data = base64.b64encode((pngs / f"{name}.png").read_bytes()).decode("ascii")
        mask = f"mask-image:url(data:image/png;base64,{data})"
        cards.append(f'<article><h2>{name.title()}</h2><div class="art large" style="{mask}"></div>'
                     f'<div class="art actual" style="{mask}"></div><small>112-pixel wheel tile</small></article>')
    (OUTPUT / "preview.html").write_text("""<!doctype html>
<html lang="en"><meta charset="utf-8"><title>Horse wheel icons</title>
<style>
body { margin: 24px; background: #202226; color: #eee; font: 16px sans-serif; }
main { display: grid; grid-template-columns: repeat(auto-fit, minmax(280px, 1fr)); gap: 20px; }
article { background: #292c31; padding: 16px; } h2 { font-size: 18px; margin: 0; }
.art { background: #efb04f; mask-size: contain; mask-repeat: no-repeat; }
.large { width: 256px; height: 256px; } .actual { width: 112px; height: 112px; }
small { color: #bbb; } a { color: #efb04f; }
</style>
<h1>New horse command icons</h1>
<p>Six matching icons with transparent backgrounds. Each appears enlarged and at its wheel tile size.</p>
<p><a href="wheel.html">View the updated wheel</a></p>
<main>""" + "\n".join(cards) + "</main></html>\n", encoding="utf-8")
    print(f"Prepared six icons and twelve DDS states: {OUTPUT}")


if __name__ == "__main__":
    main()
