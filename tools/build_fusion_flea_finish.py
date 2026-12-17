"""Paint, upholstery, glass fittings and dial artwork for the restored Flea."""

import math
from pathlib import Path

import numpy as np
from hoverbike_display_art import save_dds
from PIL import Image, ImageDraw, ImageFont
from scipy.ndimage import gaussian_filter

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "mod/textures/drivables/fusion_flea"
TILES = [
    "turquoise",
    "chrome",
    "saddle",
    "rubber",
    "lens",
    "amber",
    "red",
    "cream",
    "well",
    "dash",
    "seat_edge",
    "steel",
    "speed",
    "rpm",
    "coolant",
    "badge",
]


def noise(size, seed):
    rng = np.random.default_rng(seed)
    base = rng.normal(size=(size, size))
    layers = []
    for sigma in (18, 4, 1.3):
        layer = gaussian_filter(base, sigma, mode="wrap")
        layers.append(layer / max(layer.std(), 1e-8))
    return *layers, base


def normmap(height, gloss):
    dy, dx = np.gradient(height)
    xyz = np.stack((-dx, -dy, np.ones_like(height)), axis=2)
    xyz /= np.linalg.norm(xyz, axis=2, keepdims=True)
    return Image.fromarray(np.uint8(np.clip(np.dstack((127.5 + 127.5 * xyz, gloss)), 0, 255)))


def hull(size=1024):
    n, m, grit, grain = noise(size, 194)
    v, u = (np.indices((size, size)) + 0.5) / size
    side = np.minimum(v, 1 - v)
    lower = np.clip((side - 0.22) * 4, 0, 1)
    stripe = 0.185 + 0.048 * np.sin(np.pi * (u * 0.97 + 0.08)) ** 2 - 0.013 * np.cos(u * math.tau)
    stripe_width = 0.002 + 0.0028 * np.sin(np.pi * u) ** 2
    width = np.clip((stripe_width - abs(side - stripe)) * size, 0, 1)
    width *= np.clip((u - 0.06) * 50, 0, 1) * np.clip((0.96 - u) * 50, 0, 1)
    color = np.empty((size, size, 3))
    color[:] = [86, 145, 146]
    color += (n * 3.4 + m * 2.9 + grit * 1.6 + grain * 1.6)[:, :, None]
    color += (1 - lower)[:, :, None] * [8, 9, 6]
    color = (
        color * (1 - width[:, :, None]) + (np.array([225, 206, 156]) + m[:, :, None] * 5) * width[:, :, None]
    )
    dust = np.clip(lower * 0.47 + n * 0.06, 0, 0.55)
    color = color * (1 - dust[:, :, None]) + np.array([125, 103, 75]) * dust[:, :, None]
    chip = n * 0.8 + m * 0.55 + grit * 0.34 + grain * 0.11 + lower * 0.55 + np.clip((u - 0.87) * 5, 0, 0.6)
    exposed = np.clip((chip - 2.62) * 5, 0, 1)
    edge = np.clip((chip - 2.52) * 6, 0, 1)
    color = color * (1 - edge[:, :, None]) + np.array([153, 145, 118]) * edge[:, :, None]
    color = (
        color * (1 - exposed[:, :, None]) + (np.array([81, 61, 46]) + m[:, :, None] * 7) * exposed[:, :, None]
    )
    gloss = np.clip(138 - dust * 90 - edge * 76 + m * 7, 15, 191)
    save_dds(Image.fromarray(np.uint8(np.clip(color, 0, 255))), OUT / "enamel.dds")
    save_dds(normmap(grit * 0.065 + grain * 0.027 - exposed * 0.67, gloss), OUT / "enamel_n.dds")


