"""Author twin motorcycle exhausts without consuming its two wheel emitters."""

import argparse
from pathlib import Path

from pyffi.formats.nif import NifFormat

import author_hotrod_exhaust as exhaust
from add_tire_fx_nodes import make_value_node, process_target


PROJECT = Path(__file__).resolve().parents[1]
TARGET = PROJECT / "mod/meshes/drivables/motorcycle/motorcycle_onebody.nif"
HEAT = PROJECT / "mod/meshes/drivables/hoverbike/hoverbike_onebody.nif"
#pipe-mouth centres in body space; the body datum is 24 above the model origin.
OUTLETS = ((-100.5, -12.803, -1.95), (-100.5, 13.516, -1.95))
SMOKE_NAMES = ("TireSmokeFR", "TireSmokeRR")


def validate(root):
    body = exhaust.find(root, "Body")
    for index, (position, smoke_name) in enumerate(zip(OUTLETS, SMOKE_NAMES), 1):
        anchor = exhaust.find(root, f"##Exhaust{index:02d}")
        assert isinstance(anchor, NifFormat.NiNode) and anchor in body.children
        assert all(exhaust.close(getattr(anchor.translation, axis), value)
                   for axis, value in zip("xyz", position))
        expected = exhaust.make_anchor(index, position)
        assert all(exhaust.close(getattr(anchor.rotation, f"m_{r}{c}"),
                                getattr(expected.rotation, f"m_{r}{c}"))
                   for r in range(1, 4) for c in range(1, 4))
        assert exhaust.close(anchor.scale, 1)
        smoke = exhaust.find(anchor, smoke_name)
        heat = exhaust.find(anchor, f"##ExhaustHeat{index:02d}")
        assert isinstance(smoke, NifFormat.BSValueNode) and smoke in anchor.children
        assert int(smoke.value) == 24 and int(smoke.flags) == 14
        assert int(smoke.unknown_short_1) == 8 and int(smoke.unknown_byte) == 0
        assert exhaust.close(smoke.scale, 0) and not list(smoke.children)
        assert all(exhaust.close(getattr(smoke.translation, axis), 0) for axis in "xyz")
        assert heat in anchor.children and exhaust.close(heat.scale, .001, .0001)
        assert all(exhaust.close(getattr(heat.translation, axis), 0) for axis in "xyz")
        assert any("RefractCloudMesh" in exhaust.name(n) for n in heat.tree())
        assert not any("JetFlames" in exhaust.name(n) for n in heat.tree())
        for name in (exhaust.name(anchor), smoke_name, exhaust.name(heat)):
            assert len(exhaust.find_all(root, name)) == 1, name
    process_target("motorcycle", True, None, onebody=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    if not args.check:
        process_target("motorcycle", False, None, onebody=True)
    data = exhaust.read_nif(TARGET)
    root = data.roots[0]
    existing = [exhaust.find(root, f"##Exhaust{i:02d}") for i in (1, 2)]
    if any(existing) or args.check:
        validate(root)
        print("motorcycle twin exhausts and two wheel emitters: valid")
        return
    body = exhaust.find(root, "Body")
    assert isinstance(body, NifFormat.NiNode)
    for index, (position, smoke_name) in enumerate(zip(OUTLETS, SMOKE_NAMES), 1):
        assert exhaust.find(root, smoke_name) is None, smoke_name
        anchor = exhaust.make_anchor(index, position)
        anchor.add_child(exhaust.clone_heat(HEAT, index))
        anchor.add_child(make_value_node(smoke_name, (0, 0, 0), 24))
        body.add_child(anchor)
    temporary = TARGET.with_suffix(".nif.tmp")
    with temporary.open("wb") as stream:
        data.write(stream)
    temporary.replace(TARGET)
    validate(exhaust.read_nif(TARGET).roots[0])
    print("motorcycle twin exhausts and two wheel emitters: authored and validated")


if __name__ == "__main__":
    main()
