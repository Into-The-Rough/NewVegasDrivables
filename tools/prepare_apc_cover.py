"""Read the shipped parked APC silhouette without changing its assets."""
import json
import time
from pathlib import Path

if not hasattr(time, 'clock'):
    time.clock = time.perf_counter
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
data = N.Data()
with (ROOT / 'mod/meshes/drivables/marine-apc/marine_apc_hulk.nif').open('rb') as stream:
    data.read(stream)
root = data.roots[0]
parts = []
for shape in root.tree():
    if not isinstance(shape, N.NiTriBasedGeom) or shape.flags & 1:
        continue
    transform = shape.get_transform(root)
    parts.append(dict(name=shape.name.decode(), vertices=[(v * transform).as_list() for v in shape.data.vertices],
        triangles=list(shape.data.get_triangles()), uv=[(uv.u, 1 - uv.v) for uv in shape.data.uv_sets[0]]))
work = ROOT / 'build/apc-cover'
work.mkdir(parents=True, exist_ok=True)
(work / 'apc.json').write_text(json.dumps(parts))
