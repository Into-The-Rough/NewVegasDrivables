"""Builds our loading pinwheel from the vanilla one.

usage: make_loading_wheel.py <vanilla loading01.nif> [out.nif]
the vanilla nif is meshes\\interface\\circular loading\\loading01.nif from Fallout - Meshes.bsa
"""
import math
import sys
from pathlib import Path

from pyffi.formats.nif import NifFormat

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "mod/meshes/interface/circular loading/drivables_wheel.nif"
WHEEL = b"textures\\interface\\loading\\drivables\\loading_wheel.dds"
BLANK = b"textures\\interface\\loading\\drivables\\loading_blank.dds"
SIDES = b"textures\\interface\\loading\\drivables\\loading_wheel_sides.dds"
# the roulette ball
REMOVED = ("Pointer:0",)
# the side pieces, Plane03 maps the texture mirrored
SIDE_PIECES = ("Plane02:0", "Plane03:0")
TURNS = 2


def main(source, out):
    data = NifFormat.Data()
    with open(source, "rb") as handle:
        data.read(handle)
    shapes = {b.name.decode(): b for b in data.blocks if isinstance(b, NifFormat.NiTriStrips)}
    tile = lambda shape: next(p for p in shape.properties if isinstance(p, NifFormat.TileShaderProperty))
    tile(shapes["main_timer:0"]).file_name = WHEEL
    for name in REMOVED:
        tile(shapes[name]).file_name = BLANK
        shapes[name].scale = 0.0
    for name in SIDE_PIECES:
        tile(shapes[name]).file_name = SIDES
    spun = 0
    for block in data.blocks:
        if isinstance(block, NifFormat.NiTransformData) and block.rotation_type == 4:
            z = block.xyz_rotations[2]
            if z.num_keys == 2 and abs(z.keys[0].value) < 1e-3 and abs(z.keys[1].value + 2 * math.pi) < 1e-2:
                z.keys[1].value = -2 * math.pi * TURNS
                spun += 1
    if spun != 1:
        sys.exit(f"expected one wheel rotation track, found {spun}")
    Path(out).parent.mkdir(parents=True, exist_ok=True)
    with open(out, "wb") as handle:
        data.write(handle)
    print("wrote", out)


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else OUT)
