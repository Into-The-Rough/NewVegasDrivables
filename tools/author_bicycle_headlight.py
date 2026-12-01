"""Connect the bicycle's modelled stem lamp to the shared headlight system."""

import argparse
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat

from add_vehicle_headlights import fresh_donor, place_under, face_x
from add_vehicle_headlamp_lenses import build_disc, build_glow_disc, fresh_dead_props, fresh_glow_props
from author_motorcycle_mudguard import load, find, parent, points

ROOT = Path(__file__).resolve().parents[1]
TARGET = ROOT / "mod/meshes/drivables/bicycle/bicycle_onebody.nif"
#the lamp body is a closed can on the steering assembly, smaller than this on every axis
LAMP_SPAN = 10.0
LAMP_MIN_Z = 50.0


def pieces(shape, root):
    #connected islands of a shape in model space, vertices sharing a position join
    verts = points(shape, root)
    link = list(range(len(verts)))

    def top(a):
        while link[a] != a:
            link[a] = link[link[a]]
            a = link[a]
        return a

    def join(a, b):
        a, b = top(a), top(b)
        if a != b:
            link[a] = b

    for t in shape.data.triangles:
        join(t.v_1, t.v_2)
        join(t.v_2, t.v_3)
    seen = {}
    for i, v in enumerate(np.round(verts, 3)):
        key = tuple(v)
        if key in seen:
            join(i, seen[key])
        else:
            seen[key] = i
    groups = {}
    for i in range(len(verts)):
        groups.setdefault(top(i), []).append(i)
    return verts, list(groups.values())


def lamp(root):
    shape = find(root, b"SteeringAssembly")
    verts, groups = pieces(shape, root)
    best = None
    for group in groups:
        p = verts[group]
        span = p.max(0) - p.min(0)
        if span.max() >= LAMP_SPAN or p[:, 2].min() < LAMP_MIN_Z:
            continue
        if best is None or p[:, 0].max() > best[:, 0].max():
            best = p
    assert best is not None, "no lamp body on the steering assembly"
    group = set(map(tuple, np.round(best, 4)))
    transform = shape.get_transform(root)
    tris = []
    for t in shape.data.triangles:
        corners = [shape.data.vertices[i] * transform for i in (t.v_1, t.v_2, t.v_3)]
        corners = [(c.x, c.y, c.z) for c in corners]
        if all(tuple(np.round(c, 4)) in group for c in corners):
            tris.append(corners)
    return best, tris


def author(root):
    if any(getattr(n, "name", None) == b"HeadlightL" for n in root.tree()):
        validate(root)
        return
    steer = find(root, b"SteerFL")
    body, tris = lamp(root)
    centre = (body.min(0) + body.max(0)) * 0.5
    radius = (body.max(0) - body.min(0))[1:].min() * 0.5
    x = face_x(tris, centre[1], centre[2])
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
    cone.scale = 0.3
    anchor.add_child(cone)
    dead = NifFormat.NiTriShape()
    dead.name = b"HeadlampDeadL"
    dead.flags = 15
    dead.rotation.set_identity()
    dead.scale = 1
    dead.translation.x = 0.12
    dead.data = build_disc(radius * 0.9)
    dead.set_properties(fresh_dead_props())
    anchor.add_child(dead)
    glow = NifFormat.NiTriShape()
    glow.name = b"HeadlampGlowL"
    glow.flags = 15
    glow.rotation.set_identity()
    glow.scale = 1
    glow.translation.x = 0.2
    glow.data = build_glow_disc(radius + 1.5)
    glow.set_properties(fresh_glow_props())
    anchor.add_child(glow)
    steer.add_child(anchor)
    validate(root)


def validate(root):
    steer = find(root, b"SteerFL")
    anchor = find(root, b"HeadlightL")
    assert parent(root, anchor) is steer
    assert not any(getattr(n, "name", None) == b"HeadlightR" for n in root.tree())
    assert not anchor.controller
    transform = anchor.get_transform(root)
    assert np.allclose(transform.get_scale_rotation_translation()[1].as_list(), np.eye(3), atol=0.00001)
    for name in (b"HeadlightConeL", b"HeadlampDeadL", b"HeadlampGlowL"):
        shape = find(root, name)
        assert parent(root, shape) is anchor and shape.flags & 1, name
        assert not shape.controller and not shape.skin_instance
    body, _ = lamp(root)
    position = np.array(transform.get_translation().as_list())
    assert np.allclose(position[1:], ((body.min(0) + body.max(0)) * 0.5)[1:], atol=0.001)
    assert body[:, 0].min() < position[0] < body[:, 0].max() + 0.25
    cone = points(find(root, b"HeadlightConeL"), root)
    assert cone[:, 0].max() > position[0] + 40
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
    print("bicycle headlight: steered anchor on the stem lamp, forward cone, glow and damaged lens passed")


if __name__ == "__main__":
    main()
