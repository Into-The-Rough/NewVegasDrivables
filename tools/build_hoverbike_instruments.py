"""Fit sharp emissive screens and live light markers to the hoverbike's display planes."""
import argparse
import math
from pathlib import Path

import numpy as np
from PIL import Image
from build_boat02 import geometry
from build_corvega_controls import components
from build_fleet_instruments import node_world, world_points
from build_vertibird_onebody import load, find, make_node
from hoverbike_display_art import panel, save_dds
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
TEXTURES = ROOT/'mod/textures/drivables/hoverbike_instruments'
MODELS = ('hoverbike.nif', 'hoverbike_onebody.nif')
DIALS = (
    ('Speed', (1885, 103), 5.4, 'MPH', ('0', '20', '40', '60', '80', '100')),
    ('Condition', (1668, 69), 3.8, 'COND %', ('0', '20', '40', '60', '80', '100')),
)
PANELS = {'Speed': (253, 8), 'Condition': (280, 11), 'AuxRight': (538, 4), 'AuxLeft': (552, 4)}


def textures(layouts=None):
    if layouts is None:
        layouts = measure(load(ROOT/'mod/meshes/drivables/hoverbike/hoverbike_onebody.nif').roots[0])
    TEXTURES.mkdir(parents=True, exist_ok=True)
    for name, layout in layouts.items():
        save_dds(panel(name, layout['bounds'], layout['radius']), TEXTURES/(name.lower()+'.dds'))
    save_dds(Image.new('RGB', (4, 4), (196, 255, 252)), TEXTURES/'needle.dds')


def properties(texture):
    material = N.NiMaterialProperty()
    for colour in (material.ambient_color, material.diffuse_color, material.emissive_color):
        colour.r = colour.g = colour.b = 1
    material.alpha = 1
    shader = N.BSShaderNoLightingProperty()
    shader.smooth = 1
    shader.shader_type = N.BSShaderType.SHADERNOLIGHTING
    shader.shader_flags.sf_empty = 1
    shader.shader_flags.sf_remappable_textures = 1
    shader.shader_flags.sf_z_buffer_test = 1
    shader.shader_flags.sf_vertex_alpha = 0
    shader.shader_flags.sf_alpha_texture = 0
    shader.shader_flags_2.sf_2_z_buffer_write = 1
    shader.texture_clamp_mode = 3
    shader.file_name = ('textures\\drivables\\hoverbike_instruments\\'+texture+'.dds').encode()
    shader.falloff_start_angle = shader.falloff_start_opacity = 1
    shader.falloff_stop_angle = shader.falloff_stop_opacity = 0
    return [material, shader]


def screen_point(source, root, pixel):
    verts = world_points(source, root)
    uv = np.array([p.as_list() for p in source.data.uv_sets[0]])
    hits = []
    for triangle in source.data.get_triangles():
        ids = list(triangle)
        p, u = verts[ids], uv[ids]
        if p[:, 2].min() < 90 or u[:, 0].min() < .775 or u[:, 1].max() > .09:
            continue
        matrix = np.vstack((u.T, np.ones(3)))
        if abs(np.linalg.det(matrix)) < 1e-9:
            continue
        weights = np.linalg.solve(matrix, (*np.array(pixel)/2048, 1))
        if weights.min() < -1e-5:
            continue
        outward = np.cross(p[1]-p[0], p[2]-p[0])
        outward /= np.linalg.norm(outward)
        assert outward[0] < -.6 and outward[2] > .6
        inward = -outward
        up = np.array([0., 0., 1.])-inward*inward[2]
        up /= np.linalg.norm(up)
        hits.append((weights@p, np.array([inward, np.cross(up, inward), up])))
    assert len(hits) == 1, (pixel, 'ambiguous display UV')
    return hits[0]


def measure(root):
    source = find(root, 'HoverBikeBody')
    assert source is not None
    connected = components(source.data)
    vertices = world_points(source, root)
    result = {}
    for name, (component, count) in PANELS.items():
        triangles = connected[component]
        ids = sorted({i for t in triangles for i in t})
        assert len(ids) == count
        points = vertices[ids]
        radius = None
        if name in ('Speed', 'Condition'):
            dial = next(d for d in DIALS if d[0] == name)
            centre, basis = screen_point(source, root, dial[1])
            radius = dial[2]
        else:
            centre = (points.min(0)+points.max(0))/2
            _, _, axes = np.linalg.svd(points-centre)
            inward = axes[-1]
            if inward[0] < 0: inward = -inward
            up = np.array([0., 0., 1.])-inward*inward[2]
            up /= np.linalg.norm(up)
            basis = np.array([inward, np.cross(up, inward), up])
        local = (points-centre)@basis.T
        assert abs(local[:, 0]).max() < .0001
        assert basis[0,0] > .6 and basis[0,2] < -.5
        indices = {old:new for new,old in enumerate(ids)}
        result[name] = dict(centre=centre, basis=basis, local=local,
            triangles=[tuple(indices[i] for i in t) for t in triangles],
            bounds=np.array([[-local[:,1].max(),local[:,2].min()],[-local[:,1].min(),local[:,2].max()]]), radius=radius)
    return result


def marker(name, radius):
    vertices, triangles = [], []
    for a in np.linspace(-2.8, 2.8, 13):
        for r in (.90, .985):
            vertices.append((-.035, -radius*r*math.sin(math.radians(a)),radius*r*math.cos(math.radians(a))))
    for i in range(12):
        j=i*2
        triangles.extend([(j,j+3,j+1),(j,j+2,j+3)])
    start=len(vertices)
    vertices.extend([(-.035,-radius*.035,radius*.865),(-.035,0,radius*.81),(-.035,radius*.035,radius*.865)])
    triangles.append((start,start+2,start+1))
    return geometry('HoverBikeNeedle'+name,vertices,triangles,properties('needle'))


def install(root):
    layouts = measure(root)
    parent = find(root, 'Body')
    for child in list(parent.children):
        if child and child.name in [b'HoverBikeMount'+name.encode() for name in PANELS]:
            parent.remove_child(child)
    for name, layout in layouts.items():
        basis, centre, local = layout['basis'], layout['centre'], layout['local']
        mount = node_world(root, 'HoverBikeMount'+name, centre-basis[0]*.035, basis)
        surface = geometry('HoverBikeFace'+name, local, layout['triangles'], properties(name.lower()))
        low, high = layout['bounds']
        for uv, p in zip(surface.data.uv_sets[0], local):
            uv.u = (-p[1]-low[0])/(high[0]-low[0])
            uv.v = (high[1]-p[2])/(high[1]-low[1])
        surface.update_tangent_space()
        mount.add_child(surface)
        if layout['radius']:
            pivot = make_node('HoverBikeDial'+name, (0, 0, 0))
            pivot.flags |= 1
            pivot.add_child(marker(name,layout['radius']))
            mount.add_child(pivot)
    return layouts


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--source', type=Path, default=ROOT/'mod/meshes/drivables/hoverbike')
    parser.add_argument('--output', type=Path, default=ROOT/'mod/meshes/drivables/hoverbike')
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    for name in MODELS:
        data = load(args.source/name)
        layouts = install(data.roots[0])
        if name == MODELS[0]: textures(layouts)
        with (args.output/name).open('wb') as stream:
            data.write(stream)
        print(name)


if __name__ == '__main__':
    main()
