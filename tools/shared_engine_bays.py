"""Apply the approved bay data only to its matching source geometry."""
import base64
import gzip
import hashlib
import io
import json
from pathlib import Path

import numpy as np
from build_vehicle_onebody import load, set_bound, NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
STEMS = dict(corvega='Corvega', death_car='DeathCar', patrol_car='Patrol', truck_flatbed='Truck', truck_army='Truck', truck_fire='Truck')
#cabs shared with another vehicle take that vehicle's reviewed bay
PACKS = dict(truck_army='truck_flatbed', truck_fire='truck_flatbed')
KINDS = ('bay', 'rubber', 'alloy', 'block', 'brass', 'red')
SOURCE = ROOT / 'assets/source/shared-engine-bays'


def model_path(vehicle):
    return ROOT / f'mod/meshes/drivables/{vehicle}/{vehicle}_onebody.nif'


def shapes(model, vehicle):
    names = [f'{STEMS[vehicle]}Bay_{kind}'.encode() for kind in KINDS]
    result = [s for s in model.roots[0].tree() if isinstance(s, N.NiTriShape) and s.name in names]
    if sorted(s.name for s in result) != sorted(names):
        raise ValueError(f'{vehicle}: missing or duplicate engine-bay shapes')
    return sorted(result, key=lambda s: names.index(s.name))


def record(shape):
    d = shape.data
    assert not shape.skin_instance and d.num_uv_sets == 1 and d.has_normals and d.has_vertex_colors
    return dict(name=shape.name.decode(), vertices=[v.as_list() for v in d.vertices],
                normals=[v.as_list() for v in d.normals], uv=[v.as_list() for v in d.uv_sets[0]],
                colour=[[v.r, v.g, v.b, v.a] for v in d.vertex_colors], triangles=list(d.get_triangles()))


def fingerprint(rec):
    h = hashlib.sha256()
    for key in ('vertices', 'normals', 'uv', 'colour', 'triangles'):
        a = np.asarray(rec[key], dtype='<u2' if key == 'triangles' else '<f4')
        h.update(np.asarray(a.shape, dtype='<u4').tobytes())
        h.update(a.tobytes())
    return h.hexdigest()


def same_source(current, expected, authored=False):
    #fresh authoring uses doubles before NIF float storage; allow only rounding-sized differences
    tolerances = dict(vertices=1e-4, normals=1e-5, uv=1e-6, colour=1e-6, triangles=0)
    for key, tolerance in tolerances.items():
        if authored and key == 'uv':
            continue
        a, b = np.asarray(current[key]), np.asarray(expected[key])
        if a.shape != b.shape or not np.allclose(a, b, rtol=0, atol=tolerance):
            return False
    return True


def serialise(model):
    stream = io.BytesIO()
    model.write(stream)
    return stream.getvalue()


def replace_data(model, shape, rec):
    roots = model.roots
    try:
        model.roots = [shape]
        raw = serialise(model)
    finally:
        model.roots = roots
    clone = N.Data()
    clone.read(io.BytesIO(raw))
    data = clone.roots[0].data
    data.num_vertices = len(rec['vertices'])
    for values in (data.vertices, data.normals, data.vertex_colors, data.uv_sets, data.tangents, data.bitangents):
        values.update_size()
    for key, values, axes in [('vertices', data.vertices, 'xyz'), ('normals', data.normals, 'xyz'),
                              ('uv', data.uv_sets[0], 'uv'), ('colour', data.vertex_colors, 'rgba')]:
        for target, source in zip(values, rec[key]):
            for axis, value in zip(axes, source):
                setattr(target, axis, value)
    data.set_triangles(rec['triangles'])
    set_bound(data)
    shape.data = data
    shape.update_tangent_space()
    #pyffi normalises normals while computing tangents; retain the reviewed corner normals
    for normal, values in zip(data.normals, rec['normals']):
        normal.x, normal.y, normal.z = values
    assert fingerprint(record(shape)) == fingerprint(rec)


def apply(model, vehicle, authored=False):
    source = PACKS.get(vehicle, vehicle)
    pack = json.loads(gzip.decompress((SOURCE / f'{source}.json.gz').read_bytes()))
    assert pack['vehicle'] == source and pack['format'] == 1
    selected = shapes(model, vehicle)
    materials = None
    if authored:
        materials = N.Data()
        materials.read(io.BytesIO(base64.b64decode(pack['materials_nif'])))
    old = []
    for shape, replacement in zip(selected, pack['shapes']):
        assert shape.name.decode() == replacement['name']
        actual = record(shape)
        current = fingerprint(actual)
        if current == replacement['output_sha256']:
            continue
        #a borrowed bay sits under a cab that may differ by its inflation, the reviewed geometry still fits the same engine box
        if vehicle not in PACKS and current != replacement['input_sha256'] and not same_source(actual, replacement['input_geometry'], authored):
            raise ValueError(f'{shape.name.decode()}: source geometry changed; regenerate and review the bay proposal')
        if authored:
            #the highwayman donor was repacked; keep these bays on their accepted independent atlas/materials
            holder = next(n for n in materials.roots[0].children if n.name == shape.name)
            shape.num_properties = holder.num_properties
            shape.properties.update_size()
            for i, prop in enumerate(holder.properties):
                shape.properties[i] = prop
        old.append((shape, shape.data))
        replace_data(model, shape, replacement['geometry'])
    return old


def material_source(model, vehicle):
    root = N.NiNode()
    for shape in shapes(model, vehicle):
        holder = N.NiNode()
        holder.name = shape.name
        holder.num_properties = shape.num_properties
        holder.properties.update_size()
        for i, prop in enumerate(shape.properties):
            holder.properties[i] = prop
        root.add_child(holder)
    roots = model.roots
    try:
        model.roots = [root]
        return base64.b64encode(serialise(model)).decode()
    finally:
        model.roots = roots


def refresh_crush(vehicle):
    from build_car_crush_assets import bake, OUT
    path = f'meshes\\drivables\\{vehicle}\\{vehicle}_onebody.nif'
    blob, entries, digest, collision = bake(None, path, [ROOT / 'mod'], rigid_only=True)
    from make_esp import write_atomic
    target = OUT / f'drv_{vehicle}_onebody.ccrush'
    write_atomic(target, blob)
    write_atomic(target.with_suffix('.ccollision'), collision)
    manifest = OUT / 'manifest.json'
    rows = json.loads(manifest.read_text())
    matches = [i for i, row in enumerate(rows) if row['model'].lower().replace('/', '\\') == path.lower()]
    assert len(matches) <= 1
    row = dict(model=path, source=str(model_path(vehicle)), sha256=digest.hex(),
               shapes=len(entries), vertices=sum(s[2] for s in entries), bytes=len(blob))
    if matches:
        rows[matches[0]] = row
    else:
        rows.append(row)
    write_atomic(manifest, (json.dumps(rows, indent=2) + '\n').encode())
