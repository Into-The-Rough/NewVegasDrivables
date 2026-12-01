"""generate the holo dashboard art (uncompressed A8R8G8B8 dds).

holo_frame: dark translucent bar housing with a thin cyan outline and tick marks
holo_fill:  horizontal energy gradient, deep blue -> cyan -> white hot
holo_glow:  radial cyan bloom for the boost cap
"""
import math
import struct
import sys


def write_dds(path, w, h, pixels):
    #DDSD_CAPS|HEIGHT|WIDTH|PITCH|PIXELFORMAT, DDPF_ALPHAPIXELS|DDPF_RGB
    header = struct.pack("<4s7I44x8II16x", b"DDS ", 124, 0x0000100F, h, w,
        w * 4, 0, 0, 32, 0x41, 0, 32, 0x00FF0000, 0x0000FF00, 0x000000FF,
        0xFF000000, 0x1000)
    data = bytearray()
    for r, g, b, a in pixels:
        data += bytes((b, g, r, a))
    with open(path, "wb") as f:
        f.write(header + data)
    print(path, w, "x", h)


def frame(path, w=340, h=26):
    px = []
    for y in range(h):
        for x in range(w):
            edge = x == 0 or x == w - 1 or y == 0 or y == h - 1
            corner = (min(x, w - 1 - x) + min(y, h - 1 - y)) < 3
            if corner and not (min(x, w - 1 - x) + min(y, h - 1 - y)) >= 2:
                px.append((0, 0, 0, 0))
            elif edge or (min(x, w - 1 - x) + min(y, h - 1 - y)) == 3:
                px.append((90, 210, 255, 215))
            else:
                a = 150
                tick = (x - 6) % 41 == 0 and 6 <= x <= w - 8 and 4 < y < h - 4
                if tick:
                    px.append((70, 160, 200, 120))
                elif y <= 2:
                    px.append((40, 70, 95, a))
                else:
                    px.append((8, 14, 22, a))
    write_dds(path, w, h, px)


def fill(path, w=328, h=16):
    px = []
    for y in range(h):
        for x in range(w):
            t = x / (w - 1)
            if t < 0.55:
                u = t / 0.55
                r = int(0 + 20 * u); g = int(90 + 100 * u); b = int(170 + 75 * u)
            else:
                u = (t - 0.55) / 0.45
                r = int(20 + 200 * u); g = int(190 + 60 * u); b = 245
            ey = min(y, h - 1 - y)
            a = 235 if ey >= 2 else (170 if ey == 1 else 90)
            glint = 1.25 if 2 <= y <= 4 else 1.0
            px.append((min(255, int(r * glint)), min(255, int(g * glint)),
                min(255, int(b * glint)), a))
    write_dds(path, w, h, px)


def glow(path, s=34):
    px = []
    c = (s - 1) / 2.0
    for y in range(s):
        for x in range(s):
            d = math.hypot(x - c, y - c) / c
            v = max(0.0, 1.0 - d)
            a = int(255 * v * v)
            px.append((int(120 + 135 * v), int(220 + 35 * v), 255, a))
    write_dds(path, s, s, px)


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "mod/textures/drivables/interface/dashboard"
    frame(out + "/holo_frame.dds")
    fill(out + "/holo_fill.dds")
    glow(out + "/holo_glow.dds")


FONT = {
    "A": ["010", "101", "111", "101", "101"],
    "L": ["100", "100", "100", "100", "111"],
    "T": ["111", "010", "010", "010", "010"],
    "S": ["011", "100", "010", "001", "110"],
    "P": ["110", "101", "110", "100", "100"],
    "D": ["110", "101", "101", "101", "110"],
    "H": ["101", "101", "111", "101", "101"],
    "G": ["011", "100", "101", "101", "011"],
    "M": ["101", "111", "111", "101", "101"],
}


def blit_text(grid, w, text, ox, oy, scale, colour):
    x = ox
    for ch in text:
        rows = FONT[ch]
        for ry, row in enumerate(rows):
            for rx, bit in enumerate(row):
                if bit != "1":
                    continue
                for sy in range(scale):
                    for sx in range(scale):
                        px = x + rx * scale + sx
                        py = oy + ry * scale + sy
                        grid[py * w + px] = colour
        x += (3 * scale) + scale


def flight_panel(path, w=400, h=58):
    grid = [(8, 14, 22, 150)] * (w * h)
    def outline(x0, y0, x1, y1, colour):
        for x in range(x0, x1 + 1):
            grid[y0 * w + x] = colour
            grid[y1 * w + x] = colour
        for y in range(y0, y1 + 1):
            grid[y * w + x0] = colour
            grid[y * w + x1] = colour
    edge = (90, 210, 255, 215)
    dim = (60, 130, 170, 170)
    label = (120, 230, 255, 235)
    outline(0, 0, w - 1, h - 1, edge)
    for x0, x1 in ((6, 108), (116, 218), (226, 328)):
        outline(x0, 4, x1, h - 5, dim)
    outline(336, 4, 394, h - 5, dim)
    write_dds(path, w, h, grid)

flight_panel("mod/textures/drivables/interface/dashboard/holo_flight.dds")
