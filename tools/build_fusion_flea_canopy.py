"""Build the movable canopy from the closed car, in the animated hinge's frame."""
import configparser
from pathlib import Path

import numpy as np
from author_kit.pyffi_compat import load_nif
N = load_nif()
from build_vehicle_door_props import box_body
from build_vertibird_onebody import load, make_node

MESHES = Path(__file__).resolve().parents[1] / 'mod/meshes/drivables'
FLEA = MESHES / 'fusion_flea'


def bounds(parts, parent):
    points = []
    for part in parts:
        matrix = np.array(part.get_transform(parent).as_list())
        vertices = np.array([(*v.as_list(), 1) for v in part.data.vertices])
        points.extend((vertices @ matrix)[:, :3])
    return np.min(points, axis=0), np.max(points, axis=0)


def build():
    model = load(FLEA / 'fusion_flea_onebody.nif')
    car = model.roots[0]
    door, = [n for n in car.tree() if getattr(n, 'name', None) == b'FleaCanopy']
    parts = [s for s in door.tree() if isinstance(s, N.NiTriShape)]
    low, high = bounds(parts, door)
    center = (low + high) / 2
    car_low, car_high = bounds(parts, car)
    profile = configparser.ConfigParser()
    profile.read(MESHES.parents[1] / 'config/NewVegasDrivables/addons/chryslus.flea/canopy.ini')
    region = profile['Door canopy']
    for key, expected in [('vCenterOffset', center), ('vMinimum', np.floor(car_low)), ('vMaximum', np.ceil(car_high))]:
        values = [float(v) for v in region[key].split(',')]
        np.testing.assert_allclose(values, expected, atol=.01, err_msg=key)
    root = N.BSFadeNode()
    root.name = b'FleaCanopyDebris'
    root.flags = 14
    root.scale = 1
    root.rotation.set_identity()
    origin = make_node('CanopyCenter', -center)
    root.add_child(origin)
    for child in door.children:
        origin.add_child(child)
    donor = load(MESHES / 'patrol_car/patrol_car_door_left.nif').roots[0]
    collision = N.bhkCollisionObject()
    collision.target = root
    collision.flags = donor.collision_object.flags
    collision.body = box_body(donor.collision_object.body, 19., high - low)
    root.collision_object = collision
    model.roots = [root]
    path = FLEA / 'fusion_flea_canopy.nif'
    with path.open('wb') as output:
        model.write(output)
    prop = load(path).roots[0]
    pieces = [s for s in prop.tree() if isinstance(s, N.NiTriShape)]
    np.testing.assert_allclose(bounds(pieces, prop), (low-center, high-center), atol=.002)
    assert len(parts) == len(pieces) and prop.collision_object.target is prop


if __name__ == '__main__':
    build()
