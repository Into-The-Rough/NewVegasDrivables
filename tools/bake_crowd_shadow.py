#!/usr/bin/env python3
#the soft blob under every spectator: python3 tools/bake_crowd_shadow.py
import json
from pathlib import Path

import numpy as np

import bake_ghoul_sprites as sprites
import author_ghoul_sprite_batch as batch

ROOT = Path(__file__).resolve().parents[1]
SIZE = 64
DARKNESS = 0.55
QUADS = 3000
TEXTURE = ROOT / "mod/textures/drivables/crowd/crowd_shadow.dds"
NORMAL = ROOT / "mod/textures/drivables/crowd/crowd_shadow_n.dds"
MESH = ROOT / "mod/meshes/drivables/crowd/crowd_shadow.nif"
LAYOUT = ROOT / "tools/crowd_shadow_layout.json"


def main():
    c = (np.arange(SIZE) + 0.5) / SIZE * 2 - 1
    r2 = c[None, :] ** 2 + c[:, None] ** 2
    alpha = (DARKNESS * np.clip(1 - r2, 0, 1) ** 2).astype(np.float32)
    rgb = np.zeros((SIZE, SIZE, 3), np.float32)
    flat = np.zeros((SIZE, SIZE, 4), np.float32)
    flat[..., 2] = 1.0
    sprites.write_dds(TEXTURE, [np.clip(np.rint(np.dstack([v, a]) * 255), 0, 255).astype(np.uint8)
                                for v, a in sprites.mip_chain(rgb, alpha, False)])
    sprites.write_dds(NORMAL, [np.clip(np.rint(np.dstack([0.5 * v[..., :3] + 0.5, v[..., 3:]]) * 255), 0, 255).astype(np.uint8)
                               for v, _ in sprites.mip_chain(flat, np.ones((SIZE, SIZE), np.float32), True)])
    LAYOUT.write_text(json.dumps({"cell_width_px": SIZE, "cell_height_px": SIZE, "atlas_width": SIZE, "atlas_height": SIZE}) + "\n")
    batch.main(["--output", str(MESH), "--layout", str(LAYOUT), "--quads", str(QUADS),
                "--diffuse", "textures\\drivables\\crowd\\crowd_shadow.dds",
                "--normal", "textures\\drivables\\crowd\\crowd_shadow_n.dds",
                "--root-name", "DrvCrowdShadow", "--shape-name", "CrowdShadow", "--blend"])
    print(MESH.name, MESH.stat().st_size, TEXTURE.name, sprites.check_dds(TEXTURE, SIZE))


if __name__ == "__main__":
    main()