def gauge(name, size):
    image = Image.new("RGB", (size, size), (31, 38, 38))
    draw = ImageDraw.Draw(image)
    mid, radius = size / 2, size * 0.424
    ink = (218, 212, 184)
    numeral = ImageFont.truetype("LiberationSansNarrow-Bold.ttf", round(size * 0.113))
    legend = ImageFont.truetype("LiberationSansNarrow-Bold.ttf", round(size * 0.099))
    if name == "speed":
        title, divisions = "MPH", 24
        marks = [(n / 120, str(n)) for n in range(0, 121, 20)]
    elif name == "rpm":
        title, divisions = "RPM ×1000", 18
        marks = [(n / 9, str(n)) for n in (0, 3, 6, 9)]
    else:
        title, divisions = "COOLANT", 8
        marks = [(0, "E"), (0.5, "½"), (1, "F")]

    def point(fraction, length):
        angle = math.radians(-135 + 270 * fraction)
        return mid + length * math.sin(angle), mid - length * math.cos(angle)

    major = {round(fraction * divisions) for fraction, _ in marks}
    for i in range(divisions + 1):
        fraction = i / divisions
        colour = (236, 118, 83) if name == "rpm" and fraction >= 0.5 else ink
        draw.line((point(fraction, radius * (0.80 if i in major else 0.88)),
                   point(fraction, radius)), fill=colour, width=5 if i in major else 3)
    for fraction, label in marks:
        draw.text(point(fraction, radius * 0.59), label, font=numeral, anchor="mm", fill=ink)
    draw.text((mid, mid + radius * (0.20 if name == "speed" else -0.21)), title, font=legend, anchor="mm", fill=ink)
    draw.ellipse((mid - 6, mid - 6, mid + 6, mid + 6), fill=(150, 136, 106))
    return image


def trim(tile_size=256):
    colors = [
        (90, 146, 146),
        (161, 153, 132),
        (149, 93, 57),
        (48, 44, 37),
        (210, 198, 166),
        (221, 143, 51),
        (148, 51, 41),
        (206, 189, 150),
        (53, 55, 48),
        (78, 79, 69),
        (103, 63, 41),
        (100, 101, 91),
        (216, 201, 158),
        (214, 200, 160),
        (216, 201, 159),
        (78, 86, 78),
    ]
    atlas = Image.new("RGB", (tile_size * 4, tile_size * 4))
    normals = Image.new("RGBA", atlas.size)
    for index, (name, base) in enumerate(zip(TILES, colors)):
        n, m, g, grain = noise(tile_size, 31 + index)
        y, x = np.indices((tile_size, tile_size))
        relief = 0.05 * g
        pattern = n * 4 + m * 3 + g * 2 + grain * 1.5
        gloss = 80
        if name in ("chrome", "steel"):
            pattern += np.sin(y * 0.7) * 2 + gaussian_filter(grain, (0.45, 12)) * 16
            patina = np.clip((n + g * 0.3 - 1.1) * 0.8, 0, 1)
            pattern -= patina * 28
            gloss = 191 if name == "chrome" else 111
        if name in ("saddle", "seat_edge"):
            grain_pattern = np.abs(g) * 2.4 + grain * 3
            relief += grain_pattern * 0.07
            pattern += grain_pattern
            gloss = 87
        if name in ("lens", "amber", "red"):
            ribs = np.cos(x * 2 * math.pi / 13) * 0.75 + np.cos(y * 2 * math.pi / 37) * 0.35
            relief += ribs * 0.9
            pattern += ribs * 21
            gloss = 199
        if name == "dash":
            gloss = 32
        if name == "rubber":
            gloss = 28
        if name == "well":
            gloss = 37
        colour = np.uint8(np.clip(np.array(base) + pattern[:, :, None], 0, 255))
        im = Image.fromarray(colour)
        if name in ("speed", "rpm", "coolant"):
            im = gauge(name, tile_size)
            relief = np.zeros_like(g)
            gloss = 0
        if name == "badge":
            d = ImageDraw.Draw(im)
            d.rounded_rectangle(
                (14, 68, tile_size - 14, tile_size - 68),
                radius=16,
                fill=(46, 66, 61),
                outline=(206, 195, 157),
                width=5,
            )
            f = ImageFont.truetype("DejaVuSerif.ttf", 78)
            d.text((tile_size / 2, tile_size / 2 - 3), "Flea", anchor="mm", fill=(227, 213, 173), font=f)
        pos = (index % 4 * tile_size, index // 4 * tile_size)
        atlas.paste(im, pos)
        normals.paste(normmap(relief, np.full((tile_size, tile_size), gloss)), pos)
    save_dds(atlas, OUT / "fittings.dds")
    save_dds(normals, OUT / "fittings_n.dds")


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    hull()
    trim()


if __name__ == "__main__":
    main()
