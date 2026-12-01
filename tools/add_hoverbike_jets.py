"""graft mr handy jet flames onto the hoverbike rear fan exits.

source: vanilla fxmrhandyjetaddon.nif (extract from Fallout - Meshes.bsa,
meshes\\creatures\\mistergutsy\\). run against a PRISTINE hoverbike_onebody.nif.

the bike's two rear fans sit at (-94.8, +/-17.7, 25) (mesh cluster centroids),
so each side gets a ##JetVent anchor at the fan exit rotated local Z -> +X
(column convention, v_world = M v_local): the handy flame streams along local
-Z, which the vent aims at -X, straight out the back. billboard rotation is
engine-owned so the aim must live on the anchor. each vent carries an outer
jet (with refract heat haze) and a haze-stripped core, all at scale 0.001,
the plugin owns visibility.
"""
import sys
from pyffi.formats.nif import NifFormat


def load(path):
    data = NifFormat.Data()
    with open(path, "rb") as stream:
        data.read(stream)
    return data


def find(root, name):
    for block in root.tree():
        n = getattr(block, "name", b"")
        if isinstance(n, bytes):
            n = n.decode("ascii", "replace")
        if n == name:
            return block
    return None


def make_vent(name, y):
    vent = NifFormat.NiNode()
    vent.name = name.encode("ascii")
    vent.flags = 14
    vent.translation.x = -98.0
    vent.translation.y = y
    vent.translation.z = 25.0
    vent.scale = 1.0
    r = vent.rotation
    r.m_11 = 0.0; r.m_12 = 0.0; r.m_13 = -1.0
    r.m_21 = 0.0; r.m_22 = 1.0; r.m_23 = 0.0
    r.m_31 = 1.0; r.m_32 = 0.0; r.m_33 = 0.0
    return vent


def graft(addon_path, vent, src_name, new_name, strip_refract):
    addon = load(addon_path)  # fresh load per graft, blocks must not share parents
    jet = find(addon.roots[0], src_name)
    if jet is None:
        raise SystemExit(f"missing {src_name}")
    if strip_refract:
        for child in list(jet.children):
            n = getattr(child, "name", b"")
            if isinstance(n, bytes):
                n = n.decode("ascii", "replace")
            if "RefractCloudMesh" in n:
                jet.remove_child(child)
    jet.name = new_name.encode("ascii")
    jet.translation.x = jet.translation.y = jet.translation.z = 0.0
    jet.scale = 0.001
    #the flame is authored with its base below the node origin (card y min), so
    #scaling would push the base into the bodywork. shift every strip so the
    #base sits AT the origin and growth extends only along the stream
    flame_min = None
    for block in jet.tree():
        if type(block).__name__ == "NiTriStrips" and b"JetFlames" in block.name:
            flame_min = min(v.y for v in block.data.vertices)
    if flame_min is not None and flame_min < 0:
        for block in jet.tree():
            if type(block).__name__ == "NiTriStrips":
                d = block.data
                for v in d.vertices:
                    v.y -= flame_min
                d.center.y -= flame_min
    vent.add_child(jet)
    print(f"{new_name} grafted (base shift {0.0 if flame_min is None else -flame_min:.1f})")


def main():
    addon_path = sys.argv[1]
    target_path = sys.argv[2]
    target = load(target_path)
    troot = target.roots[0]
    if find(troot, "##JetVentL") is not None or find(troot, "##JetFront") is not None:
        raise SystemExit("target already carries jets, start from a pristine nif")
    anchor = find(troot, "RotControl")
    if anchor is None:
        raise SystemExit("missing RotControl")
    ventL = make_vent("##JetVentL", 17.7)
    ventR = make_vent("##JetVentR", -17.7)
    anchor.add_child(ventL)
    anchor.add_child(ventR)
    graft(addon_path, ventL, "##JetFlames01", "##JetL", False)
    graft(addon_path, ventR, "##JetFlames02", "##JetR", False)
    graft(addon_path, ventL, "##JetFlames", "##JetLCore", True)
    graft(addon_path, ventR, "##JetFlames", "##JetRCore", True)
    with open(target_path, "wb") as stream:
        target.write(stream)
    print(f"written {target_path}")


if __name__ == "__main__":
    main()
