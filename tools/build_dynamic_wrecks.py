#!/usr/bin/env python3
"""Fit dynamic compound collision to the existing car wreck meshes."""

import argparse
import itertools
import io
import os
import sys

#pyffi orders its string table by hash seed, pin it so a rebuilt wreck is byte-identical
if os.environ.get("PYTHONHASHSEED") != "0":
    os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED="0"))
from pathlib import Path

import numpy as np
from scipy.spatial import ConvexHull, HalfspaceIntersection
from pyffi.formats.nif import NifFormat
from pyffi.utils.inertia import get_mass_center_inertia_polyhedron

ROOT = Path(__file__).resolve().parents[1]
VEHICLES = ("go_kart", "buggy_736", "buggy", "truck_flatbed", "highwayman", "corvega",
    "patrol_car", "death_car", "hotrod", "old_rusty_car", "golf_cart", "motor_chariot",
    "formula", "pershing", "truck_army", "truck_fire", "jeep_army")
MARKER = b"DrivablesDynamicWreck"
UNITS = 7.0
SLICES = 8
PADDING = 0.25 / UNITS
BSX_HAVOK = 2
BSX_DYNAMIC = 64
BSX_TRANSFORM = 256


def load(path):
    data = NifFormat.Data()
    with path.open("rb") as stream:
        data.read(stream)
    assert len(data.roots) == 1
    return data


def serialized_hash(data):
    stream = io.BytesIO()
    data.write(stream)
    stream.seek(0)
    result = NifFormat.Data()
    result.read(stream)
    return result.roots[0].get_hash()


def paths(vehicle):
    folder = ROOT / "mod/meshes/drivables" / vehicle
    suffix = "hulk" if vehicle == "hotrod" else "_hulk"
    return folder / (vehicle + "_onebody.nif"), folder / (vehicle + suffix + ".nif")


def triangles(root):
    result = []

    def walk(node, parent):
        rotation = np.array(node.rotation.as_tuple()).T
        local = np.eye(4)
        local[:3, :3] = rotation * node.scale
        local[:3, 3] = node.translation.as_tuple()
        world = parent @ local
        if isinstance(node, NifFormat.NiTriShape):
            assert node.skin_instance is None, "wreck must be baked, not skinned"
            points = np.array([v.as_tuple() for v in node.data.vertices])
            points = points @ world[:3, :3].T + world[:3, 3]
            indices = np.array(list(node.data.get_triangles()))
            result.extend(points[indices] / UNITS)
        for child in getattr(node, "children", []):
            if child is not None:
                walk(child, world)

    walk(root, np.eye(4))
    result = np.array(result)
    assert result.size and np.isfinite(result).all()
    return result


def clipped_points(mesh, low, high):
    points = mesh.reshape(-1, 3)
    selected = [points[(points[:, 0] >= low) & (points[:, 0] <= high)]]
    for start, end in ((0, 1), (1, 2), (2, 0)):
        a, b = mesh[:, start], mesh[:, end]
        for plane in (low, high):
            crosses = ((a[:, 0] < plane) & (b[:, 0] > plane)) \
                | ((a[:, 0] > plane) & (b[:, 0] < plane))
            aa, bb = a[crosses], b[crosses]
            factor = (plane - aa[:, 0]) / (bb[:, 0] - aa[:, 0])
            selected.append(aa + (bb - aa) * factor[:, None])
    return np.unique(np.concatenate(selected), axis=0)


def fit(points):
    #outer support planes enclose every vertex, unlike a sampled inscribed hull
    normals = np.array([d for d in itertools.product((-1, 0, 1), repeat=3)
        if any(d)], dtype=float)
    normals /= np.linalg.norm(normals, axis=1)[:, None]
    distances = np.max(points @ normals.T, axis=0) + PADDING
    planes = np.column_stack((normals, -distances))
    vertices = HalfspaceIntersection(planes, points.mean(axis=0)).intersections
    hull = ConvexHull(vertices)
    assert len(vertices) <= 64
    assert np.max(points @ planes[:, :3].T + planes[:, 3]) < 1e-6
    return vertices, hull


def shape_for(vertices, hull, material):
    shape = NifFormat.bhkConvexVerticesShape()
    shape.material.material = material
    shape.radius = 0.05
    shape.num_vertices = len(vertices)
    shape.vertices.update_size()
    for slot, point in zip(shape.vertices, vertices):
        slot.x, slot.y, slot.z = point
        slot.w = 0
    planes = np.unique(np.round(hull.equations, 7), axis=0)
    shape.num_normals = len(planes)
    shape.normals.update_size()
    for slot, plane in zip(shape.normals, planes):
        slot.x, slot.y, slot.z, slot.w = plane
    return shape


