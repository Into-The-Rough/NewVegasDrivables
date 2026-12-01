#!/usr/bin/env python3
"""nest the flatbed's wheel shapes under their wheel nodes with wheel-local verts.

the model ships flat, shapes at root with wheel positions baked into vertex data
and empty marker nodes, so runtime wheel-node writes touch nothing and shape
scaling pivots at the car origin. nesting makes the wheel node the real parent
and the wheel centre the pivot for spin, drop and tyre sag alike.
"""
import sys
from pyffi.formats.nif import NifFormat

NIF = "mod/meshes/drivables/truck_flatbed/truck_flatbed.nif"
WHEELS = ["WheelFL", "WheelFR", "WheelRL", "WheelRR", "WheelR2L", "WheelR2R"]


def main():
    data = NifFormat.Data()
    with open(NIF, "rb") as f:
        data.read(f)
    root = data.roots[0]
    nodes = {}
    shapes = {}
    for c in root.children:
        if c is None:
            continue
        n = c.name.decode()
        if type(c).__name__ == "NiNode" and n in WHEELS:
            nodes[n] = c
        elif type(c).__name__ in ("NiTriShape", "NiTriStrips"):
            for w in WHEELS:
                if n.startswith(w + "_"):
                    shapes.setdefault(w, []).append(c)

    moved = 0
    for w in WHEELS:
        node = nodes[w]
        t = (node.translation.x, node.translation.y, node.translation.z)
        for s in shapes[w]:
            for v in s.data.vertices:
                v.x -= t[0]
                v.y -= t[1]
                v.z -= t[2]
            s.data.center.x -= t[0]
            s.data.center.y -= t[1]
            s.data.center.z -= t[2]
            kept = [c for c in root.children if c is not s]
            root.num_children = len(kept)
            root.children.update_size()
            for i, c in enumerate(kept):
                root.children[i] = c
            n = node.num_children
            node.num_children = n + 1
            node.children.update_size()
            node.children[n] = s
            moved += 1

    with open(NIF, "wb") as f:
        data.write(f)

    check = NifFormat.Data()
    with open(NIF, "rb") as f:
        check.read(f)
    for c in check.roots[0].children:
        if c is not None and type(c).__name__ == "NiNode" and c.name.decode() in WHEELS:
            kids = [k.name.decode() for k in c.children if k is not None]
            assert len(kids) == 2, kids
            import math
            tyre = [k for k in c.children if k is not None and k.name.decode().endswith("_Tire")][0]
            vs = tyre.data.vertices
            cx = sum(v.x for v in vs) / len(vs)
            cy = sum(v.y for v in vs) / len(vs)
            print(f"{c.name.decode()}: {kids}, tyre local centroid ({cx:.1f},{cy:.1f})")
    print(f"ok, {moved} shapes nested -> {NIF}")


if __name__ == "__main__":
    sys.exit(main())
