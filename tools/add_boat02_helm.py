"""Hang the Old Rusty Boat's wheel, spoke and hub on a BoatHelm node so BoatRuntime turns them with the steer poses."""
import time
from pathlib import Path

if not hasattr(time, "clock"):
    time.clock = time.perf_counter
import numpy as np
from build_vertibird_onebody import load, find, make_node
from build_alien_craft import set_rows

ROOT = Path(__file__).resolve().parents[1]
MODELS = [ROOT / "mod/meshes/drivables/boat02" / name for name in ("boat02_onebody.nif", "boat02_hulk.nif")]
PARTS = ("BoatHelmWheel", "BoatHelmSpoke", "BoatHelmHub")
#wheel centre on its axle, the rim stands in the hull's yz plane
PIVOT = np.array((-55.0, 40.0, 168.0))
#row-vector rows, local z runs aft along the axle toward the driver so a positive MakeZRotation turns the wheel right
ROWS = np.array(((0.0, 0.0, 1.0), (0.0, 1.0, 0.0), (-1.0, 0.0, 0.0)))


def parent_of(root, child):
    return next(node for node in root.tree() if hasattr(node, "children") and child in node.children)


def to_local(shape):
    data = shape.data
    for v in data.vertices:
        v.x, v.y, v.z = map(float, (np.array(v.as_list()) - PIVOT) @ ROWS.T)
    for array in (data.normals, data.tangents, data.bitangents):
        for n in array:
            n.x, n.y, n.z = map(float, np.array(n.as_list()) @ ROWS.T)
    data.update_center_radius()


def rig(path):
    data = load(path)
    root = data.roots[0]
    if find(root, "BoatHelm"):
        print(path.name, "already rigged")
        return
    shapes = [find(root, name) for name in PARTS]
    body = parent_of(root, shapes[0])
    column = make_node("BoatHelmColumn", tuple(PIVOT))
    set_rows(column, ROWS)
    helm = make_node("BoatHelm", (0, 0, 0))
    for shape in shapes:
        assert parent_of(root, shape) is body and shape.translation.as_list() == [0, 0, 0], shape.name
        body.remove_child(shape)
        to_local(shape)
        helm.add_child(shape)
    column.add_child(helm)
    body.add_child(column)
    with path.open("wb") as stream:
        data.write(stream)
    print(path.name, "rigged")


if __name__ == "__main__":
    for model in MODELS:
        rig(model)
