#!/usr/bin/env python3
"""author HeadlightL/R anchors and beam cones for the enclosed motorized fleet.

lamp centres were read off gridded orthographic front renders, the anchor x is
probed off the lamp face so the cone origin sits on the bezel. cones share the
highwayman donor's geometry and material, the runtime toggles them by name and
hangs the light sources on the anchor midpoint.
"""
import sys
from pyffi.formats.nif import NifFormat

DONOR = "mod/meshes/drivables/highwayman/highwayman_onebody.nif"

#lamp centres (y, z) per side, measured on the front grids
LAMPS = {
    "mod/meshes/drivables/old_rusty_car/old_rusty_car_onebody.nif": ((57.0, 71.0), (-57.0, 71.0)),
    "mod/meshes/drivables/death_car/death_car_onebody.nif": ((49.0, 92.0), (-38.0, 97.0)),
    "mod/meshes/drivables/patrol_car/patrol_car_onebody.nif": ((54.0, 72.0), (-56.0, 72.0)),
    "mod/meshes/drivables/truck_flatbed/truck_flatbed_onebody.nif": ((95.0, 106.0), (-95.0, 106.0)),
    #the army truck is the flatbed cab
    "mod/meshes/drivables/truck_army/truck_army_onebody.nif": ((95.0, 106.0), (-95.0, 106.0)),
    "mod/meshes/drivables/truck_fire/truck_fire_onebody.nif": ((95.0, 106.0), (-95.0, 106.0)),
    "mod/meshes/drivables/hotrod/hotrod_onebody.nif": ((36.0, 54.0), (-36.0, 54.0)),
    #exact BuggyBodyLights front cluster centres
    "mod/meshes/drivables/buggy/buggy_onebody.nif": ((28.2, 37.6), (-28.2, 37.6)),
    "mod/meshes/drivables/corvega/corvega_onebody.nif": ((80.0, 63.0), (-80.0, 63.0)),
    "mod/meshes/drivables/buggy_736/buggy_736_onebody.nif": ((43.5, 69.5), (-43.5, 69.5)),
    #the chariot's lamps ride on the bike forks, the anchors turn with the steering
    "mod/meshes/drivables/motor_chariot/motor_chariot_onebody.nif":
        ((32.7, 74.9), (-35.4, 74.9), ("SteerFL", "SteerFR"), ("Body_wood",)),
}


def find_block(root, name, kinds):
    for b in root.tree():
        if type(b).__name__ in kinds and b.name and b.name.decode() == name:
            return b
    return None


def add_child(parent, node):
    n = parent.num_children
    parent.num_children = n + 1
    parent.children.update_size()
    parent.children[n] = node


def tri_list(shape, root):
    #model space, a shape under a steered fork carries its parent's rake
    transform = shape.get_transform(root)
    verts = [((v * transform).x, (v * transform).y, (v * transform).z)
             for v in shape.data.vertices]
    return [(verts[q.v_1], verts[q.v_2], verts[q.v_3]) for q in shape.data.triangles]
def place_under(anchor, parent, root, x, y, z):
    #the anchor keeps an identity model rotation whatever its parent's rake
    rotation = NifFormat.Matrix33()
    rotation.set_identity()
    translation = NifFormat.Vector3()
    translation.x, translation.y, translation.z = x, y, z
    world = NifFormat.Matrix44()
    world.set_scale_rotation_translation(1.0, rotation, translation)
    anchor.set_transform(world * parent.get_transform(root).get_inverse())
def face_x(tris, y, z):
    #outermost surface along -x at the lamp centre
    best = None
    for a, b, c in tris:
        e1 = (b[1] - a[1], b[2] - a[2])
        e2 = (c[1] - a[1], c[2] - a[2])
        det = e1[0] * e2[1] - e1[1] * e2[0]
        if abs(det) < 1e-9:
            continue
        py, pz = y - a[1], z - a[2]
        u = (py * e2[1] - pz * e2[0]) / det
        v = (e1[0] * pz - e1[1] * py) / det
        if u < 0 or v < 0 or u + v > 1:
            continue
        x = a[0] + u * (b[0] - a[0]) + v * (c[0] - a[0])
        if best is None or x > best:
            best = x
    return best


def fresh_donor():
    #fnv shader properties carry their geometry's render passes, every shape
    #needs private property instances, a fresh parse guarantees that
    data = NifFormat.Data()
    with open(DONOR, "rb") as f:
        data.read(f)
    donor = find_block(data.roots[0], "HeadlightConeL", ("NiTriShape",))
    assert donor is not None
    return donor


def main():

    wanted = sys.argv[1:]
    for path, spec in LAMPS.items():
        if wanted and path.split("/")[3] not in wanted:
            continue
        left, right = spec[0], spec[1]
        parents = spec[2] if len(spec) > 2 else ("Body", "Body")
        #reins and ropes cross the lamp line, they must not set the anchor depth
        skipped = spec[3] if len(spec) > 3 else ()
        model = NifFormat.Data()
        with open(path, "rb") as f:
            model.read(f)
        root = model.roots[0]
        assert find_block(root, "HeadlightL", ("NiNode",)) is None, f"{path} already lit"
        tris = []
        for b in root.tree():
            if type(b).__name__ == "NiTriShape" and b.name and b.data \
                    and not any(k in b.name.decode() for k in ("Glass", "Cone", "Glow")) \
                    and not b.name.decode().startswith(skipped):
                tris.extend(tri_list(b, root))
        for side, (y, z), parent_name in (("L", left, parents[0]), ("R", right, parents[1])):
            body = find_block(root, parent_name, ("NiNode",))
            assert body is not None, (path, parent_name)
            fx = face_x(tris, y, z)
            assert fx is not None, f"{path} {side} no lamp face at {y}/{z}"
            anchor = NifFormat.NiNode()
            anchor.name = f"Headlight{side}".encode()
            anchor.flags = 14
            anchor.rotation.set_identity()
            anchor.scale = 1.0
            anchor.translation.x = fx - 2.0
            anchor.translation.y = y
            anchor.translation.z = z
            if parent_name != "Body":
                place_under(anchor, body, root, fx - 2.0, y, z)
            donor = fresh_donor()
            cone = NifFormat.NiTriShape()
            cone.name = f"HeadlightCone{side}".encode()
            cone.flags = donor.flags
            cone.rotation.set_identity()
            cone.scale = 1.0
            cone.data = donor.data
            cone.num_properties = donor.num_properties
            cone.properties.update_size()
            for i in range(donor.num_properties):
                cone.properties[i] = donor.properties[i]
            add_child(anchor, cone)
            add_child(body, anchor)
            print(f"{path.split('/')[3]:14s} {side} anchor {fx - 2.0:6.1f}/{y:6.1f}/{z:5.1f}")
        with open(path, "wb") as f:
            model.write(f)

    for path in LAMPS:
        if wanted and path.split("/")[3] not in wanted:
            continue
        check = NifFormat.Data()
        with open(path, "rb") as f:
            check.read(f)
        ok = all(find_block(check.roots[0], n, ("NiNode", "NiTriShape"))
                 for n in ("HeadlightL", "HeadlightR", "HeadlightConeL", "HeadlightConeR"))
        assert ok, path
    print("ok")


if __name__ == "__main__":
    sys.exit(main())
