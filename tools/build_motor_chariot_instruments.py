"""Bolt a salvaged speedometer and fuel gauge to the standing rider's crossrail."""
import argparse
import io
from pathlib import Path

import numpy as np
from build_boat02 import box, geometry
from build_fighter_cockpit import tube
from build_light_bike_instruments import pod, properties
from build_vertibird_onebody import find, load, make_node

ROOT = Path(__file__).resolve().parents[1]
MODEL = ROOT / "mod/meshes/drivables/motor_chariot/motor_chariot_onebody.nif"
DIALS = (("Speed", (-150, 5.3, 113.2), 6.35, 4.8), ("Fuel", (-150, -8.2, 111.8), 4.65, 4.0))
INWARD = np.array((0.70, 0, -0.71414284))


def bracket():
    pieces = [
        box("Top", (-154, 0, 90.05), (3.4, 10.7, .65), []),
        box("Bottom", (-154, 0, 87.45), (3.4, 10.7, .65), []),
    ]
    for y in (-8.8, 8.8):
        for x in (-156.8, -151.2):
            pieces.append(tube("Stud", [(x, y, 86.4), (x, y, 91.4)], .52, [], segments=6))
    for _, center, _, depth in DIALS:
        back = center + INWARD * (depth - .45)
        pieces.append(tube("Stay", [(-154, center[1], 90.3), back], 1.15, []))
    a = (-151.8, 5.3, 96)
    b = (-147.9, -8.2, 104)
    pieces.append(tube("Brace", [a, b], .73, []))
    verts, faces = [], []
    for piece in pieces:
        faces.extend(np.array(piece.data.get_triangles()) + len(verts))
        verts.extend(v.as_list() for v in piece.data.vertices)
    return geometry("ChariotGaugeBracket", verts, faces, properties("housing_worn"))


def build(source, output):
    model = load(source)
    body = find(model.roots[0], "Body")
    old = find(body, "MotorChariotInstruments")
    if old is not None:
        body.remove_child(old)
    cluster = make_node("MotorChariotInstruments", (0, 0, 0))
    body.add_child(cluster)
    cluster.add_child(bracket())
    for name, center, radius, depth in DIALS:
        pod(cluster, "scrambler", name, center, INWARD, radius, depth)
    stream = io.BytesIO()
    model.write(stream)
    output.write_bytes(stream.getvalue())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=MODEL)
    parser.add_argument("--output", type=Path, default=MODEL)
    args = parser.parse_args()
    build(args.source, args.output)
