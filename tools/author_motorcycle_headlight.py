"""Connect the motorcycle's modelled lamp to the shared headlight system."""

import argparse
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat

from add_vehicle_headlights import fresh_donor, place_under, face_x, tri_list
from add_vehicle_headlamp_lenses import build_disc, fresh_dead_props
from author_motorcycle_mudguard import load, find, parent, points

ROOT = Path(__file__).resolve().parents[1]
TARGET = ROOT / "mod/meshes/drivables/motorcycle/motorcycle_onebody.nif"


def author(root):
    if any(getattr(n, "name", None) == b"HeadlightL" for n in root.tree()):
        validate(root)
        return
    steer = find(root, b"SteerFL")
    lens = find(root, b"70_FrontLightDiffuser_")
    glow = find(root, b"70_FrontLightDiffuser_Glow_")
    vertices = points(lens, root)
    centre = (vertices.min(0) + vertices.max(0)) * 0.5
    x = face_x(tri_list(lens, root), centre[1], centre[2])
    assert x is not None
    anchor = NifFormat.NiNode()
    anchor.name = b"HeadlightL"
    anchor.flags = 14
    place_under(anchor, steer, root, x + 0.1, centre[1], centre[2])
    cone = fresh_donor()
    cone.name = b"HeadlightConeL"
    cone.flags |= 1
    cone.rotation.set_identity()
    cone.translation.x = cone.translation.y = cone.translation.z = 0
    cone.scale = 0.6
    anchor.add_child(cone)
    dead = NifFormat.NiTriShape()
    dead.name = b"HeadlampDeadL"
    dead.flags = 15
    dead.rotation.set_identity()
    dead.scale = 1
    dead.translation.x = 0.12
    dead.data = build_disc(5.1)
    dead.set_properties(fresh_dead_props())
    anchor.add_child(dead)
    steer.add_child(anchor)
    glow.name = b"HeadlampGlowL"
    glow.flags |= 1
    validate(root)


def validate(root):
    steer = find(root, b"SteerFL")
    anchor = find(root, b"HeadlightL")
    glow = find(root, b"HeadlampGlowL")
    assert parent(root, anchor) is steer and parent(root, glow) is steer
    assert not any(getattr(n, "name", None) == b"HeadlightR" for n in root.tree())
    assert not anchor.controller and not glow.controller
    transform = anchor.get_transform(root)
    assert np.allclose(transform.get_scale_rotation_translation()[1].as_list(), np.eye(3), atol=0.00001)
    for name in (b"HeadlightConeL", b"HeadlampDeadL"):
        shape = find(root, name)
        assert parent(root, shape) is anchor and shape.flags & 1
        assert not shape.controller and not shape.skin_instance
    assert glow.flags & 1
    lamp = points(find(root, b"70_FrontLightDiffuser_"), root)
    position = np.array(transform.get_translation().as_list())
    assert np.allclose(position[1:], ((lamp.min(0) + lamp.max(0)) * 0.5)[1:], atol=0.001)
    assert lamp[:, 0].min() < position[0] < lamp[:, 0].max() + 0.25
    cone = points(find(root, b"HeadlightConeL"), root)
    assert cone[:, 0].max() > position[0] + 100
    assert cone[:, 0].min() >= position[0] - 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    data = load(TARGET)
    if not args.check:
        author(data.roots[0])
        temporary = TARGET.with_suffix(".nif.tmp")
        with temporary.open("wb") as stream:
            data.write(stream)
        temporary.replace(TARGET)
    validate(load(TARGET).roots[0])
    print("motorcycle headlight: single steered anchor, forward cone, switchable original glow and damaged lens passed")


if __name__ == "__main__":
    main()
