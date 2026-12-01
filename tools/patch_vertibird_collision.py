"""rewrite the collision boxes of a built vertibird_onebody.nif from BOXES.

usage: patch_vertibird_collision.py <vertibird_onebody.nif>
"""
import sys
import time
if not hasattr(time, "clock"):
    time.clock = time.perf_counter
from pyffi.formats.nif import NifFormat
from build_vertibird_onebody import BOXES, KHK


def main():
    path = sys.argv[1]
    data = NifFormat.Data()
    with open(path, "rb") as stream:
        data.read(stream)
    root = data.roots[0]
    shape = root.collision_object.body.shape
    subs = list(shape.sub_shapes)
    if len(subs) != len(BOXES):
        raise SystemExit(f"expected {len(BOXES)} sub shapes, nif has {len(subs)}")
    for (centre, half), tshape in zip(BOXES, subs):
        boxshape = tshape.shape
        boxshape.dimensions.x = half[0] / KHK
        boxshape.dimensions.y = half[1] / KHK
        boxshape.dimensions.z = half[2] / KHK
        m = tshape.transform
        m.m_11 = 1.0; m.m_12 = 0.0; m.m_13 = 0.0; m.m_14 = centre[0] / KHK
        m.m_21 = 0.0; m.m_22 = 1.0; m.m_23 = 0.0; m.m_24 = centre[1] / KHK
        m.m_31 = 0.0; m.m_32 = 0.0; m.m_33 = 1.0; m.m_34 = centre[2] / KHK
        m.m_41 = 0.0; m.m_42 = 0.0; m.m_43 = 0.0; m.m_44 = 1.0
    with open(path, "wb") as stream:
        data.write(stream)
    for (centre, half), tshape in zip(BOXES, subs):
        print("box centre %s half %s" % (centre, half))
    print("written", path)


if __name__ == "__main__":
    main()
