#!/usr/bin/env python3
"""give the flatbed per-wheel tyre bones so the rubber can sag independently.

every shape in the model is rigid-skinned to a bone, the renderer ignores shape
transforms entirely, so tyre-only deflation needs its own bone: TyreXX is added
as an identity child of each WheelXX bone (inherits spin and drop) and the
_Tire shapes are re-bound to it. bind matrices stay valid because the new bone
shares the wheel bone's world transform.
"""
import sys
from pyffi.formats.nif import NifFormat

SKEL = "mod/meshes/drivables/truck_flatbed/skeleton.nif"
MODEL = "mod/meshes/drivables/truck_flatbed/truck_flatbed.nif"
WHEELS = ["FL", "FR", "RL", "RR", "R2L", "R2R"]


def find_node(root, name):
    out = []

    def walk(n):
        if hasattr(n, "children"):
            if n.name.decode() == name and type(n).__name__ == "NiNode":
                out.append(n)
            for c in n.children:
                if c is not None:
                    walk(c)

    walk(root)
    return out[0] if out else None


def add_child(parent, node):
    n = parent.num_children
    parent.num_children = n + 1
    parent.children.update_size()
    parent.children[n] = node


def make_node(name, t=(0.0, 0.0, 0.0)):
    node = NifFormat.NiNode()
    node.name = name.encode()
    node.translation.x, node.translation.y, node.translation.z = t
    node.rotation.set_identity()
    node.scale = 1.0
    node.flags = 14
    return node

def main():
    skel = NifFormat.Data()
    with open(SKEL, "rb") as f:
        skel.read(f)
    for w in WHEELS:
        bone = find_node(skel.roots[0], "Wheel" + w)
        assert bone is not None, w
        assert find_node(skel.roots[0], "Tyre" + w) is None, "already added"
        add_child(bone, make_node("Tyre" + w))
    with open(SKEL, "wb") as f:
        skel.write(f)

    model = NifFormat.Data()
    with open(MODEL, "rb") as f:
        model.read(f)
    root = model.roots[0]
    rebound = 0
    for w in WHEELS:
        marker = find_node(root, "Wheel" + w)
        assert marker is not None, w
        t = (marker.translation.x, marker.translation.y, marker.translation.z)
        tyre_marker = make_node("Tyre" + w, t)
        add_child(root, tyre_marker)
        for bl in model.blocks:
            if type(bl).__name__ in ("NiTriShape", "NiTriStrips") \
                    and bl.name.decode() == f"Wheel{w}_Tire":
                si = bl.skin_instance
                assert si and len(si.bones) == 1
                si.bones[0] = tyre_marker
                rebound += 1
    assert rebound == 6, rebound
    with open(MODEL, "wb") as f:
        model.write(f)

    for path, label in [(SKEL, "skeleton"), (MODEL, "model")]:
        check = NifFormat.Data()
        with open(path, "rb") as f:
            check.read(f)
        found = [b.name.decode() for b in check.blocks
                 if type(b).__name__ == "NiNode" and b.name.decode().startswith("Tyre")]
        print(f"{label}: tyre bones {sorted(found)}")
    check = NifFormat.Data()
    with open(MODEL, "rb") as f:
        check.read(f)
    for bl in check.blocks:
        if type(bl).__name__ in ("NiTriShape", "NiTriStrips") and bl.name.decode().endswith("_Tire"):
            print(f"  {bl.name.decode()} -> bone {bl.skin_instance.bones[0].name.decode()}")
    print("ok")


if __name__ == "__main__":
    sys.exit(main())
