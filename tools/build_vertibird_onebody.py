"""assemble vertibird_onebody.nif from the vanilla encounter donor.

usage: build_vertibird_onebody.py <vertibirdencount01.nif> <out.nif>

rig and collision skeleton are cloned from hoverbike_onebody.nif (the proven
onebody layout: BSFadeNode -> Bip01 -> Base -> RotControl, root bhkRigidBodyT
-> bhkListShape of four transformed boxes). the donor's ModelSwapNode subtree
becomes the body, rotated z+90 so the nose points +x like every other vehicle
(donor is y-forward, nose -y). flyby animation controllers are stripped, the
landing gear, wings, props, rudder and gun node all ride along. textures stay
vanilla bsa references.

boxes, seats and contacts are authored from measured donor bounds
(ModelSwapNode frame, post-rotation): nose +318, tail -613, span +-650,
belly -243, rotor tips +314.
"""
import argparse
import time
if not hasattr(time, "clock"):
    time.clock = time.perf_counter
from pyffi.formats.nif import NifFormat

HB_ONEBODY = "mod/meshes/drivables/hoverbike/hoverbike_onebody.nif"
KHK = 7.0  #game units per havok unit
#the fleet authors the model origin at the resting belly, the donor's origin is
#mid-fuselage (belly -243), everything lifts so parked datum and ground probes work
Z_LIFT = 243.0

#post-rotation game-unit boxes: centre xyz, half xyz
#measured from the built mesh: fuselage x -610..318 y +-154 z 10..353, wings z 199..309,
#rotor discs y 107..627 z 31..536, tail boom and fin x -613..-461, gun node x 319
BOXES = (
    ((   0.0,    0.0,  182.0), (300.0, 110.0, 172.0)),   #fuselage, nose face just behind the gun node
    ((  40.0,  372.0,  370.0), (120.0, 277.0, 187.0)),   #left wing + nacelle
    ((  40.0, -372.0,  370.0), (120.0, 277.0, 187.0)),   #right wing + nacelle
    ((-470.0,    0.0,  195.0), (140.0,  70.0,  80.0)),   #tail boom and fin
)

NODES = (
    ("HoverSeat",        ( 140.0,   0.0, 303.0)),
    ("PassengerSeat1",   ( -60.0,  45.0, 283.0)),
    ("PassengerSeat2",   ( -60.0, -45.0, 283.0)),
    ("HoverContactFL",   ( 240.0,  60.0,   0.0)),
    ("HoverContactFR",   ( 240.0, -60.0,   0.0)),
    ("HoverContactRL",   (-200.0,  60.0,   0.0)),
    ("HoverContactRR",   (-200.0, -60.0,   0.0)),
)


def load(path):
    data = NifFormat.Data()
    with open(path, "rb") as stream:
        data.read(stream)
    return data


def nm(b):
    n = getattr(b, "name", b"")
    return n.decode("ascii", "replace") if isinstance(n, bytes) else str(n)


def find(root, name):
    for block in root.tree():
        if nm(block) == name:
            return block
    return None


def make_node(name, pos):
    node = NifFormat.NiNode()
    node.name = name.encode("ascii")
    node.flags = 14
    node.translation.x, node.translation.y, node.translation.z = pos
    node.scale = 1.0
    return node


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("donor")
    parser.add_argument("output")
    parser.add_argument("--without-gear", action="store_true",
                        help="produce the unanimated input for gear asset audits")
    parser.add_argument("--without-wash", action="store_true")
    args = parser.parse_args()
    donor_path, out_path = args.donor, args.output
    donor = load(donor_path)
    rig = load(HB_ONEBODY)
    root = rig.roots[0]
    root.name = b"vertibird"

    msn = find(donor.roots[0], "ModelSwapNode")
    if msn is None:
        raise SystemExit("donor ModelSwapNode missing")
    #strip the flyby animation controllers and the donor's own collision
    #objects, the rig root body is the only physical shell
    for block in msn.tree():
        if isinstance(block, NifFormat.NiNode):
            if getattr(block, "controller", None):
                block.controller = None
            if getattr(block, "collision_object", None):
                block.collision_object = None
    msn.controller = None
    msn.collision_object = None
    #the flyby donor leaves the motion-blur prop discs always visible, author
    #them hidden so a parked bird shows discrete blades, the plugin reveals
    #them while the rotors actually spin
    for blur_name in ("PropBlurLeft", "PropBlurRight"):
        blur = find(msn, blur_name)
        if blur is not None:
            blur.scale = 0.001
    msn.name = b"VertibirdBody"
    msn.translation.x = msn.translation.y = msn.translation.z = 0.0
    msn.scale = 1.0
    r = msn.rotation
    r.set_identity()

    rot = find(root, "RotControl")
    if rot is None:
        raise SystemExit("rig RotControl missing")
    #empty the hoverbike payload, keep the node itself
    for child in list(rot.children):
        rot.remove_child(child)
    body = make_node("Body", (0.0, 0.0, Z_LIFT))
    #flight-tested orientation: this yaw puts the cockpit on drive-forward +x,
    #the donor's node names (Rudder at the cockpit end) mislead, trust the pilot
    br = body.rotation
    br.m_11 = 0.0; br.m_12 = 1.0; br.m_13 = 0.0
    br.m_21 = -1.0; br.m_22 = 0.0; br.m_23 = 0.0
    br.m_31 = 0.0; br.m_32 = 0.0; br.m_33 = 1.0
    body.add_child(msn)
    rot.add_child(body)
    for name, pos in NODES:
        rot.add_child(make_node(name, pos))

    #resize the cloned four-box list shape to the airframe
    co = root.collision_object
    #the cloned body keeps the hoverbike's com, put it at the airframe centroid
    #so free-flight attitude behaves and the righting servo works around truth
    co.body.center.x = 60.0 / KHK
    co.body.center.y = 0.0
    co.body.center.z = 250.0 / KHK
    shape = co.body.shape
    subs = list(shape.sub_shapes)
    if len(subs) != len(BOXES):
        raise SystemExit(f"expected {len(BOXES)} sub shapes, rig has {len(subs)}")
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
    print("boxes rewritten:", len(subs))

    if not args.without_gear:
        from build_vertibird_gear import install_gear
        install_gear(rig, donor)

    if not args.without_wash:
        from build_vertibird_wash import install_wash
        install_wash(rig)

    from build_vertibird_searchlight import install_searchlight
    install_searchlight(rig)

    from build_vertibird_cockpit import install as install_cockpit
    install_cockpit(rig)

    with open(out_path, "wb") as stream:
        rig.write(stream)
    print("written", out_path)


if __name__ == "__main__":
    main()
