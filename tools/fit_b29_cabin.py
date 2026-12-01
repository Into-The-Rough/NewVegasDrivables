"""Bring the B-29 pilot's rudder pedals within reach of its native seat."""
import argparse
from pathlib import Path
from build_vertibird_onebody import load, find, make_node, NifFormat as N
from build_small_plane import components
from build_b29_driver_kf import SEAT

ROOT = Path(__file__).resolve().parents[1]
MODEL = ROOT/'mod/meshes/drivables/b29/b29_onebody.nif'
PEDALS = (40,41,56,57,58,59,60,61,62,63,109,110,111,112,134,138)
PEDAL_SHIFT = (-42,0,-12)


def install(root):
    if find(root, 'PlanePilotFit'):
        return
    cockpit = find(root, 'PlaneMesh_cockpit')
    groups = components(cockpit)
    for index, vertex in enumerate(cockpit.data.vertices):
        if groups[index] in PEDALS:
            vertex.x += PEDAL_SHIFT[0]
            vertex.z += PEDAL_SHIFT[2]
    cockpit.data.update_center_radius()
    glass = find(root, 'PlaneMesh_glass')
    stencil = N.NiStencilProperty()
    stencil.flags = 19840
    glass.add_property(stencil)
    marker = find(root, 'PlaneSeat')
    marker.translation.x, marker.translation.y, marker.translation.z = SEAT
    find(root, 'Body').add_child(make_node('PlanePilotFit', SEAT))


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--source', type=Path, default=MODEL)
    parser.add_argument('--output', type=Path, default=MODEL)
    args = parser.parse_args()
    data = load(args.source)
    install(data.roots[0])
    with args.output.open('wb') as stream:
        data.write(stream)
