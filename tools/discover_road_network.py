#!/usr/bin/env python3
"""Offline road-surface experiment. Never writes game content or starts the game."""
import argparse
import hashlib
import json
import pickle
import time
from collections import Counter, defaultdict
from pathlib import Path

import numpy as np

from road_network.geometry import deduplicate, placed, raster, surface_triangles
from road_network.network import connect, example, recording_check, route_length
from road_network.sources import Assets, read_profile


ROOT = Path(__file__).resolve().parents[1]


def run(args):
    started = time.time()
    args.cache.mkdir(parents=True, exist_ok=True)
    cached = args.cache / "profile.pickle"
    if args.reuse_profile and cached.exists():
        with cached.open("rb") as stream:
            db = pickle.load(stream)
        for source in db["inputs"]:
            if hashlib.sha256(Path(source["path"]).read_bytes()).hexdigest() != source["sha256"]:
                raise ValueError(f"Changed plugin: {source['name']}; rescan without --reuse-profile")
        current = hashlib.sha256((args.profile / "plugins.txt").read_bytes() + (args.profile / "modlist.txt").read_bytes()).hexdigest()
        if current != db["profile_hash"]:
            raise ValueError("Profile changed; rescan without --reuse-profile")
        assets = Assets(args.data, args.profile)
        assets.index_archives([v["name"] for v in db["inputs"]], args.profile)
    else:
        db, assets = read_profile(args.data, args.profile, args.espfmt, args.cache)
        db["profile_hash"] = hashlib.sha256((args.profile / "plugins.txt").read_bytes() + (args.profile / "modlist.txt").read_bytes()).hexdigest()
        with cached.open("wb") as stream:
            pickle.dump(db, stream)
    models = defaultdict(list)
    for key, ref in db["refs"].items():
        base = db["bases"].get(ref["base"])
        if base and not base["flags"] & 0x20:
            models[base["model"]].append((key, ref))
    terms = [t.strip().lower() for t in args.surface_terms.split(",") if t.strip()]
    world_parts = defaultdict(list)
    counters = defaultdict(Counter)
    model_evidence, skipped, failures = [], [], []
    for index, (model, placements) in enumerate(sorted(models.items())):
        count = 0
        blob, origin, error = assets.mesh(model)
        if error:
            failures.append(dict(model=model, reason=error, placements=len(placements)))
            continue
        #NIF string tables include texture paths; inspect every placed model, even renamed road records.
        if not any(term.encode() in blob.lower() for term in terms):
            skipped.append(model)
            assets.cache.clear()
            continue
        try:
            digest = hashlib.sha256(blob).hexdigest()
            mesh_cache = args.cache / f"mesh-v2-{digest}-{hashlib.sha256(','.join(terms).encode()).hexdigest()[:8]}.npz"
            if mesh_cache.exists():
                content = np.load(mesh_cache)
                triangles, textures = content["triangles"], content["textures"].tolist()
            else:
                triangles, textures = surface_triangles(blob, terms)
                np.savez_compressed(mesh_cache, triangles=triangles, textures=textures)
            if not len(triangles):
                skipped.append(model)
                assets.cache.clear()
                continue
            count = 0
            for key, ref in placements:
                world = ref["world"]
                counters[world]["recognised"] += 1
                if ref["flags"] & (0x20 | 0x800) or ref["conditional"] or db["worlds"].get(world, {}).get("flags", 0) & 0x20:
                    counters[world]["excluded"] += 1
                    continue
                samples = raster(placed(triangles, ref["pose"], ref["scale"]), args.spacing)
                if samples:
                    world_parts[world].append(np.asarray(samples))
                    counters[world]["sampled"] += 1
                    count += 1
            model_evidence.append(dict(model=model, source=origin, sha256=digest, textures=textures,
                                       triangles=len(triangles), placements=count))
        except Exception as exc:
            failures.append(dict(model=model, reason=str(exc), placements=len(placements)))
        assets.cache.clear()
        if index % 50 == 0 or count:
            print(f"models {index+1}/{len(models)}: {model}", flush=True)
    worlds = []
    for key, parts in sorted(world_parts.items()):
        points = deduplicate(np.concatenate(parts), args.spacing)
        graph, labels, width = connect(points, args.spacing)
        counts = np.bincount(labels)
        route = example(graph, points, labels, width)
        order = np.argsort(-counts)
        #display sampling is separate from the full-resolution graph.
        shown = np.arange(0, len(points), max(1, len(points)//30000))
        main = db["worlds"].get(key, {})
        result = dict(id=key, name=main.get("name") or main.get("edid") or key, edid=main.get("edid"),
                      **counters[key], nodes=len(points), components=len(counts),
                      substantial_components=int((counts >= 100).sum()), largest_nodes=int(counts.max()),
                      largest_share=round(100*counts.max()/len(points), 1),
                      component_sizes=[int(counts[i]) for i in order[:10]],
                      route_units=round(route_length(points[route])),
                      route=np.round(points[route], 1).tolist(),
                      points=np.column_stack((np.round(points[shown, :2], 1), labels[shown])).tolist(),
                      recordings=[])
        if key == args.recording_world.lower().split(":")[0] + ":" + args.recording_world.split(":")[1].upper():
            result["recordings"] = [recording_check(p, points, labels, graph, width)
                                    for p in sorted(args.recordings.glob("*.raw.txt"))]
        worlds.append(result)
        np.savez_compressed(args.cache / (key.replace(":", "-") + ".npz"), points=points, labels=labels,
                            width=width, route=route, indptr=graph.indptr, indices=graph.indices, weights=graph.data)
        print(f"{result['edid']}: {len(points)} surface nodes, {len(counts)} components, example {result['route_units']} units", flush=True)
    report = dict(status="offline prototype; no traffic deployed", spacing=args.spacing,
                  generated=time.strftime("%Y-%m-%d %H:%M:%S"), elapsed_seconds=round(time.time()-started, 1),
                  profile=str(args.profile), profile_hash=db["profile_hash"], inputs=db["inputs"],
                  surface_terms=terms, model_count=len(models), matched_models=len(model_evidence),
                  unclassified_models=len(skipped), unresolved_assets=failures, meshes=model_evidence,
                  archive_conflicts=assets.conflicts, worlds=sorted(worlds, key=lambda w:-w["nodes"]),
                  unresolved_records=db["unresolved_records"],
                  worlds_without_recognised_surface=[dict(id=k, **v) for k, v in db["worlds"].items() if k not in world_parts])
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, separators=(",", ":")), encoding="utf-8")
    print(f"wrote {args.output}", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--data", type=Path, default=Path("/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data"))
    parser.add_argument("--profile", type=Path, default=Path("/mnt/d/Modding/VNV/profiles/Viva New Vegas Extended"))
    parser.add_argument("--espfmt", type=Path, default=ROOT.parent / "esp-mcp-server")
    parser.add_argument("--cache", type=Path, default=Path("/tmp/drivables-road-network"))
    parser.add_argument("--reuse-profile", action="store_true")
    parser.add_argument("--spacing", type=float, default=64)
    parser.add_argument("--surface-terms", default="road,street,highway")
    parser.add_argument("--recordings", type=Path, default=ROOT / "docs/evidence/journeys")
    parser.add_argument("--recording-world", default="FalloutNV.esm:0DA726")
    parser.add_argument("--output", type=Path, default=ROOT / "docs/evidence/road-network-20261016.json")
    arguments = parser.parse_args()
    if not 16 <= arguments.spacing <= 128:
        parser.error("spacing must be between 16 and 128 game units")
    run(arguments)
