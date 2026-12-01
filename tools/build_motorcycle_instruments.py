"""Drive the motorcycle's original needles against its original printed scales."""
import argparse
import math
from pathlib import Path

import numpy as np
from build_vertibird_onebody import load, find, make_node
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
MODELS = ('motorcycle_onebody.nif',)
PREFIX = 'MotorcycleDial'
TICKS = {
    'Speed': [(344.727, 165.727), (328.559, 146.647), (318.800, 120.675),
              (318.718, 92.487), (326.838, 65.162), (343.485, 41.727),
              (366.450, 25.075), (393.886, 16.371), (420.784, 16.270),
              (447.675, 25.175), (469.970, 42.515), (487.344, 65.906),
              (494.647, 92.912), (494.450, 121.850), (484.103, 147.552),
              (467.667, 167.333)],
    'Tach': [(241.774, 181.452), (198.556, 193.167), (153.725, 180.675),
             (121.850, 147.750), (111.054, 104.432), (123.978, 60.717),
             (155.681, 28.872), (199.571, 17.673), (243.512, 30.140)],
    'Fuel': [(155, 238), (181.5, 234), (208, 238)],
}
STEP = {'Speed': 10, 'Tach': 1000, 'Fuel': .5}


def points(shape, relative, root=None):
    matrix = np.array(shape.get_transform(root or relative).as_list())
    if root:
        matrix = matrix@np.linalg.inv(np.array(relative.get_transform(root).as_list()))
    return np.array([v.as_list() for v in shape.data.vertices])@matrix[:3, :3]+matrix[3, :3]


def tip(root, name):
    gauge = find(root, 'Gauge'+name)
    shape = find(root, '70_gauge_'+name.lower()+'_')
    vertices = points(shape, gauge)
    radius = np.linalg.norm(vertices[:, 1:], axis=1)
    return vertices[radius > radius.max()*.97].mean(0)


def tick_point(root, name, pixel):
    shape = find(root, '70_LightReflectors_Left_Turn_Lamp')
    vertices = points(shape, find(root, 'Gauge'+name), root)
    uv = np.array([p.as_list() for p in shape.data.uv_sets[0]])*512
    hits = []
    for triangle in shape.data.get_triangles():
        ids = list(triangle)
        matrix = np.vstack((uv[ids].T, np.ones(3)))
        if abs(np.linalg.det(matrix)) < 1e-7:
            continue
        weights = np.linalg.solve(matrix, (*pixel, 1))
        if weights.min() >= -1e-6:
            hits.append(weights@vertices[ids])
    assert hits, (name, pixel)
    return min(hits, key=lambda p: p[0])


def calibration(root):
    result = {}
    for name, pixels in TICKS.items():
        needle = tip(root, name)
        rest = math.atan2(-needle[1], needle[2])
        positions = [tick_point(root, name, p) for p in pixels]
        angles = np.unwrap([math.atan2(-p[1], p[2]) for p in positions])
        offsets = np.degrees(angles-rest)
        assert np.all(np.diff(offsets) > 0)
        result[name] = [(i*STEP[name], float(a)) for i, a in enumerate(offsets)]
    return result


def install(root):
    for name in TICKS:
        gauge = find(root, 'Gauge'+name)
        if find(root, PREFIX+name):
            continue
        pivot = make_node(PREFIX+name, (0, 0, 0))
        pivot.flags |= 1
        children = list(gauge.children)
        assert children and all(isinstance(n, N.NiTriBasedGeom) for n in children)
        for child in children:
            gauge.remove_child(child)
            pivot.add_child(child)
        gauge.add_child(pivot)


def header(marks):
    lines = ['\t\t{ "motorcycle", {']
    for name, reading in [('Speed', 'kSpeed'), ('Tach', 'kRpm'), ('Fuel', 'kFuel')]:
        rows = marks[name]
        values = ', '.join('{ %.6ff, %.6ff }' % p for p in rows)
        lines.append('\t\t\t{ "%s%s", %s, %g, 0, 0, DashboardPolicy::kMph, { %s }, %d },'
                     % (PREFIX, name, reading, rows[-1][0], values, len(rows)))
    return '\n'.join(lines+['\t\t} },', ''])


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--source', type=Path, default=ROOT/'mod/meshes/drivables/motorcycle')
    parser.add_argument('--output', type=Path, default=ROOT/'mod/meshes/drivables/motorcycle')
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    for name in MODELS:
        data = load(args.source/name)
        marks = calibration(data.roots[0])
        if name == MODELS[0]:
            (ROOT/'drivables/MotorcycleInstrumentRig.inl').write_text(header(marks))
        install(data.roots[0])
        with (args.output/name).open('wb') as stream:
            data.write(stream)
        print(name, marks)


if __name__ == '__main__':
    main()
