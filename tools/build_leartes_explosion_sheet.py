#!/usr/bin/env python3
"""Re-tile the Leartes explosion sheet into a square grid the engine can play.

The decoded source is stored blue-for-red (Unreal keeps BGRA), its 50 portrait frames
carry the fireball low in the frame, and the engine picks cells from a square grid. Every
frame is cropped to the shared content box, squared, and laid into an 8x8 grid.
"""

import sys
from pathlib import Path

import numpy as np
from PIL import Image

source, output, cell, columns, rows = Path(sys.argv[1]), Path(sys.argv[2]), int(sys.argv[3]), 10, 5
grid = int(sys.argv[4]) if len(sys.argv) > 4 else 8
sheet = Image.open(source).convert("RGBA")
r, g, b, a = sheet.split()
sheet = Image.merge("RGBA", (b, g, r, a))
width, height = sheet.size[0] // columns, sheet.size[1] // rows
frames = [sheet.crop((c * width, y * height, (c + 1) * width, (y + 1) * height)) for y in range(rows) for c in range(columns)]
alpha = np.stack([np.array(f.split()[3]) for f in frames]).max(axis=0) > 24
ys, xs = np.where(alpha)
x0, x1, y0, y1 = xs.min(), xs.max() + 1, ys.min(), ys.max() + 1
side = max(x1 - x0, y1 - y0)
cx, cy = (x0 + x1) // 2, (y0 + y1) // 2
box = (cx - side // 2, cy - side // 2, cx - side // 2 + side, cy - side // 2 + side)
#a smaller grid keeps the whole burn by sampling frames evenly across the sequence
keep = [frames[round(i * (len(frames) - 1) / (grid * grid - 1))] for i in range(grid * grid)]
atlas = Image.new("RGBA", (cell * grid, cell * grid), (0, 0, 0, 0))
for index, frame in enumerate(keep):
	squared = Image.new("RGBA", (side, side), (0, 0, 0, 0))
	squared.paste(frame, (-box[0], -box[1]))
	atlas.paste(squared.resize((cell, cell), Image.LANCZOS), ((index % grid) * cell, (index // grid) * cell))
atlas.save(output)
print(f"{output}: content box {box} of {width}x{height}, {len(keep)} of {len(frames)} frames at {cell} px")
