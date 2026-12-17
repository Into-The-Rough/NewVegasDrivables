"""Probe the windscreen headers, footwell and loader cab corner on the serialized driving models."""
import argparse
from pathlib import Path

import numpy as np

from CabinRepairAssets import hit, load, opaque_triangles, points


MESHES = Path(__file__).resolve().parents[1] / "mod/meshes/drivables"
STATIONS = {
    "desoto": {
        "eye": (14.38, 32.62, 100.70),
        "lining": [(41.9, 38.8, 111), (44.8, 15.7, 111.1), (81.4, 71.6, 24.1)],
        "windows": {"DeSotoGlass_Front": [(42.85, 43.22, 106.85), (47.66, 20.75, 107.89)]},
    },
    "highwayman": {
        "eye": (14.38, 37.62, 96.20),
        "lining": [(42.2, 35.5, 117.3), (43.3, 9.9, 117.7),
                   (63.4, 57.9, 64.4), (63.8, 56.2, 66.1)],
        "windows": {"HighwaymanGlassFront": [(49.58, 50.73, 103.81), (55.31, 23.02, 105.05)]},
    },
    "bucket_loader": {
        "eye": (124.09, -88, 228.42),
        "lining": [(143.6, -142.4, 238.8), (144.1, -141.5, 268.1)],
        "windows": {"BucketLoaderGlassFront": [(144.4, -115.56, 245.14)],
                    "BucketLoaderGlassSide": [(99.0, -145.7, 272.45)]},
    },
}


def check(meshes, vehicle, station):
    data = load(meshes / vehicle / f"{vehicle}_onebody.nif")
    solid = opaque_triangles(data)
    root = data.roots[0]
    for offset in ((0, 0, 0), (0, 2, 1), (-2, -2, -1)):
        eye = np.add(station["eye"], offset)
        for target in station["lining"]:
            ray = target - eye
            ray /= np.linalg.norm(ray)
            #start inside the last stretch of the sightline so the steering wheel cannot hide a hole
            depth = hit(target - 18 * ray, ray, solid, front_only=True)
            assert depth is not None and depth <= 19, (vehicle, "lining", target, offset, depth)
        for panel, targets in station["windows"].items():
            glass = root.find(block_name=panel.encode())
            triangles = points(glass, root)[np.array(glass.data.get_triangles())]
            for target in targets:
                ray = target - eye
                ray /= np.linalg.norm(ray)
                pane = hit(eye, ray, triangles)
                trim = hit(eye, ray, solid, front_only=True)
                assert pane is not None and (trim is None or pane < trim), (vehicle, panel, target, offset)
    print(f"PASS {vehicle}: cabin-facing lining and clear glazing from three eye positions", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--meshes", type=Path, default=MESHES)
    parser.add_argument("--only", choices=STATIONS)
    args = parser.parse_args()
    for name, station in STATIONS.items():
        if args.only is None or args.only == name:
            check(args.meshes, name, station)
