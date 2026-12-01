"""Close the step between the recessed Corvega floor and the original door lining."""

import argparse
import io
from pathlib import Path

import numpy as np

from build_vehicle_onebody import load, set_bound
from build_boat02 import box, geometry
from build_highwayman_bonnet import copy_properties
from build_basic_car_interiors import (DECK, RECESS, SHELL, in_cabin, on_deck, world_points, door_shells, deck_lining,
                                       recess_corvega_floor, drop_door_lining)
from split_truck_doors import edge_set, open_edges, seam_gaps
from make_esp import write_atomic
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
NAME = b'CorvegaCabinSills'
#the sill foot sinks this far below the recessed floor
FOOT = .15
#dark floor atlas patch, uv axes kept apart for the tangent frame
PATCH, SPAN = (.2207, .32325), .001


def triangles_of(shape, root):
    world = world_points(shape, root)
    return [tuple(tuple(world[v]) for v in t) for t in shape.data.get_triangles()]


def directed(triangles, a, b):
    #+1 when a triangle runs a to b, -1 when it runs b to a
    for t in triangles:
        for p, q in zip(t, t[1:]+t[:1]):
            if p == a and q == b:
                return 1
            if p == b and q == a:
                return -1
    raise ValueError('edge has no triangle')


def body_edge(edges, a, b):
    #the body edge running between points matching a and b, split seam vertices differ by float noise
    close = lambda p, q: np.linalg.norm(np.subtract(p, q)) < .001
    found = [e if close(e[0], a) else e[::-1] for e in edges
             if close(e[0], a) and close(e[1], b) or close(e[1], a) and close(e[0], b)]
    return found[0] if len(found) == 1 else None


