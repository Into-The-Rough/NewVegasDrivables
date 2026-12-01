"""Prove the shared visibility sphere encloses every shipped rigid ghoul pose."""
from pathlib import Path
import math
import re

from pyffi.formats.nif import NifFormat as N

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/HordeImpostors.cpp").read_text()
height = float(re.search(r"kSpriteBoundHeight\s*=\s*([\d.]+)", source)[1])
radius = float(re.search(r"kSpriteBoundRadius\s*=\s*([\d.]+)", source)[1])
identity = [[1, 0, 0], [0, 1, 0], [0, 0, 1]]
count = 0
largest = 0
for level in ("", "_lod"):
    for gait in ("run", "walk", "attack"):
        for index in range(32):
            path = root / f"mod/meshes/drivables/horde/ghoul_{gait}{level}_{index}.nif"
            data = N.Data()
            with path.open("rb") as stream:
                data.read(stream)
            shapes = [b for b in data.get_global_iterator() if isinstance(b, N.NiTriShape)]
            assert len(shapes) == 1, path
            for node in (data.roots[0], shapes[0]):
                assert node.scale == 1 and node.translation.as_list() == [0, 0, 0], path
                assert node.rotation.as_list() == identity and not node.controller, path
            geometry = shapes[0].data
            centre = geometry.center
            extent = math.sqrt(centre.x**2 + centre.y**2 + (centre.z-height)**2) + geometry.radius
            assert math.isfinite(extent) and 0 < extent < radius, (path, extent, radius)
            for vertex in geometry.vertices:
                distance = math.sqrt((vertex.x-centre.x)**2 + (vertex.y-centre.y)**2 + (vertex.z-centre.z)**2)
                assert distance <= geometry.radius + .01, (path, distance, geometry.radius)
            largest = max(largest, extent)
            count += 1
print(f"horde pose bounds: {count} poses, vertices and static transforms passed; extent {largest:.2f} < radius {radius:.2f}")
