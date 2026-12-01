#!/usr/bin/env python3
"""Skin road tyres with wheel-local rigs, keeping each measured rim rigid."""

import argparse
import fnmatch
import json
import math
import os
import sys

if os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

from pyffi.formats.nif import NifFormat
from build_truck_puncture import ROOT, load, world_map, local_points, rig_wheel, unique, validate_wheel
from split_corvega_hood import make_node

#the cutoff encloses the outer metal ring in the textured wheel, not just its hub,
#a per-wheel mapping serves a vehicle whose axles carry different wheels
SPECS = {
    'go_kart': ('{wheel}', 0.60),
    'buggy': ('{wheel}Wheels', 0.615),
    'buggy_736': ('{wheel}Chassis', 0.745),
    'corvega': ('{wheel}Body', 0.65),
    'death_car': ('DeathCar{wheel}', 0.61),
    'highwayman': ('Highwayman{wheel}', 0.63),
    'hotrod': ('{wheel}', 0.61),
    'old_rusty_car': ('{wheel}_Detail', 0.58),
    'patrol_car': ('{wheel}_Detail', 0.58),
    'truck_flatbed': ('{wheel}_Tire', None),
    'truck_army': ('{wheel}_Tire', None),
    'truck_fire': ('{wheel}_Tire', None),
    #donor motorcycle wheels: metal rim to 0.525, rubber from 0.825, cart tyres: dark hub to 0.55, rubber from 0.80
    #wire wheel: rim metal to 0.65 of the radius, rubber from 0.70
    'formula': ('{wheel}', 0.68),
    #bicycle wire wheel: rim walls to 0.92 of the radius, rubber tube from 0.96, the one unit tube
    #carries its own bulge, pinch and flop so a flat still reads at that size
    'bicycle': ('{wheel}_Geometry', 0.93, (1.0, 0.5, 0.5, 2.0)),
    #bmx: chrome rim flange to 0.82 of the radius, the fat tyre's rubber clear of it from 0.83. a tyre as wide as its
    #wall is tall goes flat as a car's does, the thin tube's shape swells it to twice its width
    'bmx': ('{wheel}_Geometry', 0.83),
    'motorcycle': ('Moto_Wheel_*', 0.55),
    #separate shuriken rims end at 16.276/14.684 units; scrambler metal ends at 15.49
    'shuriken': ('shuriken_{wheel}_6', {'WheelFL': 0.718, 'WheelRL': 0.647}),
    'scrambler': ('scrambler_{wheel}_0', 0.73),
    'motor_chariot': ('{wheel}_*', {'WheelFL': 0.55, 'WheelFR': 0.55, 'WheelRL': 0.55, 'WheelRR': 0.55,
                                    'WheelR2L': 0.60, 'WheelR2R': 0.60}),
}
WHEELS = ('WheelFL', 'WheelFR', 'WheelRL', 'WheelRR', 'WheelR2L', 'WheelR2R')


def selected(root, vehicle):
    pattern, fractions, *flat_shape = SPECS[vehicle]
    flat_shape = flat_shape[0] if flat_shape else None
    nodes = {b.name: b for b in root.tree() if isinstance(b, NifFormat.NiNode)}
    #the tandem rear pair exists only on the vehicles that carry it
    wheels = [name for name in WHEELS if name.encode() in nodes]
    rigged = 0
    for name in wheels:
        wheel = nodes[name.encode()]
        wanted = pattern.format(wheel=name)
        shapes = [b for b in wheel.tree() if isinstance(b, NifFormat.NiTriShape)
                  and fnmatch.fnmatchcase(b.name.decode(), wanted)]
        #a two-wheeler keeps empty right-hand wheel nodes, only a node with a tyre is rigged
        if not shapes and not any(isinstance(b, NifFormat.NiTriShape) for b in wheel.tree()):
            continue
        if len(shapes) != 1:
            raise ValueError(f'{vehicle}/{name}: expected one tyre shape')
        rigged += 1
        fraction = fractions[name] if isinstance(fractions, dict) else fractions
        prefix = 'DrvTyreFL' if vehicle in ('truck_flatbed', 'truck_army', 'truck_fire') and name == 'WheelFL' else 'DrvTyre'
        yield wheel, shapes[0], fraction, prefix, flat_shape
    if not rigged:
        raise ValueError(f'{vehicle}: no wheel carries a tyre shape')


def process(vehicle, check=False):
    path = ROOT / f'mod/meshes/drivables/{vehicle}/{vehicle}_onebody.nif'
    data = load(path)
    root = data.roots[0]
    changed = False
    for wheel, shape, fraction, prefix, flat_shape in selected(root, vehicle):
        if not any(getattr(child, 'name', None) == b'DrvWheelRest' for child in wheel.children):
            if check:
                raise ValueError(f'{vehicle}/{wheel.name.decode()}: missing wheel rest')
            wheel.add_child(make_node('DrvWheelRest', wheel.translation.as_tuple()))
            changed = True
        if shape.skin_instance:
            validate_wheel(wheel, shape, prefix)
        elif check:
            raise ValueError(f'{vehicle}/{wheel.name.decode()}: missing skin')
        else:
            points = local_points(shape, wheel, world_map(root))
            radius = max(math.hypot(p[0], p[2]) for p in points)
            #all six truck tyres share the approved front tyre's bead; rear hub detail protrudes
            bead = radius * fraction if fraction else unique(root, b'DrvTyreFLRest').translation.y
            rig_wheel(root, wheel, shape, bead, prefix, flat_shape)
            changed = True
    if changed:
        with path.open('wb') as stream:
            data.write(stream)
        root = load(path).roots[0]
    return [validate_wheel(wheel, shape, prefix)
            for wheel, shape, fraction, prefix, _flat in selected(root, vehicle)]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('vehicles', nargs='*', choices=tuple(SPECS))
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    print(json.dumps({car: process(car, args.check) for car in args.vehicles or SPECS}, indent=2))


if __name__ == '__main__':
    main()
