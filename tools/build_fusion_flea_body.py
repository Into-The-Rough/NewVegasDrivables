"""Author the Fusion Flea's shell in vehicle coordinates (+X forward, +Y left)."""

import argparse
from collections import defaultdict
from pathlib import Path

import numpy as np
from build_balloon import N, material, shape
from build_boat02 import geometry
from build_fleet_instruments import properties as road_instrument_material
from build_fusion_flea_finish import TILES
from build_fusion_flea_finish import main as paint_textures
from build_vertibird_onebody import load, make_node
from scipy.interpolate import PchipInterpolator, make_interp_spline

ROOT = Path(__file__).resolve().parents[1]
TEX = "textures\\drivables\\fusion_flea\\"
STATIONS = np.array(
    [
        (-139, 1, 43, 46),
        (-134, 11, 37, 55),
        (-110, 29, 26, 71),
        (-85, 39, 19, 82),
        (-61, 44, 15, 86),
        (-30, 46.5, 13, 86),
        (0, 46.5, 12, 84),
        (34, 44, 13, 84),
        (63, 40, 14, 85),
        (81, 38, 16, 83),
        (108, 36.5, 18, 69),
        (128, 26, 23, 53),
        (139, 9, 27, 38),
        (140, 0.7, 31, 33),
    ]
)
WIDTH, LOW, HIGH = [PchipInterpolator(STATIONS[:, 0], col) for col in STATIONS[:, 1:].T]
REAR_HINGE, WINDSCREEN = -63.0, 79.0
TAU = 2 * np.pi
DIALS = (("speed", "Speed", 0, 7.0), ("rpm", "Rpm", 16.8, 5.3), ("coolant", "Fuel", -16.8, 5.3))
TILT = np.radians(20)
DIAL_BASIS = np.array([[np.cos(TILT), 0, -np.sin(TILT)], [0, 1, 0], [np.sin(TILT), 0, np.cos(TILT)]])


def opening(x):
    fraction = np.clip((x - REAR_HINGE) / (WINDSCREEN - REAR_HINGE), 0, 1)
    return np.maximum(0, np.sin(np.pi * fraction)) ** 0.60


def surface(x, a):
    x, a = np.broadcast_arrays(x, a)
    half = (HIGH(x) - LOW(x)) / 2
    return np.stack((x, WIDTH(x) * np.sin(a), LOW(x) + half * (1 + np.cos(a))), axis=-1)


def canopy(x, angle):
    size = opening(x)
    edge = surface(x, 1.23 * size)
    x, angle = np.broadcast_arrays(x, angle)
    return np.stack(
        (x, -edge[..., 1] * np.cos(angle), edge[..., 2] + size * 59 * np.sin(angle) ** 0.88), axis=-1
    )


