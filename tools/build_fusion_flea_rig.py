"""Assemble the Flea shell, three rolling wheels and one-body road rig."""
import argparse
import math
import os
from pathlib import Path
import sys

if os.environ.get("PYTHONHASHSEED") != "0":
    os.execve(sys.executable, [sys.executable, *sys.argv], {**os.environ, "PYTHONHASHSEED": "0"})

import numpy as np
from author_kit.pyffi_compat import load_nif
N = load_nif()
from add_tire_fx_nodes import make_node, make_value_node
from build_balloon import shape as make_shape
from build_boat02 import private_shader
from build_phys_proxy import convex_shape, set_mass_properties
from build_truck_puncture import rig_wheel, validate_wheel
from build_vehicle_onebody import load, named_nodes


ROOT = Path(__file__).resolve().parents[1]
MESHES = ROOT / "mod/meshes/drivables"
OUTPUT = MESHES / "fusion_flea/fusion_flea_onebody.nif"
PIVOTS = {"FL": (66, 51, 21), "FR": (66, -51, 21), "RL": (-83, 0, 21)}
MASS = 420


def child(parent, name, at=(0, 0, 0)):
    node = make_node(name, at)
    parent.add_child(node)
    return node


def tire_geometry(source, name):
    points = np.array([vertex.as_list() for vertex in source.data.vertices])
    low, high = points.min(0), points.max(0)
    stretch = np.array((42, 16, 42)) / (high - low)
    points = (points - (high + low) / 2) * stretch
    normals = np.array([n.as_list() for n in source.data.normals]) / stretch
    normals /= np.linalg.norm(normals, axis=1)[:, None]
    uvs = [(uv.u, uv.v) for uv in source.data.uv_sets[0]]
    properties = [private_shader(p) if isinstance(p, N.BSShaderPPLightingProperty) else p for p in source.properties]
    return make_shape(name, points, normals, uvs, source.data.get_triangles(), properties)


def hubcaps(source, name):
    material = N.NiMaterialProperty()
    material.alpha, material.glossiness = 1.0, 42.0
    material.specular_color.r = material.specular_color.g = material.specular_color.b = .55
    shader = private_shader(next(p for p in source.properties if isinstance(p, N.BSShaderPPLightingProperty)))
    shader.shader_flags.sf_skinned = False
    shader.shader_flags.sf_specular = True
    shader.shader_flags_2.sf_2_vertex_colors = False
    tex = N.BSShaderTextureSet()
    tex.num_textures = 6
    tex.textures.update_size()
    tex.textures[0] = rb"textures\drivables\fusion_flea\fittings.dds"
    tex.textures[1] = rb"textures\drivables\fusion_flea\fittings_n.dds"
    shader.texture_set = tex
    verts, normals, uvs, tris = [], [], [], []
    rings = ((2.5, 9.2), (6, 8.9), (10.1, 8.1), (11.7, 7.4), (12.1, 7.0),
             (12.4, 7.5), (13.0, 7.5), (13.2, 6.6), (13.6, 6.4), (13.6, 5.5))
    steps = 28
    for side in (-1, 1):
        start = len(verts)
        verts.append((0, side * 9.3, 0))
        normals.append((0, side, 0))
        uvs.append((.375, .125))
        for j, (radius, height) in enumerate(rings):
            r0, h0 = rings[j - 1] if j else (0, 9.3)
            r1, h1 = rings[min(j + 1, len(rings) - 1)]
            for i in range(steps):
                angle = i * math.tau / steps
                c, s = math.cos(angle), math.sin(angle)
                verts.append((radius * c, side * height, radius * s))
                norm = np.array(((h0 - h1) * c, side * (r1 - r0), (h0 - h1) * s))
                normals.append(norm / np.linalg.norm(norm))
                uvs.append((.375 + .117 * radius * c / 13.6, .125 + .117 * radius * s / 13.6))
                a = start + 1 + j * steps + i
                b = start + 1 + j * steps + (i + 1) % steps
                faces = [(start, b, a)] if j == 0 else [(a - steps, b, a), (a - steps, b - steps, b)]
                tris.extend(face if side > 0 else face[::-1] for face in faces)
    return make_shape(name, verts, normals, uvs, tris, [material, shader])


