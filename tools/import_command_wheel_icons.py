#!/usr/bin/env python3

import argparse
import base64
import io
import struct
import subprocess
import tempfile
from pathlib import Path

from PIL import Image, ImageChops, ImageFilter


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "assets/source/command-wheel-icons"
OUTPUT = ROOT / "mod/textures/interface/drivables"
PREVIEW = ROOT / "assets/work/command-wheel-icons/preview.html"
TEXCONV = Path("/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe")
BACKGROUND = 94
SIZE = 512
ART_SIZE = 384
OUTLINE_EXPANSION = {
    "drive": 2,
    "refuel": 2,
    "restore": 2,
    "pet": 2,
    "feed": 2,
    "follow": 2,
    "ride": 2,
    "wait": 2,
}
ICONS = (
    ("vehiclewheel", "repair", "dds/repair_off.dds", "dds/repair_on.dds"),
    ("vehiclewheel", "drive", "dds/drive_off.dds", "dds/drive_on.dds"),
    ("vehiclewheel", "refuel", "dds/refuel_off.dds", "dds/refuel_on.dds"),
    ("vehiclewheel", "storage", "dds/storage_off.dds", "dds/storage_on.dds"),
    ("vehiclewheel", "restore", "dds/restore_off.dds", "dds/restore_on.dds"),
    ("vehiclewheel", "menu", "dds/menu_off.dds", "dds/menu_on.dds"),
    ("horsewheel", "pet", "013.png", "012.png"),
    ("horsewheel", "feed", "dds/feed_off.dds", "dds/feed_on.dds"),
    ("horsewheel", "follow", "dds/follow_off.dds", "dds/follow_on.dds"),
    ("horsewheel", "ride", "dds/ride_off.dds", "dds/ride_on.dds"),
    ("horsewheel", "wait", "dds/wait_off.dds", "dds/wait_on.dds"),
    ("horsewheel", "saddlebags", "dds/saddle_off.dds", "dds/saddle_on.dds"),
)


def windows_path(path):
    return subprocess.check_output(["wslpath", "-w", str(path)], text=True).strip()


def transparent_artwork(path):
    with Image.open(path) as source:
        red, green, blue, _ = source.split()
        tolerance = 7 if path.suffix == ".dds" else 0
        if (ImageChops.difference(red, green).getextrema()[1] > tolerance
                or ImageChops.difference(red, blue).getextrema()[1] > tolerance):
            raise ValueError(f"expected white artwork on grey: {path}")
        #recover white coverage from the original grey matte, including antialiased edges
        alpha = source.convert("L").point(lambda value: max(0, round(
            (value - BACKGROUND) * 255 / (255 - BACKGROUND))))
        image = Image.new("RGBA", source.size, (255, 255, 255, 0))
        image.putalpha(alpha)
        return image


