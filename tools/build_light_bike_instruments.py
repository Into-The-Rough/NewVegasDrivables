"""Fit instruments to the light bikes: faces on the Shuriken's own three dials, a worn pod cluster on the Scrambler's bar."""
import argparse
import io
import json
import math
import subprocess
from pathlib import Path

import numpy as np
from build_boat02 import geometry, box
from build_fleet_instruments import MAXIMUM, basis_from_normal, kind
from build_fleet_instruments import properties as fleet_properties
from light_bike_dial_art import build as build_textures
from build_small_plane_cockpit import face
from build_vertibird_onebody import find, load, make_node
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
TEXTURES = ROOT/'mod/textures/drivables/light_bike_instruments'
#positions are in the steering node's space, inward points from the rider into the face.
#the shuriken dials sit on the glass of the three gauges modelled into its top yoke
#(measured: big glass radius 3.6, small 2.15, normal -0.619/0/0.785, apex 0.36 and 0.30)
SHURIKEN_NORMAL = (0.619, 0.0, -0.785)
BIKES = {
    'shuriken': dict(parent='SteerFL',
                     dials=[('Speed', (-1.4, 0.0, 9.67), SHURIKEN_NORMAL, 3.45, 0.44, False),
                            ('Fuel', (-3.76, -4.8, 7.71), SHURIKEN_NORMAL, 2.0, 0.38, False),
                            ('Condition', (-3.76, 4.8, 7.71), SHURIKEN_NORMAL, 2.0, 0.38, False)],
                     brackets=[]),
    'scrambler': dict(parent='SteerFL',
                      dials=[('Speed', (-5.5, 0.0, 13.0), (0.7, 0.0, -0.7), 3.2, 4.5, True),
                             ('Fuel', (-5.5, 7.6, 11.6), (0.7, 0.0, -0.7), 2.0, 3.5, True)],
                      brackets=[((-5.5, 0.0, 10.4), (1.3, 1.6, 1.5)), ((-5.5, 7.6, 10.2), (1.0, 1.2, 1.0))]),
}


def properties(texture, decal=False):
    props = fleet_properties(texture, decal)
    shader = next(p for p in props if isinstance(p, N.BSShaderPPLightingProperty))
    for i in (0, 1):
        shader.texture_set.textures[i] = shader.texture_set.textures[i].replace(b'road_instruments', b'light_bike_instruments')
    return props


def casing(name, radius, depth):
    points = [(x, -radius*math.sin(i*math.tau/48), radius*math.cos(i*math.tau/48)) for x in (0, depth) for i in range(48)]
    triangles = []
    for i in range(48):
        j = (i+1) % 48
        triangles.extend([(i, j+48, i+48), (i, j, j+48)])
    return geometry(name, points, triangles, properties('housing_worn'))


def mount(parent, name, centre, basis):
    node = make_node(name, centre)
    for i in range(3):
        for j in range(3):
            setattr(node.rotation, f'm_{i+1}{j+1}', float(basis[i, j]))
    parent.add_child(node)
    return node


#a housed pod stands on its own casing, a bare dial lies on glass the bike already models:
#depth is then the lift from the glass centre to just above its dome
def pod(parent, bike, name, centre, inward, radius, depth, housed=True):
    prefix = 'Road'+bike+'_'+name
    basis = basis_from_normal(inward)
    if not housed:
        centre = np.asarray(centre, dtype=float)-basis[0]*depth
    node = mount(parent, prefix+'Mount', centre, basis)
    if housed:
        node.add_child(face(prefix+'Rim', radius*1.08, properties('housing_worn')))
        node.add_child(casing(prefix+'Housing', radius*1.08, depth))
        back = face(prefix+'Back', radius*1.08, properties('housing_worn'))
        back.translation.x = depth
        back.rotation.m_11 = back.rotation.m_22 = -1
        node.add_child(back)
    surface = face(prefix+'Face', radius, properties(kind(name).lower()+'_worn', False))
    surface.translation.x = -.015
    node.add_child(surface)
    pivot = make_node(prefix, (0, 0, 0))
    pivot.flags |= 1
    pivot.add_child(geometry(prefix+'Needle', [(-.05, -radius*.022, -radius*.08), (-.05, 0, radius*.86),
                                               (-.05, radius*.022, -radius*.08)], [(0, 1, 2)], properties('needle')))
    node.add_child(pivot)
    return dict(node=prefix, reading=kind(name), maximum=MAXIMUM[kind(name)], start=-135.0, sweep=270.0,
                units='kMph', centre=list(map(float, centre)), inward=list(map(float, inward)),
                radius=float(radius), depth=float(depth), housed=housed)


def install(root, bike):
    if find(root, 'Road'+bike+'_Speed'):
        return None
    spec = BIKES[bike]
    parent = find(root, spec['parent'])
    assert parent is not None, (bike, spec['parent'])
    result = [pod(parent, bike, *dial) for dial in spec['dials']]
    for i, (centre, half) in enumerate(spec['brackets']):
        parent.add_child(box(f'Road{bike}_Bracket{i}', centre, half, properties('housing_worn')))
    return result


def header(rigs):
    lines = []
    for bike, dials in rigs.items():
        lines.append('\t\t{ "'+bike+'", {')
        for d in dials:
            lines.append('\t\t\t{ "%s", k%s, %.7ff, %.7ff, %.7ff, DashboardPolicy::%s, {}, 0 },'
                         % (d['node'], d['reading'], d['maximum'], d['start'], d['sweep'], d['units']))
        lines.append('\t\t} },')
    return '\n'.join(lines)+'\n'


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--output', type=Path, default=ROOT/'mod/meshes/drivables')
    parser.add_argument('--manifest', type=Path, default=ROOT/'tools/light_bike_instrument_calibration.json')
    args = parser.parse_args()
    build_textures(TEXTURES)
    rigs = json.loads(args.manifest.read_text()) if args.manifest.exists() else {}
    for bike in BIKES:
        path = ROOT/f'mod/meshes/drivables/{bike}/{bike}_onebody.nif'
        model = load(path)
        fitted = install(model.roots[0], bike)
        if fitted is not None:
            rigs[bike] = fitted
        out = args.output/bike/f'{bike}_onebody.nif'
        out.parent.mkdir(parents=True, exist_ok=True)
        stream = io.BytesIO()
        model.write(stream)
        out.write_bytes(stream.getvalue())
        print(bike, 'installed' if fitted else 'already fitted', flush=True)
    args.manifest.write_text(json.dumps(rigs, indent=2)+'\n')
    (ROOT/'drivables/LightBikeInstrumentRig.inl').write_text(header(rigs))
    formatter = Path.home()/'.local/share/clangfmt/bin/clang-format'
    style = next((d/'.clang-format' for d in (ROOT, *ROOT.parents) if (d/'.clang-format').is_file()), None)
    if formatter.is_file() and style:
        subprocess.run([str(formatter), '-i', f'--style=file:{style}',
                        str(ROOT/'drivables/LightBikeInstrumentRig.inl')], check=False)


if __name__ == '__main__':
    main()
