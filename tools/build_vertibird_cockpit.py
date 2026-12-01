"""Fit a pilot station inside the vanilla Vertibird canopy."""
import argparse
from pathlib import Path
import subprocess
import numpy as np
from build_boat02 import box, geometry
from build_vertibird_onebody import load, find, make_node, NifFormat as N
from build_small_plane_cockpit import face, properties
from build_interceptor_glass import set_glass_material

ROOT = Path(__file__).resolve().parents[1]
MODEL = ROOT / 'mod/meshes/drivables/vertibird/vertibird_onebody.nif'
GLASS_DIFFUSE = 'textures\\drivables\\vertibird\\cockpit_glass_tinted_d.dds'
CABIN_STATIONS = [(-24, 128, 60, 322), (30.8, 136, 62.6, 306.2),
                  (64.1, 126, 77.6, 284), (89.6, 117, 84.8, 268.6),
                  (110.6, 106, 87.4, 254.5), (132.1, 99, 89.3, 236.5),
                  (146.1, 96, 91, 223.4), (155.1, 94.3, 94.3, 198.4)]
WINDOW_TRIANGLES = tuple(range(1031, 1039)) + tuple(range(1053, 1061))


def cabin_shell(props):
    vertices, faces = [], []
    def panel(points, inward):
        points = np.array(list(dict.fromkeys(map(tuple, points))), dtype=float)
        if len(points) < 3:
            return
        if np.dot(np.cross(points[1]-points[0], points[2]-points[0]), inward) < 0:
            points = points[::-1]
        start = len(vertices)
        vertices.extend(points)
        faces.extend((start, start+i, start+i+1) for i in range(1, len(points)-1))
    for a, b in zip(CABIN_STATIONS, CABIN_STATIONS[1:]):
        ax, aw, ay, az = a
        bx, bw, by, bz = b
        panel([(ax,-aw,165),(ax,aw,165),(bx,bw,165),(bx,-bw,165)], (0,0,1))
        for sign in (-1, 1):
            low_a, low_b = (ax,sign*aw,165), (bx,sign*bw,165)
            mid_a, mid_b = (ax,sign*aw,min(215,az)), (bx,sign*bw,min(215,bz))
            high_a, high_b = (ax,sign*ay,az), (bx,sign*by,bz)
            panel([low_a,low_b,mid_b,mid_a], (0,-sign,0))
            if az > 215:
                panel([mid_a,mid_b,high_b,high_a], (0,-sign,0))
    panel([(-24,-128,165),(-24,128,165),(-24,128,215),(-24,60,322),
           (-24,0,328),(-24,-60,322),(-24,-128,215)], (1,0,0))
    panel([(155.1,-94.3,165),(155.1,94.3,165),
           (155.1,94.3,198.4),(155.1,-94.3,198.4)], (-1,0,0))
    return geometry('VertibirdCabinShell', vertices, faces, props)


def write_glass_texture(black=False):
    source = ROOT / 'mod/textures/drivables/vehicle_windshield_d.dds'
    target = ROOT / 'mod' / GLASS_DIFFUSE.replace('\\', '/')
    target.parent.mkdir(parents=True, exist_ok=True)
    pixels = (['-size', '256x256', 'xc:black', '-alpha', 'opaque'] if black else
              [str(source) + '[0]', '-channel', 'RGB', '-evaluate', 'Multiply', '.35',
               '+channel', '-channel', 'A', '-evaluate', 'Set', str(180 / 255 * 100) + '%', '+channel'])
    subprocess.run(['convert', *pixels, '-define', 'dds:compression=dxt5', str(target)], check=True)


def install_glass_material(data):
    write_glass_texture()
    for side in 'LR':
        pane = find(data.roots[0], 'VertibirdGlass' + side)
        assert pane, 'cockpit pane missing: ' + side
        set_glass_material(pane, data)
        shader = next(p for p in pane.properties if isinstance(p, N.BSShaderPPLightingProperty))
        shader.texture_set.textures[0] = GLASS_DIFFUSE.encode()


