"""add a runtime-aimed searchlight using the fleet's existing beam material."""
import argparse
import io
from pathlib import Path
import time

if not hasattr(time, "clock"):
    time.clock = time.perf_counter
from pyffi.formats.nif import NifFormat as N
from add_vehicle_headlights import fresh_donor

MESH = Path("mod/meshes/drivables/vertibird/vertibird_onebody.nif")
SPREAD = 0.12


def read(blob):
    data = N.Data()
    data.read(io.BytesIO(blob))
    return data


def install_searchlight(data):
    root = data.roots[0]
    rot = next(b for b in root.tree() if getattr(b, "name", None) == b"RotControl")
    for child in list(rot.children):
        if child and child.name == b"SearchlightMount":
            rot.remove_child(child)
    mount = N.NiNode()
    mount.name = b"SearchlightMount"
    mount.flags = 14
    mount.scale = 1
    mount.rotation.set_identity()
    #below the forward fuselage collision box, clear of the nose gun and gear
    mount.translation.x = 300
    mount.translation.z = -14
    keep = N.NiStringExtraData()
    keep.name = b"NiStringED000"
    keep.string_data = b"NiOptimizeKeep"
    mount.add_extra_data(keep)
    beam = fresh_donor()
    beam.name = b"SearchlightBeam"
    beam.flags = 15
    beam.controller = None
    beam.translation.x = beam.translation.y = beam.translation.z = 0
    beam.rotation.set_identity()
    beam.scale = 1
    beam.data = fresh_donor().data
    for v in beam.data.vertices:
        v.x = (v.x - 5) / 1115
        v.y *= SPREAD / 260
        v.z *= SPREAD / 125
    for c in beam.data.vertex_colors:
        c.r = 0.92
        c.g = 0.95
        c.b = 1
    beam.data.update_center_radius()
    for prop in beam.properties:
        if isinstance(prop, N.NiMaterialProperty):
            prop.emissive_color.r = 0.92
            prop.emissive_color.g = 0.95
            prop.emissive_color.b = 1
    mount.add_child(beam)
    rot.add_child(mount)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mesh", type=Path, default=MESH)
    args = parser.parse_args()
    data = read(args.mesh.read_bytes())
    install_searchlight(data)
    with args.mesh.open("wb") as stream:
        data.write(stream)
    print("searchlight installed:", args.mesh)


if __name__ == "__main__":
    main()