def shell_vertices(root):
    points = []
    for mesh in root.tree():
        if isinstance(mesh, N.NiTriBasedGeom):
            vertices = np.array([p.as_list() for p in mesh.data.vertices])
            transform = np.array(mesh.get_transform(root).as_list())
            points.append(vertices @ transform[:3, :3] + transform[3, :3])
    return np.concatenate(points)


def fit_collision(root, shell):
    #sample the outer support points, leaving the tyre contact band clear of the chassis
    points = shell.copy()
    points[:, 2] = np.maximum(12.0, points[:, 2])
    yaw = np.arange(16) * math.tau / 16
    bearings = [(math.cos(a) * math.cos(h), math.sin(a) * math.cos(h), math.sin(h))
                for h in np.radians([-75, -45, -20, 0, 20, 45, 75]) for a in yaw]
    bearings += [(0, 0, 1), (0, 0, -1)]
    hull = points[np.unique(np.argmax(points @ np.array(bearings).T, axis=0))]
    rigid = root.collision_object.body
    rigid.shape, vertices, _ = convex_shape(hull, 5)
    set_mass_properties(rigid, vertices, MASS)
    rigid.center.x, rigid.center.y, rigid.center.z = 0, 0, 35 / 7


def build(shell_path, destination):
    shell_data = load(shell_path)
    shell = shell_data.roots[0]
    points = shell_vertices(shell)
    data = load(MESHES / "golf_cart/golf_cart_onebody.nif")
    root = data.roots[0]
    root.name = b"DrvFusionFlea"
    root.set_children([])
    fit_collision(root, points)
    bounds = N.BSBound()
    bounds.name = b"BBX"
    low, high = points.min(0), points.max(0)
    low[2] = 0
    bounds.center.x, bounds.center.y, bounds.center.z = (high + low) / 2
    bounds.dimensions.x, bounds.dimensions.y, bounds.dimensions.z = (high - low) / 2
    root.add_extra_data(bounds)
    control = child(child(child(root, "Bip01"), "Base"), "RotControl")
    body = child(control, "Body")
    for part in shell.get_children():
        body.add_child(part)
    if not named_nodes(root, "DriverSeat"):
        child(body, "DriverSeat", (0, 0, 40))

    donor = load(MESHES / "jeep_army/jeep_army_onebody.nif").roots[0]
    for side, pivot in PIVOTS.items():
        parent = child(control, "Steer" + side, pivot) if side.startswith("F") else control
        wheel_at = (0, 0, 0) if parent is not control else pivot
        wheel = child(parent, "Wheel" + side, wheel_at)
        child(wheel, "DrvWheelRest", wheel_at)
        source = next(p for p in donor.tree() if isinstance(p, N.NiTriShape) and p.name == ("Wheel" + side + "_Tire").encode())
        tire = tire_geometry(source, "Wheel" + side + "_Tire")
        wheel.add_child(hubcaps(source, "Wheel" + side + "_Rim"))
        wheel.add_child(tire)
        rig_wheel(root, wheel, tire, 13.6)
        patch = (wheel_at[0] - 6, wheel_at[1], wheel_at[2] - 20)
        parent.add_child(make_value_node("TireDust" + side, patch, 4))
        parent.add_child(make_value_node("TireSmoke" + side, patch, 24))
    child(control, "WheelRR", PIVOTS["RL"])
    body.add_child(make_value_node("EngineSmoke", (-89, 0, 55), 5))
    for side, sign in (("L", 1), ("R", -1)):
        anchor, = named_nodes(donor, "Headlight" + side)
        anchor.translation.x, anchor.translation.y, anchor.translation.z = 107.5, sign * 52, 44
        body.add_child(anchor)

    destination.parent.mkdir(parents=True, exist_ok=True)
    with destination.open("wb") as stream:
        data.write(stream)
    built = load(destination).roots[0]
    for side, at in PIVOTS.items():
        wheel, = named_nodes(built, "Wheel" + side)
        assert np.allclose(wheel.get_transform(built).get_translation().as_list(), at, atol=.01)
        shape = next(s for s in wheel.tree() if getattr(s, "name", b"") == ("Wheel" + side + "_Tire").encode())
        validate_wheel(wheel, shape)
    print(f"{destination.name} | bounds {low.round(1)} to {high.round(1)} | hull {built.collision_object.body.shape.num_vertices} vertices")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("shell", type=Path)
    parser.add_argument("--output", type=Path, default=OUTPUT)
    args = parser.parse_args()
    build(args.shell, args.output)
