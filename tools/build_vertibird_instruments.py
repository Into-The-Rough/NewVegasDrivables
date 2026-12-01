"""Give the existing Vertibird needles local pivots without moving the cockpit."""
import argparse
from pathlib import Path
import time

if not hasattr(time, 'clock'):
    time.clock = time.perf_counter
from build_vertibird_onebody import load, find, make_node

ROOT = Path(__file__).resolve().parents[1]
MODEL = ROOT/'mod/meshes/drivables/vertibird/vertibird_onebody.nif'
DIALS = ('Speed', 'Height', 'Heading', 'Climb')


def install(root):
    cockpit = find(root, 'VertibirdCockpit')
    if cockpit is None:
        return
    for name in DIALS:
        if find(root, 'VertibirdDial'+name):
            continue
        needle = find(root, 'VertibirdNeedle'+name)
        face = find(root, 'VertibirdFace'+name)
        assert needle in cockpit.children and face in cockpit.children
        assert needle.controller is None and needle.collision_object is None
        assert needle.scale == 1 and needle.rotation.is_identity()
        assert needle.translation.as_list() == [0, 0, 0]
        centre = (needle.data.vertices[0].x, face.translation.y, face.translation.z)
        pivot = make_node('VertibirdDial'+name, centre)
        for vertex in needle.data.vertices:
            vertex.x -= centre[0]
            vertex.y -= centre[1]
            vertex.z -= centre[2]
        needle.data.update_center_radius()
        cockpit.remove_child(needle)
        pivot.add_child(needle)
        cockpit.add_child(pivot)
        pivot.flags |= 1


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--source', type=Path, default=MODEL)
    parser.add_argument('--output', type=Path, default=MODEL)
    args = parser.parse_args()
    data = load(args.source)
    install(data.roots[0])
    with args.output.open('wb') as stream:
        data.write(stream)


if __name__ == '__main__':
    main()
