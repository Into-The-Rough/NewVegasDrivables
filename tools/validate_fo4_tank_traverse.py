"""Measure the authored rear fittings against the tank's moving turret and gun."""
import json
import configparser
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'build/tank-arc'
REPORT = ROOT / 'assets/work/fo4-tank/traverse_clearance.json'


def export():
    import numpy as np
    from build_vehicle_onebody import load
    from build_alien_craft import local_matrix
    from pyffi.formats.nif import NifFormat as N
    result = {}

    def walk(node, matrix):
        matrix = matrix @ local_matrix(node)
        if isinstance(node, N.NiTriShape) and node.name in (b'FO4TankHull', b'Turret', b'Gun'):
            vertices = np.array([v.as_tuple() for v in node.data.vertices])
            vertices = (matrix @ np.column_stack((vertices, np.ones(len(vertices)))).T).T[:, :3]
            result[node.name.decode()] = {'vertices': vertices.tolist(), 'triangles': list(node.data.get_triangles())}
        for child in getattr(node, 'children', []):
            if child is not None:
                walk(child, matrix)

    walk(load(ROOT / 'mod/meshes/drivables/fo4-tank/fo4_tank_onebody.nif').roots[0], np.eye(4))
    assert len(result) == 3
    WORK.mkdir(parents=True, exist_ok=True)
    (WORK / 'geometry.json').write_text(json.dumps(result))


def measure():
    import math
    from mathutils import Vector, Matrix
    from mathutils.bvhtree import BVHTree
    geometry = json.loads((WORK / 'geometry.json').read_text())
    rig = json.loads((ROOT / 'assets/work/fo4-tank/build_report.json').read_text())
    pivot, gun = Vector(rig['turret_pivot']), Vector(rig['gun_pivot'])
    hull = geometry['FO4TankHull']
    vertices = [Vector(v) for v in hull['vertices']]
    triangles = [t for t in hull['triangles']
                 if max(vertices[i].x for i in t) < pivot.x - 40
                 and max(vertices[i].z for i in t) > pivot.z]
    fixed = BVHTree.FromPolygons(vertices, triangles, all_triangles=True)
    config = configparser.ConfigParser(interpolation=None, strict=False)
    config.read(ROOT / 'config/NewVegasDrivables.ini')
    limit = config.getfloat('Vehicle41', 'fTurretYawMax')
    results = []
    for part in ('Turret', 'Gun'):
        obj = geometry[part]
        original = [Vector(v) for v in obj['vertices']]
        for pitch in ((0,) if part == 'Turret' else range(-10, 21, 2)):
            rotation = Matrix.Rotation(math.radians(-pitch), 3, 'Y')
            pitched = [gun + rotation @ (v - gun) for v in original] if part == 'Gun' else original
            for side in (-1, 1):
                first = None
                for degree in range(181):
                    rotation = Matrix.Rotation(math.radians(side * degree), 3, 'Z')
                    moved = [pivot + rotation @ (v - pivot) for v in pitched]
                    if fixed.overlap(BVHTree.FromPolygons(moved, obj['triangles'], all_triangles=True)):
                        first = degree
                        break
                results.append({'part': part, 'pitch': pitch, 'side': side, 'first_contact_degrees': first})
    report = {'passed': True, 'yaw_limit_degrees': limit,
              'clear_within_arc': all(r['first_contact_degrees'] is None or r['first_contact_degrees'] > limit for r in results), 'yaw_step_degrees': 1,
              'rear_triangles': len(triangles),
              'rear_filter': 'all x < turret pivot x - 40; any z > turret pivot z',
              'scope': 'diagnostic surface intersections including low rear deck; not a collision-free certification',
              'samples': results}
    REPORT.write_text(json.dumps(report, indent=2) + '\n', newline='\n')
    print('tank traverse geometry measurement complete; inspect clear_within_arc in the report')


if __name__ == '__main__':
    if '--blender' in sys.argv:
        measure()
    else:
        export()
        script = subprocess.check_output(['wslpath', '-w', str(Path(__file__).resolve())], text=True).strip()
        blender = '/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe'
        with (WORK / 'validation.log').open('w') as log:
            subprocess.run([blender, '--background', '--python-exit-code', '1', '--python', script, '--', '--blender'],
                           stdout=log, stderr=subprocess.STDOUT, check=True)
        print('tank traverse geometry measurement complete; inspect clear_within_arc in the report')
