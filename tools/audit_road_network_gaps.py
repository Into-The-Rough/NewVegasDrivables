#!/usr/bin/env python3
"""Locate nearby disconnected road sections for inspection, without adding graph edges."""
import argparse
import hashlib
import json
from pathlib import Path

import numpy as np
from scipy.spatial import cKDTree

ROOT = Path(__file__).resolve().parents[1]


def audit(path, minimum=100, radius=256):
    with np.load(path) as data:
        points, labels = data["points"], data["labels"]
        sizes = np.bincount(labels)
        boundary = np.flatnonzero((np.diff(data["indptr"]) < 4) & (sizes[labels] >= minimum))
    pairs = cKDTree(points[boundary]).query_pairs(radius, output_type="ndarray")
    pairs = boundary[pairs]
    pairs = pairs[labels[pairs[:, 0]] != labels[pairs[:, 1]]]
    delta = points[pairs[:, 1]] - points[pairs[:, 0]]
    planar = np.linalg.norm(delta[:, :2], axis=1)
    pairs = pairs[(planar > 0) & (np.abs(delta[:, 2]) <= planar*.45)]
    closest = {}
    for i, j in pairs:
        key = tuple(sorted((int(labels[i]), int(labels[j]))))
        distance = float(np.linalg.norm(points[i]-points[j]))
        if key not in closest or distance < closest[key][0]:
            closest[key] = (distance, int(i), int(j))
    return dict(nodes=len(points), substantial_sections=int((sizes >= minimum).sum()),
                graph_sha256=hashlib.sha256(path.read_bytes()).hexdigest(),
                candidates=[dict(length_units=round(distance, 2),
                                 points=np.round(points[[i, j]], 2).tolist(),
                                 sections=[int(labels[i]), int(labels[j])])
                            for distance, i, j in sorted(closest.values())])


def run(source, cache, output):
    evidence = json.loads(source.read_text())
    results = {}
    for world in evidence["worlds"]:
        path = cache / (world["id"].replace(":", "-") + ".npz")
        result = audit(path)
        if result["nodes"] != world["nodes"]:
            raise ValueError(f"Cached graph does not match the report: {world['id']}")
        results[world["id"]] = result
    output.write_text(json.dumps(dict(source_sha256=hashlib.sha256(source.read_bytes()).hexdigest(),
                                     status="inspection candidates only; no ground or collision checks; no graph edges added",
                                     minimum_section_nodes=100, radius_units=256, max_slope=.45,
                                     worlds=results), indent=2) + "\n")
    print(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=ROOT / "docs/evidence/road-network-20261016.json")
    parser.add_argument("--cache", type=Path, default=Path("/tmp/drivables-road-network"))
    parser.add_argument("--output", type=Path, default=ROOT / "docs/evidence/road-network-gaps-20261016.json")
    args = parser.parse_args()
    run(args.source, args.cache, args.output)