def validate_texture(path, mip_levels=None):
    data = path.read_bytes()
    levels = struct.unpack_from("<I", data, 28)[0] if len(data) >= 128 else 0
    if levels not in (1, 10) or (mip_levels is not None and levels != mip_levels):
        raise ValueError(f"unexpected DDS mip count: {path}")
    expected_size = 128 + sum(max(1, (SIZE >> level) // 4) ** 2 * 16
                              for level in range(levels))
    if (data[:4] != b"DDS " or data[84:88] != b"DXT5"
            or struct.unpack_from("<II", data, 12) != (512, 512)
            or len(data) != expected_size):
        raise ValueError(f"expected 512x512 DX9 DXT5 with valid mip payload: {path}")
    with Image.open(path) as image:
        if image.getchannel("A").getextrema() != (0, 255):
            raise ValueError(f"expected transparent background and opaque artwork: {path}")
        if image.getpixel((0, 0))[3] != 0:
            raise ValueError(f"background remains in the top-left corner: {path}")
        if image.convert("RGB").getextrema() != ((255, 255),) * 3:
            raise ValueError(f"expected pure white RGB for HUD tinting: {path}")
        bounds = image.getchannel("A").getbbox()
        margin = (SIZE - ART_SIZE) // 2
        if (not bounds or min(bounds[:2]) < margin
                or max(bounds[2:]) > SIZE - margin):
            raise ValueError(f"artwork exceeds the centred safe area: {path}")


def fit_pair(off, on, name):
    masks = [image.getchannel("A") for image in (off, on)]
    bounds = ImageChops.lighter(*masks).getbbox()
    if not bounds:
        raise ValueError(f"empty artwork: {name}")
    radius = OUTLINE_EXPANSION.get(name, 0)
    #both states share one crop and transform; reserve room for stroke expansion
    scale = (ART_SIZE - 2 * radius - 4) / max(
        bounds[2] - bounds[0], bounds[3] - bounds[1])
    size = (round((bounds[2] - bounds[0]) * scale),
            round((bounds[3] - bounds[1]) * scale))
    result = []
    for index, mask in enumerate(masks):
        fitted = mask.crop(bounds).resize(size, Image.Resampling.LANCZOS)
        alpha = Image.new("L", (SIZE, SIZE), 0)
        alpha.paste(fitted, ((SIZE - size[0]) // 2, (SIZE - size[1]) // 2))
        if index == 0 and radius:
            alpha = alpha.filter(ImageFilter.MaxFilter(2 * radius + 1))
        image = Image.new("RGBA", (SIZE, SIZE), (255, 255, 255, 0))
        image.putalpha(alpha)
        result.append(image)
    return result


def write_preview(output, destination):
    rows = []
    for wheel, name, off, on in ICONS:
        images = []
        for state, number in (("off", off), ("on", on)):
            filled = wheel == "horsewheel" and name in ("pet", "feed", "follow")
            displayed = "on" if filled else state
            number = on if filled else number
            with Image.open(output / wheel / f"{name}_{displayed}.dds") as image:
                png = io.BytesIO()
                image.save(png, format="PNG")
            encoded = base64.b64encode(png.getvalue()).decode("ascii")
            images.append(f'<td><img src="data:image/png;base64,{encoded}" '
                          f'alt="{name} {state}"><small>{number} → {state}</small></td>')
        rows.append(f"<tr><th>{wheel.removesuffix('wheel')} / {name}</th>"
                    + "".join(images) + "</tr>")
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_text("""<!doctype html>
<html lang="en"><meta charset="utf-8"><title>Drivables wheel icons</title>
<style>
body { background: #181818; color: #eee; font: 16px sans-serif; margin: 24px; }
table { border-collapse: collapse; } th, td { padding: 8px 18px; text-align: left; }
img { width: 112px; height: 112px; display: block; }
small { display: block; color: #bbb; padding-top: 6px; }
button { padding: 8px; } body.large img { width: 224px; height: 224px; }
</style>
<h1>Drivables wheel icons</h1>
<p>Decoded game DDS textures at 112 × 112. Pet, Feed and Follow retain filled artwork in both states.</p>
<p>Existing icons remain for commands absent from this set.</p>
<button onclick="document.body.classList.toggle('large')">Toggle 112 / 224 pixels</button>
<button onclick="document.body.style.background = document.body.style.background ? '' : '#657080'">Toggle backdrop</button>
<table><thead><tr><th>Command</th><th>Normal</th><th>Highlighted</th></tr></thead>
<tbody>""" + "\n".join(rows) + "</tbody></table></html>\n", encoding="utf-8")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", type=Path, default=SOURCE)
    parser.add_argument("--output", type=Path, default=OUTPUT)
    parser.add_argument("--preview", type=Path, default=PREVIEW)
    parser.add_argument("--texconv", type=Path, default=TEXCONV)
    args = parser.parse_args()
    sources = [args.source / number
               for _, _, off, on in ICONS for number in (off, on)]
    for path in sources:
        if path.suffix == ".dds":
            data = path.read_bytes()
            if (data[:4] != b"DDS " or data[84:88] != b"DXT1"
                    or struct.unpack_from("<I", data, 28)[0] != 1
                    or len(data) != 128 + 2000 * 2000 // 2):
                raise ValueError(f"unexpected source DDS payload: {path}")
        with Image.open(path) as image:
            if image.size != (2000, 2000) or image.mode != "RGBA":
                raise ValueError(f"unexpected source format: {path}")
            if image.getchannel("A").getextrema() != (255, 255):
                raise ValueError(f"expected the original opaque artwork: {path}")
    with tempfile.TemporaryDirectory() as directory:
        temporary = Path(directory)
        prepared = temporary / "png"
        prepared.mkdir()
        for _, name, off, on in ICONS:
            pair = fit_pair(transparent_artwork(args.source / off),
                            transparent_artwork(args.source / on), name)
            for number, image in zip((off, on), pair):
                image.save(prepared / f"{Path(number).stem}.png")
        subprocess.run([
            str(args.texconv), "-nologo", "-y", "-dx9", "-w", "512", "-h", "512",
            "-m", "0", "-f", "BC3_UNORM", "-sepalpha", "-if", "BOX",
            "-o", windows_path(temporary),
            *[windows_path(prepared / f"{path.stem}.png") for path in sources],
        ], check=True)
        for path in sources:
            validate_texture(temporary / f"{path.stem}.dds", mip_levels=10)
        for wheel, name, off, on in ICONS:
            folder = args.output / wheel
            folder.mkdir(parents=True, exist_ok=True)
            for state, number in (("off", off), ("on", on)):
                (folder / f"{name}_{state}.dds").write_bytes(
                    (temporary / f"{Path(number).stem}.dds").read_bytes())
    write_preview(args.output, args.preview)
    print(f"imported {len(sources)} transparent wheel textures; preview: {args.preview}")


if __name__ == "__main__":
    main()
