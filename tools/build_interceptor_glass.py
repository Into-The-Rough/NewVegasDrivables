"""Separate the source windscreen from the shared glass/lamp material batch."""
import argparse
import json
from pathlib import Path

from pyffi.formats.nif import NifFormat as N
from author_vehicle_doors import welded_components, component_bounds
from build_vehicle_onebody import load, new_shape
from build_highwayman_bonnet import detached_data, copy_properties
from repair_car_doors import same_surface
from split_truck_doors import area_moments

ROOT = Path(__file__).resolve().parents[1]
MODEL = ROOT / 'mod/meshes/drivables/interceptor/interceptor_onebody.nif'
REPORT = ROOT / 'assets/work/interceptor/glass_report.json'
NAME = 'InterceptorGlassFront'
DONOR = ROOT / 'mod/meshes/drivables/old_rusty_car/old_rusty_car_onebody.nif'


def set_glass_material(shape, model, horizontal=1):
    donor_model = load(DONOR)
    donor = next(s for s in donor_model.roots[0].tree() if getattr(s, 'name', b'') == b'OldRustyGlass')
    copy_properties(shape, donor, model)
    vertices = shape.data.vertices
    ymin, ymax = min(v.as_tuple()[horizontal] for v in vertices), max(v.as_tuple()[horizontal] for v in vertices)
    zmin, zmax = min(v.z for v in vertices), max(v.z for v in vertices)
    #the imported UVs address a lights atlas; the fleet glass texture covers one pane
    for vertex, uv in zip(vertices, shape.data.uv_sets[0]):
        uv.u = (vertex.as_tuple()[horizontal] - ymin) / (ymax - ymin)
        uv.v = 1.0 - (vertex.z - zmin) / (zmax - zmin)
    #pyffi normalizes the normals in place while computing tangents
    normals = [n.as_tuple() for n in shape.data.normals]
    shape.update_tangent_space()
    for normal, original in zip(shape.data.normals, normals):
        normal.x, normal.y, normal.z = original
    return dict(two_sided=True, material='OldRustyGlass',
                diffuse='textures\\drivables\\vehicle_windshield_d.dds',
                normal='textures\\drivables\\vehicle_windshield_n.dds', uv_mapping=f'pane {"XYZ"[horizontal]}/Z bounds')


def author(model):
    root = model.roots[0]
    assert not any(getattr(n, 'name', b'') == NAME.encode() for n in root.tree()), 'glass already separated'
    body = next(n for n in root.tree() if getattr(n, 'name', b'') == b'Body')
    source = next(n for n in body.children if getattr(n, 'name', b'') == b'InterceptorLights')
    assert source.skin_instance is None and not source.flags & 1
    selected = set()
    for indices in welded_components(source):
        low, high = component_bounds(source, indices)
        if low[2] > 85 and low[1] < -60 and high[1] > 60:
            assert 17 < low[0] < 18 and 67 < high[0] < 68 and 114 < high[2] < 115
            selected.update(indices)
    assert len(selected) == 184, len(selected)
    triangles = list(source.data.get_triangles())
    pane = detached_data(source.data, [t for i, t in enumerate(triangles) if i in selected])
    lamps = detached_data(source.data, [t for i, t in enumerate(triangles) if i not in selected])
    shape = new_shape(source, NAME, pane)
    shape.set_transform(source.get_transform())
    appearance = set_glass_material(shape, model)
    assert any(isinstance(p, N.NiAlphaProperty) for p in shape.properties)
    before = area_moments(source.data)
    #compare the split in source coordinates before publishing either piece
    a, b = area_moments(pane), area_moments(lamps)
    same_surface(before, [x + y for x, y in zip(a, b)])
    source.data = lamps
    body.add_child(shape)
    return dict(shape=NAME, parent='Body', triangles=pane.num_triangles,
                remaining_lamp_triangles=lamps.num_triangles, source_triangles=len(triangles), **appearance)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--appearance-only', action='store_true')
    args = parser.parse_args()
    model = load(MODEL)
    if args.appearance_only:
        shape = next(s for s in model.roots[0].tree() if getattr(s, 'name', b'') == NAME.encode())
        report = json.loads(REPORT.read_text())
        report.update(set_glass_material(shape, model))
    else:
        report = author(model)
    with MODEL.open('wb') as stream:
        model.write(stream)
    REPORT.write_text(json.dumps(report, indent=2) + '\n')
    print(report)


if __name__ == '__main__':
    main()
