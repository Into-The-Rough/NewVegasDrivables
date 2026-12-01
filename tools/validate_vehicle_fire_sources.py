#!/usr/bin/env python3
"""Check fleet meshes against the native 0xBA8320 surface-emitter contract."""

import argparse
import hashlib
import json
from pathlib import Path

from build_vehicle_onebody import NifFormat as N, ROOT, SPECS, load


def walk(node):
    if node is None:
        return
    yield node
    if isinstance(node, N.NiNode):
        for child in node.children:
            yield from walk(child)


def native_sources(node):
    if isinstance(node, N.NiTriBasedGeom):
        if any(isinstance(prop, N.BSShaderLightingProperty) for prop in node.properties):
            yield node
    elif isinstance(node, N.NiNode) and not node.name.startswith(b"Bip"):
        for child in node.children:
            yield from native_sources(child)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--deployed", type=Path, help="also verify meshes in the installed mod")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    records = []
    for name in sorted(set(SPECS) | {"highwayman"}):
        relative = Path("meshes/drivables") / name / (name + "_onebody.nif")
        path = ROOT / "mod" / relative
        scene = load(path).roots[0]
        body = next((node for node in walk(scene) if node.name == b"Body"), None)
        assert body is not None, f"{name}: missing Body branch"
        initial = list(native_sources(scene))
        bound = list(native_sources(body))
        assert bound, f"{name}: Body has no native particle sources"
        for geometry in bound:
            assert geometry.data and geometry.data.num_vertices, f"{name}: empty emitting geometry {geometry.name!r}"
        data = path.read_bytes()
        if args.deployed:
            assert (args.deployed / relative).read_bytes() == data, f"{name}: installed mesh differs"
        records.append(dict(vehicle=name, root_sources=len(initial), body_sources=len(bound),
                            root_geometry=[node.name.decode("utf-8", errors="replace") for node in initial],
                            skinned_sources=sum(bool(node.skin_instance) for node in bound),
                            sha256=hashlib.sha256(data).hexdigest(),
                            geometry=[node.name.decode("utf-8", errors="replace") for node in bound]))
        print(f"PASS {name}: root {len(initial)}, Body {len(bound)} native surface sources", flush=True)
    if args.output:
        args.output.write_text(json.dumps(records, indent=2) + "\n")
    print(f"PASS {len(records)} fleet meshes; native collector modeled from IDA, no game execution")


if __name__ == "__main__":
    main()