def mass_properties(vertices, hull):
    faces = hull.simplices.copy()
    for face, plane in zip(faces, hull.equations):
        a, b, c = vertices[face]
        if np.dot(np.cross(b - a, c - a), plane[:3]) < 0:
            face[1], face[2] = face[2], face[1]
    mass, center, inertia = get_mass_center_inertia_polyhedron(vertices, faces)
    assert mass > 0 and np.linalg.eigvalsh(inertia).min() > 0
    return mass, np.array(center), np.array(inertia)


def rebuild(vehicle, check, *, folder=None):
    live_path, wreck_path = paths(vehicle)
    if folder is not None:
        live_path, wreck_path = folder / live_path.name, folder / wreck_path.name
    live, wreck = load(live_path), load(wreck_path)
    root = wreck.roots[0]
    assert root.rotation.is_identity() and root.scale == 1
    assert root.translation.as_tuple() == (0, 0, 0)
    visual_before = [node.get_hash() for node in root.children]
    mesh = triangles(root)
    low, high = mesh[:, :, 0].min(), mesh[:, :, 0].max()
    cuts = np.linspace(low, high, SLICES + 1)
    #the donor is read-only on disk; the detached body has no links into its visual tree
    body = live.roots[0].collision_object.body
    assert body.num_constraints == 0
    material = root.collision_object.body.shape.material.material
    shapes, masses = [], []
    for a, b in zip(cuts, cuts[1:]):
        points = clipped_points(mesh, a, b)
        if not len(points):
            continue
        vertices, hull = fit(points)
        shapes.append(shape_for(vertices, hull, material))
        masses.append(mass_properties(vertices, hull))
    compound = NifFormat.bhkListShape()
    compound.material.material = material
    compound.num_sub_shapes = len(shapes)
    compound.sub_shapes.update_size()
    for i, shape in enumerate(shapes):
        compound.sub_shapes[i] = shape
    compound.num_unknown_ints = len(shapes)
    compound.unknown_ints.update_size()
    body.shape = compound
    volume = sum(m for m, _, _ in masses)
    center = sum(m * c for m, c, _ in masses) / volume
    inertia = np.zeros((3, 3))
    for m, c, tensor in masses:
        delta = c - center
        inertia += tensor + m * (np.dot(delta, delta) * np.eye(3) - np.outer(delta, delta))
    inertia *= body.mass / volume
    for row in range(3):
        for col in range(3):
            setattr(body.inertia, f"m_{row+1}{col+1}", inertia[row, col])
    body.center.x, body.center.y, body.center.z = center
    body.translation.x = body.translation.y = body.translation.z = body.translation.w = 0
    body.rotation.x = body.rotation.y = body.rotation.z = 0
    body.rotation.w = 1
    body.motion_system = 3
    body.quality_type = 5
    body.deactivator_type = 2
    body.solver_deactivation = 2
    body.linear_damping = 0.04
    body.angular_damping = 0.10
    body.friction = 0.80
    body.restitution = 0.04
    for layer in (body.havok_col_filter, body.havok_col_filter_copy):
        layer.layer = 4  #clutter participates in native world and object collision
        layer.flags_and_part_number = 0
        layer.group = 0
    root.collision_object.body = body
    root.collision_object.flags = 1 | 4 | 8  #active, notify ref, maintain local transform
    root.name = MARKER
    for extra in root.extra_data_list:
        if isinstance(extra, NifFormat.BSXFlags):
            extra.integer_data |= BSX_HAVOK | BSX_DYNAMIC | BSX_TRANSFORM
    assert [node.get_hash() for node in root.children] == visual_before
    assert np.linalg.eigvalsh(inertia).min() > 0
    expected = serialized_hash(wreck)
    if check:
        existing = load(wreck_path).roots[0]
        assert existing.get_hash() == expected, f"{vehicle} needs rebuilding"
    else:
        with wreck_path.open("wb") as stream:
            wreck.write(stream)
        assert load(wreck_path).roots[0].get_hash() == expected
    print(f"{vehicle}: {len(shapes)} hulls, {sum(s.num_vertices for s in shapes)} vertices, "
        f"mass {body.mass:.0f}, center {center * UNITS}", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("vehicles", nargs="*", metavar="VEHICLE")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    targets = args.vehicles or VEHICLES
    if unknown := set(targets) - set(VEHICLES):
        parser.error("unknown vehicles: " + ", ".join(sorted(unknown)))
    for vehicle in targets:
        rebuild(vehicle, args.check)