class Bodywork:
    def __init__(self):
        self.layers = defaultdict(list)

    def grid(self, group, tile, pos, flip=False, uv=None):
        nr, nc = pos.shape[:2]
        normal = np.cross(np.gradient(pos, axis=0), np.gradient(pos, axis=1))
        if flip:
            normal *= -1
        if np.allclose(pos[:, 0], pos[:, -1], atol=0.0001):
            normal[:, 0] = normal[:, -1] = (normal[:, 0] + normal[:, -1]) * 0.5
        length = np.linalg.norm(normal, axis=2)[..., None]
        if np.min(length) < 1e-12:
            raise ValueError((group, "degenerate grid", np.min(length)))
        normal /= length
        if uv is None:
            u, v = np.meshgrid(np.linspace(0, 1, nr), np.linspace(0, 1, nc), indexing="ij")
            uv = np.stack((u, v), axis=-1)
        if tile is not None:
            slot = TILES.index(tile)
            uv = (np.array((slot % 4, slot // 4)) + 0.025 + 0.95 * uv) / 4
        idx = np.arange(nr * nc).reshape(nr, nc)
        a, b, c, d = idx[:-1, :-1], idx[1:, :-1], idx[1:, 1:], idx[:-1, 1:]
        faces = np.concatenate(
            (np.stack((a, b, c), axis=-1).reshape(-1, 3), np.stack((a, c, d), axis=-1).reshape(-1, 3))
        )
        if flip:
            faces = faces[:, ::-1]
        self.layers[group].append((pos.reshape(-1, 3), normal.reshape(-1, 3), uv.reshape(-1, 2), faces))

    def tube(self, group, tile, points, radius, sides=8):
        p = np.array(points, dtype=float)
        axis = np.gradient(p, axis=0)
        axis /= np.linalg.norm(axis, axis=1)[:, None]
        last = np.eye(3)[np.argmin(abs(axis[0]))]
        rings = []
        angles = np.linspace(0, TAU, sides + 1)
        for center, tangent in zip(p, axis):
            side = last - np.dot(last, tangent) * tangent
            side /= np.linalg.norm(side)
            up = np.cross(tangent, side)
            rings.append(center + radius * (np.outer(np.cos(angles), side) + np.outer(np.sin(angles), up)))
            last = side
        if np.linalg.norm(p[0] - p[-1]) > 1e-3:
            rings = [
                p[0] + 0.002 * (rings[0] - p[0]) - axis[0] * radius * 0.35,
                *rings,
                p[-1] + 0.002 * (rings[-1] - p[-1]) + axis[-1] * radius * 0.35,
            ]
        self.grid(group, tile, np.array(rings), True)

    def spline(self, group, tile, controls, radius):
        p = np.array(controls, dtype=float)
        t = np.r_[0, np.cumsum(np.linalg.norm(np.diff(p, axis=0), axis=1))]
        curve = make_interp_spline(t, p, k=min(2, len(p) - 1))
        self.tube(group, tile, curve(np.linspace(0, t[-1], max(10, 2 * len(t) + 1))), radius)

    def oval(self, group, tile, center, dimensions, tilt=0):
        t, a = np.meshgrid(
            np.linspace(-np.pi / 2 + 0.008, np.pi / 2 - 0.008, 9), np.linspace(0, TAU, 21), indexing="ij"
        )
        p = np.stack((np.sin(t), np.cos(t) * np.sin(a), np.cos(t) * np.cos(a)), axis=-1)
        p *= dimensions
        if tilt:
            c, s = np.cos(tilt), np.sin(tilt)
            p = p @ np.array([[c, 0, -s], [0, 1, 0], [s, 0, c]]).T
        self.grid(group, tile, p + center)

    def export(self, model, canopy_pivot):
        root = make_node("FusionFleaShell", (0, 0, 0))
        basis = make_node("FleaHingeBasis", canopy_pivot)
        basis.rotation.m_22 = basis.rotation.m_33 = 0
        basis.rotation.m_23 = -1
        basis.rotation.m_32 = 1
        hatch = make_node("FleaCanopy", (0, 0, 0))
        counter = make_node("FleaCanopyRest", (0, 0, 0))
        counter.rotation = basis.rotation.get_transpose()
        model.roots = [root]
        root.add_child(basis)
        basis.add_child(hatch)
        hatch.add_child(counter)
        for name, parts in self.layers.items():
            pos, nrm, uv, tris = [], [], [], []
            index = 0
            for vertices, normals, uvs, faces in parts:
                pos.append(vertices)
                nrm.append(normals)
                uv.append(uvs)
                tris.append(faces + index)
                index += len(vertices)
            parent = counter if name.startswith("FleaCanopy") else root
            vertices = np.concatenate(pos)
            if parent is counter:
                vertices = vertices - canopy_pivot
            form = shape(
                name,
                vertices,
                np.concatenate(nrm),
                np.concatenate(uv),
                np.concatenate(tris),
                properties(name),
            )
            parent.add_child(form)
        return root


def properties(name):
    if name == "FleaCanopyGlass":
        old = load(ROOT / "mod/meshes/drivables/old_rusty_car/old_rusty_car_onebody.nif")
        pane = next(s for s in old.roots[0].tree() if getattr(s, "name", b"") == b"OldRustyGlass")
        props = [p for p in pane.properties if not isinstance(p, N.NiStencilProperty)]
        glass = next(p for p in props if isinstance(p, N.NiMaterialProperty))
        glass.alpha = 0.55
        shader = next(p for p in props if isinstance(p, N.BSShaderPPLightingProperty))
        shader.shader_flags_2.sf_2_z_buffer_write = 0
        return props
    stem = "enamel" if name == "FleaBodyEnamel" else "fittings"
    shader = N.BSShaderPPLightingProperty()
    shader.shader_type = N.BSShaderType.SHADERDEFAULT
    shader.shader_flags.sf_specular = name != "FleaGaugeFaces"
    shader.shader_flags.sf_remappable_textures = 1
    shader.shader_flags.sf_z_buffer_test = 1
    shader.shader_flags_2.sf_2_z_buffer_write = 1
    shader.texture_clamp_mode = 3
    tx = shader.texture_set = N.BSShaderTextureSet()
    tx.num_textures = 6
    tx.textures.update_size()
    tx.textures[0] = (TEX + stem + ".dds").encode()
    tx.textures[1] = (TEX + stem + "_n.dds").encode()
    mat = material("matte" if name in ("FleaCabin", "FleaGaugeFaces") else "metal")
    return [mat, shader]


def body(work):
    xs = np.unique(np.r_[np.linspace(-139, 140, 51), REAR_HINGE, WINDSCREEN])
    x, t = np.meshgrid(xs, np.linspace(0, 1, 41), indexing="ij")
    cut = 1.23 * opening(x)
    a = cut + (TAU - 2 * cut) * t
    uv = np.stack(((x + 139) / 279, a / TAU), axis=-1)
    work.grid("FleaBodyEnamel", None, surface(x, a), uv=uv)
    for where, sgn in [(-139, -1), (140, 1)]:
        work.oval(
            "FleaBodyTrim",
            "turquoise",
            (where, 0, (LOW(where) + HIGH(where)) / 2),
            (1.1, float(WIDTH(where)), float((HIGH(where) - LOW(where)) / 2)),
        )
    xs = np.linspace(REAR_HINGE + 0.03, WINDSCREEN - 0.03, 47)
    x, t = np.meshgrid(xs, np.linspace(-1, 1, 17), indexing="ij")
    edge = surface(x, 1.23 * opening(x))
    depth = np.minimum(np.clip((x - REAR_HINGE) / 14, 0, 1), np.clip((WINDSCREEN - x) / 9, 0, 1))
    floor = np.stack((x, t * edge[..., 1], edge[..., 2] - (1 - t**6) * depth * (edge[..., 2] - 21)), axis=-1)
    work.grid("FleaCabin", "well", floor)
    x, a = np.meshgrid(xs, np.linspace(0, np.pi, 21), indexing="ij")
    bubble = canopy(x, a)
    #backface culling draws the far pane before the near pane in one alpha pass
    work.grid("FleaCanopyGlass", None, bubble, flip=True)
    work.grid("FleaCanopyGlass", None, bubble)
    lip = np.concatenate([canopy(xs, 0), canopy(xs[::-1], np.pi), canopy(xs[:1], 0)])
    work.tube("FleaCanopyGasket", "rubber", lip, 1.55)
    work.tube("FleaCanopyRails", "chrome", lip + (0, 0, 0.75), 1.03)
    for fx, major in [(-37, 1.45), (56, 1.1)]:
        arch = canopy(fx, np.linspace(0, np.pi, 47))
        work.tube("FleaCanopyRails", "chrome", arch, major)
    for side in [-1, 1]:
        bx, ba = np.meshgrid(np.linspace(-91, -74, 9), np.linspace(1.1, 1.29, 6), indexing="ij")
        panel = surface(bx, side * ba)
        panel[..., 1] += 0.32 * side
        u = (bx + 91) / 17 if side < 0 else 1 - (bx + 91) / 17
        v = (ba - 1.1) / 0.19
        work.grid("FleaBodyTrim", "badge", panel, side < 0, uv=np.stack((u, 0.25 + 0.5 * v), axis=-1))
        door_points = [
            (-53, float(1.23 * opening(-53))),
            (-45, 0.81),
            (-34, 1.28),
            (-25, 1.68),
            (-8, 1.81),
            (33, 1.87),
            (53, 1.78),
            (62, 1.48),
            (68, 1.03),
            (69, float(1.23 * opening(69))),
        ]
        k = np.linspace(0, 1, len(door_points))
        x, a = make_interp_spline(k, np.array(door_points), k=2)(np.linspace(0, 1, 37)).T
        path = surface(x, side * a)
        path[:, 1] += 0.18 * side
        work.tube("FleaBodyTrim", "rubber", path, 0.76, 8)
        path[:, 1] += 0.36 * side
        path[:, 2] += 0.35
        work.tube("FleaBodyTrim", "chrome", path, 0.46, 8)
        x = np.array([-28, -26, -22, -17, -15])
        p = surface(x, side * 1.31)
        p[:, 1] += side * np.array([0, 2.2, 2.7, 2.3, 0])
        work.tube("FleaBodyTrim", "chrome", p, 1.1)
        for j in range(5):
            x = np.linspace(-99 + 5 * j, -96 + 5 * j, 10)
            a = np.linspace(0.29, 0.6, 10)
            p = surface(x, side * a) + (0, 0, 0.18)
            work.tube("FleaBodyTrim", "well", p, 0.72, 8)


def fenders(work):
    for side, suffix in [(1, "L"), (-1, "R")]:
        stations = np.array(
            [
                (-17, 1, 39, 40),
                (-5, 7, 33, 46),
                (19, 11.5, 29, 50),
                (43, 14.8, 27, 54),
                (66, 15.5, 26, 56),
                (89, 14.1, 27, 55),
                (102, 12.6, 30, 54),
                (106, 10.5, 33, 54),
            ]
        )
        x, a = np.meshgrid(np.linspace(-17, 106, 33), np.linspace(0, TAU, 25), indexing="ij")
        w, low, high = [PchipInterpolator(stations[:, 0], col)(x) for col in stations[:, 1:].T]
        y = side * 52 + w * np.sin(a)
        arch = np.sqrt(np.maximum(0, 23.5**2 - (x - 66) ** 2)) + 21
        low = np.maximum(low, arch)
        z = low + (high - low) * (0.5 + 0.5 * np.cos(a))
        work.grid("FleaFenders", "turquoise", np.stack((x, y, z), axis=-1))
        for dx, r, tile in [(105.5, 11.7, "rubber"), (107, 11.35, "chrome")]:
            ang = np.linspace(0, TAU, 33)
            work.tube(
                "FleaFenderTrim",
                tile,
                np.stack((ang * 0 + dx, 52 * side + r * np.sin(ang), 44 + r * np.cos(ang)), axis=-1),
                1.4,
            )
        rad, theta = np.meshgrid(np.linspace(0.02, 10.55, 6), np.linspace(0, TAU, 33), indexing="ij")
        pos = np.stack(
            (
                107.2 + 2.5 * np.cos(rad / 10.55 * np.pi / 2),
                52 * side + rad * np.cos(theta),
                44 + rad * np.sin(theta),
            ),
            axis=-1,
        )
        uv = np.stack(
            (0.5 + 0.49 * rad / 10.55 * np.cos(theta), 0.5 + 0.49 * rad / 10.55 * np.sin(theta)), axis=-1
        )
        work.grid("FleaLens" + suffix, "lens", pos, uv=uv)
        work.oval("FleaFenderTrim", "chrome", (91, side * 52, 54.7), (5.8, 3.6, 1.3))
        work.oval("FleaFenderTrim", "amber", (91, side * 52, 55.5), (4.9, 2.8, 2))
        work.oval("FleaFenderTrim", "red", (-15, side * 52, 40), (2, 3.3, 2.5))


def bumpers(work):
    front = [
        (90, -64, 34),
        (103, -65, 32),
        (123, -55, 30),
        (139, -30, 29),
        (145, -12, 29),
        (145, 12, 29),
        (139, 30, 29),
        (123, 55, 30),
        (103, 65, 32),
        (90, 64, 34),
    ]
    work.spline("FleaBumpers", "chrome", front, 1.7)
    work.spline(
        "FleaBumpers",
        "chrome",
        [
            (124, -51, 31),
            (128, -42, 41),
            (137, -26, 44),
            (143, 0, 44),
            (137, 26, 44),
            (128, 42, 41),
            (124, 51, 31),
        ],
        1.25,
    )
    for side in (-1, 1):
        work.spline(
            "FleaBumpers", "steel", [(115, side * 26, 29), (120, side * 41, 29), (124, side * 51, 31)], 1.9
        )
        work.spline(
            "FleaBumpers",
            "chrome",
            [(-64, side * 42, 44), (-94, side * 44, 45), (-134, side * 31, 49), (-147, side * 13, 51)],
            1.7,
        )
        work.spline(
            "FleaBumpers",
            "chrome",
            [(-75, side * 34, 66), (-97, side * 37, 74), (-126, side * 31, 75), (-143, side * 15, 73)],
            1.4,
        )
        work.spline(
            "FleaBumpers",
            "chrome",
            [(-144, side * 15, 51), (-139, side * 19, 59), (-134, side * 23, 74)],
            1.2,
        )
    work.spline("FleaBumpers", "chrome", [(-147, -14, 51), (-149, 0, 51), (-147, 14, 51)], 1.7)
    work.spline("FleaBumpers", "chrome", [(-143, -15, 73), (-146, 0, 73), (-143, 15, 73)], 1.4)
    for side in (-1, 1):
        work.oval("FleaBodyTrim", "chrome", (-123, side * 19, 51), (4.7, 5.7, 4.3))
        work.oval("FleaBodyTrim", "red", (-126.4, side * 19, 51), (2.4, 4.5, 3.4))
    for y in (-12, 0, 12):
        work.spline("FleaBumpers", "steel", [(-103, y, 76), (-122, y, 76), (-143, y, 74)], 0.72)


def interior(work):
    work.oval("FleaCabin", "seat_edge", (0, 0, 29), (20, 19, 7))
    work.oval("FleaCabin", "seat_edge", (-20, 0, 55), (4.7, 20, 23), 0.20)
    for y in np.linspace(-15, 15, 7):
        work.oval("FleaCabin", "saddle", (1, y, 32), (17.5, 3.2, 3.2))
        work.oval("FleaCabin", "saddle", (-17, y, 55), (4.2, 3.45, 20.5), 0.20)
    for side in (-1, 1):
        work.spline(
            "FleaCabin",
            "seat_edge",
            [(-14, 19 * side, 34), (-21, 19 * side, 47), (-25, 18 * side, 66), (-25, 15 * side, 75)],
            2.2,
        )
        work.spline(
            "FleaCabin",
            "chrome",
            [(-3, 18 * side, 22), (-16, 18 * side, 24), (-21, 17 * side, 33), (-26, 15 * side, 66)],
            1.1,
        )
    work.oval("FleaCabin", "rubber", (53, 0, 65), (9, 32, 11))
    work.oval("FleaCabin", "dash", (48, 0, 67.4), (5.8, 28, 9))
    angles = np.linspace(0, TAU, 41)
    for tile, _, cy, radius in DIALS:
        center = dial_center(cy)
        circle = np.column_stack((np.zeros_like(angles), radius * np.cos(angles), radius * np.sin(angles)))
        rim = circle @ DIAL_BASIS + center
        work.tube("FleaCabin", "steel", rim, 0.46)
        work.grid("FleaCabin", "dash", np.stack((rim, rim + 7 * DIAL_BASIS[0])), flip=True)
        r, angle = np.meshgrid(np.linspace(0.002, radius - 0.2, 4), angles, indexing="ij")
        local = np.stack((np.zeros_like(r), r * np.cos(angle), r * np.sin(angle)), axis=-1)
        uv = np.stack((0.5 - 0.49 * local[..., 1] / radius, 0.5 - 0.49 * local[..., 2] / radius), axis=-1)
        work.grid("FleaGaugeFaces", tile, local @ DIAL_BASIS + center, flip=True, uv=uv)
    work.spline("FleaCabin", "steel", [(52, 0, 52), (44, 0, 58), (36, 0, 64)], 2.2)
    work.oval("FleaCabin", "chrome", (35.5, 0, 64), (2.5, 3.2, 2.5))
    for side in (-1, 1):
        work.spline("FleaCabin", "steel", [(35.5, 0, 64), (35.5, side * 7, 62), (36, side * 13, 63)], 1.3)
        work.spline(
            "FleaCabin",
            "rubber",
            [(35, side * 13, 61), (35, side * 14, 64), (36, side * 13, 68), (37, side * 11.5, 69.5)],
            1.65,
        )
        work.spline("FleaCabin", "steel", [(59, side * 8, 21), (64, side * 8, 30)], 0.95)
        work.oval("FleaCabin", "rubber", (64, side * 8, 30), (1.6, 3.6, 3.1))


def dial_center(cy):
    return np.array((42 if cy else 40.7, cy, 73 if cy else 67.4))


def install_needles(root):
    for _, name, cy, radius in DIALS:
        mount = make_node("FleaGaugeMount" + name, dial_center(cy))
        for i in range(3):
            for j in range(3):
                setattr(mount.rotation, f"m_{i+1}{j+1}", DIAL_BASIS[i, j])
        #the released road instrument rig discovers these three pivots by name
        pivot = make_node("Roadgolf_cart_" + name, (0, 0, 0))
        pivot.flags |= 1
        outline = [(-0.036, -0.14), (-0.041, 0.36), (0, 0.88), (0.041, 0.36), (0.036, -0.14)]
        needle = geometry("FleaNeedle" + name, [(-0.19, y * radius, z * radius) for y, z in outline],
                          [(0, 1, 3), (1, 2, 3), (0, 3, 4)], road_instrument_material("needle"))
        pivot.add_child(needle)
        mount.add_child(pivot)
        root.add_child(mount)


def build(output):
    work = Bodywork()
    body(work)
    fenders(work)
    bumpers(work)
    interior(work)
    model = load(ROOT / "mod/meshes/drivables/golf_cart/golf_cart_onebody.nif")
    hinge = np.asarray((REAR_HINGE, 0, float(HIGH(REAR_HINGE))))
    root = work.export(model, hinge)
    install_needles(root)
    with output.open("wb") as stream:
        model.write(stream)
    print(output, "pivot", hinge, "apex", float(canopy(4, np.pi / 2)[2]))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("output", type=Path)
    parser.add_argument("--textures", action="store_true", help="regenerate the finish and normal maps")
    args = parser.parse_args()
    if args.textures:
        paint_textures()
    build(args.output)


if __name__ == "__main__":
    main()