def lining_edge(shell, body, root):
    #the door shell's open deck edges, left where the lining was dropped
    triangles = triangles_of(shell, root)
    assert not deck_lining(triangles), 'drop the door lining before adding its sills'
    front = triangles[:len(triangles)//2]
    edges = [e for e in open_edges(front) if all(in_cabin(np.array(p)) and on_deck(np.array(p)) for p in e)]
    points = sorted({p for e in edges for p in e})
    side = np.sign(np.mean([p[1] for p in points]))
    inner = min(abs(p[1]) for p in points)
    outer = sorted((p for p in points if abs(p[1]) > inner+.01), key=lambda p: p[0])
    assert len(outer) > 1
    keys = {tuple(sorted(e)) for e in edges}
    assert all(tuple(sorted(pair)) in keys for pair in zip(outer, outer[1:])), 'lining edge is not one chain'
    stations = []
    for o in outer:
        i = next((p for p in points if abs(abs(p[1])-inner) <= .01 and abs(p[0]-o[0]) < .001),
                 (o[0], side*inner, o[2]))
        stations.append((i, o))
    #a jamb seam whose body corner was recessed leaves a wedge from the door edge down to that corner
    body_edges = set(edge_set(body))
    wedges = []
    for a, b in seam_gaps(open_edges(front), body_edges):
        top = [p for p in (a, b) if in_cabin(np.array(p)) and on_deck(np.array(p))]
        if len(top) != 1:
            continue
        p, q = top[0], b if top[0] == a else a
        found = body_edge(body_edges, np.subtract(p, (0, 0, RECESS)), q)
        if found is None:
            continue
        corner, jamb = found
        #the wedge runs its door edge against the door and its body edge against the body
        wedge = (q, p, corner) if directed(front, p, q) > 0 else (p, q, corner)
        assert directed(body, corner, jamb) == (-1 if wedge[0] == q else 1), 'door and body seam windings disagree'
        wedges.append(wedge)
    return side, stations, wedges


def faces(side, stations, wedges):
    #closed prism under the lining edge: top, inner face, outer face, foot and both ends
    foot = DECK-RECESS-FOOT
    tops = [(np.array(i), np.array(o)) for i, o in stations]
    feet = [(np.array((i[0], i[1], foot)), np.array((o[0], o[1], foot))) for i, o in tops]
    result = []
    for k in range(len(tops)-1):
        (i0, o0), (i1, o1) = tops[k], tops[k+1]
        (j0, p0), (j1, p1) = feet[k], feet[k+1]
        result += [((i0, i1, o1, o0), (0, 0, 1)), ((j0, j1, p1, p0), (0, 0, -1)),
                   ((i0, i1, j1, j0), (0, -side, 0)), ((o0, o1, p1, p0), (0, side, 0))]
    for (i, o), (j, p), facing in ((tops[0], feet[0], (-1, 0, 0)), (tops[-1], feet[-1], (1, 0, 0))):
        result.append(((i, o, p, j), facing))
    return result+[(tuple(np.array(p) for p in w), None) for w in wedges]


def lining_sills(model, root, body):
    shells = door_shells(model)
    if not shells:
        return None
    fixed = triangles_of(body, root)
    vertices, triangles, uvs = [], [], []
    for shell in shells:
        side, stations, wedges = lining_edge(shell, fixed, root)
        for polygon, facing in faces(side, stations, wedges):
            start = len(vertices)
            fan = [(0, k, k+1) for k in range(1, len(polygon)-1)]
            normal = np.cross(polygon[1]-polygon[0], polygon[2]-polygon[0])
            if facing is not None and np.dot(normal, facing) < 0:
                fan = [(a, c, b) for a, b, c in fan]
            vertices.extend(p.tolist() for p in polygon)
            triangles.extend(tuple(start+v for v in t) for t in fan)
            axes = [a for a in range(3) if a != int(np.argmax(np.abs(normal)))]
            flat = np.array([[p[a] for a in axes] for p in polygon])
            extent = np.maximum(flat.max(0)-flat.min(0), 1e-6)
            uvs.extend(PATCH+SPAN*(f-flat.min(0))/extent for f in flat)
    shape = geometry(NAME.decode(), vertices, triangles, [])
    for uv, (u, v) in zip(shape.data.uv_sets[0], uvs):
        uv.u, uv.v = float(u), float(v)
    return shape


def box_sills():
    #a body that carries its doors has no lining edge to meet, the sill keeps its nominal box
    vertices, triangles = [], []
    for side in (-1, 1):
        sill = box('sill', (5.45, side*66.0, 30.3), (45.2, 1.1, 10.15), [])
        offset = len(vertices)
        vertices.extend(v.as_list() for v in sill.data.vertices)
        triangles.extend(tuple(offset+i for i in t) for t in sill.data.get_triangles())
    shape = geometry(NAME.decode(), vertices, triangles, [])
    for i, uv in enumerate(shape.data.uv_sets[0]):
        uv.u = PATCH[0]+((i % 4) in (1, 2))*SPAN
        uv.v = PATCH[1]+((i % 4) in (2, 3))*SPAN
    return shape


def author(model):
    root = model.roots[0]
    body = next(s for s in root.tree() if getattr(s, 'name', b'') in (SHELL+b'_Body', SHELL))
    assert not body.skin_instance
    world = world_points(body, root)
    floor = world[in_cabin(world) & on_deck(world, DECK-RECESS)]
    assert len(floor) in (14, 20), 'recess the cabin floor before adding its sills'
    owner = next((n for n in root.tree() if isinstance(n, N.NiNode) and n.name == b'Body'), root)
    for node in list(root.tree()):
        if isinstance(node, N.NiNode):
            for child in list(node.children):
                if child and child.name == NAME:
                    node.remove_child(child)
    shape = lining_sills(model, root, body) or box_sills()
    inverse = np.linalg.inv(np.array(owner.get_transform(root).as_list()).T) if owner != root else np.eye(4)
    for vertex in shape.data.vertices:
        vertex.x, vertex.y, vertex.z = (inverse@np.array([*vertex.as_list(), 1]))[:3]
    for normal in shape.data.normals:
        direction = inverse[:3, :3]@np.array(normal.as_list())
        normal.x, normal.y, normal.z = direction/np.linalg.norm(direction)
    copy_properties(shape, body, model)
    shader = next(p for p in shape.properties if isinstance(p, N.BSShaderPPLightingProperty))
    shader.shader_flags.sf_skinned = False
    set_bound(shape.data)
    shape.update_tangent_space()
    #the caller compares hashes before and after serialization; use nif float precision now
    for field in ('vertices', 'normals', 'tangents', 'bitangents'):
        for vector in getattr(shape.data, field):
            vector.x, vector.y, vector.z = np.array(vector.as_list(), dtype=np.float32).tolist()
    for uv in shape.data.uv_sets[0]:
        uv.u, uv.v = float(np.float32(uv.u)), float(np.float32(uv.v))
    shape.data.center.x, shape.data.center.y, shape.data.center.z = np.array(
        shape.data.center.as_list(), dtype=np.float32).tolist()
    shape.data.radius = float(np.float32(shape.data.radius))
    owner.add_child(shape)
    return shape


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--model', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    model = load(args.model)
    recess_corvega_floor(model)
    print('door lining dropped', drop_door_lining(model))
    author(model)
    stream = io.BytesIO()
    model.write(stream)
    write_atomic(args.output, stream.getvalue())
    print(args.output)


if __name__ == '__main__':
    main()