def install(data):
    from build_vertibird_instruments import install as instruments
    root = data.roots[0]
    if find(root, 'VertibirdCockpit'):
        install_glass_material(data)
        instruments(root)
        return
    frame = find(root, 'RotControl')
    cockpit = make_node('VertibirdCockpit', (0, 0, 0))
    frame.add_child(cockpit, front=True)
    shell = find(root, 'ModelSwapNode:1')
    vertices = np.array([v.as_list()+[1] for v in shell.data.vertices])
    world = (vertices @ np.array(shell.get_transform(frame).as_list()))[:, :3]
    triangles = np.array(list(shell.data.get_triangles()))
    assert len(triangles) > max(WINDOW_TRIANGLES)
    assert np.all(world[triangles[list(WINDOW_TRIANGLES)], 0] > 60)
    for side, indices in [('R', WINDOW_TRIANGLES[:8]), ('L', WINDOW_TRIANGLES[8:])]:
        selected = triangles[list(indices)]
        used = sorted(set(selected.flatten()))
        mapping = {old: new for new, old in enumerate(used)}
        pane = geometry('VertibirdGlass'+side, world[used],
            [[mapping[int(i)] for i in tri] for tri in selected], [])
        cockpit.add_child(pane)
    install_glass_material(data)
    keep = [tri for i, tri in enumerate(triangles.tolist()) if i not in WINDOW_TRIANGLES]
    shell.data.set_triangles(keep)
    for name in ('ModelSwapNode:0', 'ModelSwapNode:1'):
        shape = find(root, name)
        matrix = np.array(shape.get_transform(frame).as_list())
        points = (np.array([v.as_list()+[1] for v in shape.data.vertices]) @ matrix)[:, :3]
        faces = np.array(list(shape.data.get_triangles()))
        centre = points[faces].mean(axis=1)
        sill = np.interp(centre[:,0], [p[0] for p in CABIN_STATIONS],
                         [p[3] for p in CABIN_STATIONS])
        selected = faces[(centre[:,0] > -30) & (centre[:,0] < 190) & (centre[:,2] >= sill-.5)]
        used = sorted(set(selected.flatten()))
        mapping = {old: new for new, old in enumerate(used)}
        lining = geometry('VertibirdLining'+name[-1], points[used],
            [[mapping[int(i)] for i in tri[::-1]] for tri in selected], list(shape.properties))
        for uv, index in zip(lining.data.uv_sets[0], used):
            uv.u, uv.v = shape.data.uv_sets[0][index].as_list()
        lining.update_tangent_space()
        cockpit.add_child(lining)
    donor = load(ROOT/'mod/meshes/drivables/boat02/boat02_onebody.nif')
    props = list(find(donor.roots[0], 'BoatSeat').properties)
    cockpit.add_child(cabin_shell(props))
    for name, centre, half in [
        ('PilotSeat', (45, 65, 198), (19, 17, 5)),
        ('PilotBack', (27, 65, 225), (4, 17, 23)),
        ('Panel', (115, 65, 224), (3, 25, 10)),
        ('ControlColumn', (103, 65, 199), (2, 2, 26)),
        ('Yoke', (103, 65, 224), (2, 28, 2)),
        ('PedalL', (70, 82.5, 165), (8, 5, 1.5)),
        ('PedalR', (70, 47.5, 165), (8, 5, 1.5))]:
        cockpit.add_child(box('Vertibird'+name, centre, half, props))
    for index, name in enumerate(('speed', 'height', 'heading', 'climb')):
        dial = face('VertibirdFace'+name.title(), 5, properties(props, name, False))
        dial.translation.x, dial.translation.y, dial.translation.z = 111.8, 83-index*12, 226
        cockpit.add_child(dial)
        needle = geometry('VertibirdNeedle'+name.title(),
            [(111.6, 82.8-index*12, 225), (111.6, 83-index*12, 230),
             (111.6, 83.2-index*12, 225)], [(0, 1, 2)], properties(props, 'needle', False))
        cockpit.add_child(needle)
    cockpit.add_child(make_node('VertibirdPilotAnchor', (45, 65, 134.8)))
    instruments(root)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--source', type=Path, default=MODEL)
    parser.add_argument('--output', type=Path, default=MODEL)
    parser.add_argument('--glass-only', action='store_true')
    parser.add_argument('--black-glass', action='store_true', help='write an opaque black test texture for both variants')
    args = parser.parse_args()
    if args.black_glass:
        write_glass_texture(True)
        return
    data = load(args.source)
    install_glass_material(data) if args.glass_only else install(data)
    with args.output.open('wb') as stream:
        data.write(stream)


if __name__ == '__main__':
    main()
