import os
from pathlib import Path
import sys

if os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

import add_tire_fx_nodes
import build_phys_proxy
import build_vehicle_onebody
import build_fleet_punctures
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]


def add_brush_collision(path):
    data = build_vehicle_onebody.load(path)
    body = data.roots[0].collision_object.body
    assert isinstance(body.shape, N.bhkConvexVerticesShape)
    brush = N.bhkCapsuleShape()
    brush.material.material = N.Fallout3HavokMaterial.MATRUBBERBALL
    brush.radius = brush.radius_1 = brush.radius_2 = 8.0 / 7.0
    for point, side in ((brush.first_point, -58.0), (brush.second_point, 58.0)):
        point.x, point.y, point.z = 119.0 / 7.0, side / 7.0, 9.0 / 7.0
    #the round brush shares the chassis body; its envelope is unchanged by axial rotation
    compound = N.bhkListShape()
    compound.material.material = body.shape.material.material
    compound.add_shape(body.shape)
    compound.add_shape(brush)
    body.shape = compound
    with path.open('wb') as stream:
        data.write(stream)


def main():
    name = 'street_cleaner'
    add_tire_fx_nodes.TARGETS[name] = (Path('mod/meshes/drivables/street_cleaner/skeleton.nif'), ('FL', 'FR', 'RL', 'RR'), 10.0)
    add_tire_fx_nodes.process_target(name, False, None)
    build_phys_proxy.build(name, '', False, True, 600, 10, 0, 0, 0, '', False)
    build_vehicle_onebody.SPECS[name] = (600, 50)
    build_vehicle_onebody.build(name)
    build_fleet_punctures.SPECS[name] = ('{wheel}', 0.65, (3.0, 1.0, 1.0, 3.0))
    build_fleet_punctures.process(name)
    build_fleet_punctures.process(name, True)
    add_brush_collision(ROOT / 'mod/meshes/drivables/street_cleaner/street_cleaner_onebody.nif')


if __name__ == '__main__':
    main()
