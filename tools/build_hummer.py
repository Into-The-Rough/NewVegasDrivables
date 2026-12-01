"""Build the H1 monster truck as a native onebody road vehicle."""
import json
import os
import sys
from pathlib import Path

if os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

import numpy as np
from pyffi.formats.nif import NifFormat as N
from build_alien_craft import Mesh, make_shape, load, clone_block, components
from build_phys_proxy import convex_shape
from add_tire_fx_nodes import make_node, index_scene, ensure_emitter, ensure_engine_smoke
from build_interceptor_glass import set_glass_material

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'assets/work/hummer-h1-monster-truck'
OUT = ROOT / 'mod/meshes/drivables/hummer'
MASS = 5500.0
SEAT = (-11.0, 46.265, 126.0)
PASSENGERS = ((-11.0, -46.265, 126.0), (-66.0, 46.265, 126.0), (-66.0, -46.265, 126.0))
#the profile's WheelTravelUp, the visual wheel's full bump
BUMP = 35.0
GLASS = ('HummerGlassFront', 'HummerGlassLeft', 'HummerGlassRight', 'HummerGlassRearLeft', 'HummerGlassRearRight')


def material(donor, key, wreck):
    props = []
    for source in donor.properties:
        if not isinstance(source, (N.BSShaderPPLightingProperty, N.NiMaterialProperty)):
            continue
        prop = clone_block(source)
        if isinstance(prop, N.BSShaderPPLightingProperty):
            prop.texture_set = clone_block(prop.texture_set)
            for i in range(prop.texture_set.num_textures):
                prop.texture_set.textures[i] = b''
            stem = 'textures\\drivables\\hummer_' + key
            prop.texture_set.textures[0] = (stem + ('_wreck_d.dds' if wreck else '_d.dds')).encode()
            prop.texture_set.textures[1] = (stem + '_n.dds').encode()
            prop.shader_flags.sf_skinned = 0
        else:
            prop.name = ('hummer_' + key).encode()
            prop.alpha = 1
            prop.glossiness = 12 if key == 'tires' else 25
            prop.specular_color.r = prop.specular_color.g = prop.specular_color.b = .12
        props.append(prop)
    return props


def mesh_for(source, properties, keep=None):
    mesh = Mesh(source['name'], np.array(source['vertices']), np.array(source['normals']),
                None, np.array(source['uvs']), np.array(source['triangles']), properties)
    if keep is not None:
        mesh.keep_triangles(keep)
    return mesh


def attach(parent, name, mesh, pivot=(0, 0, 0)):
    shape = make_shape(name, mesh)
    shape.translation.x, shape.translation.y, shape.translation.z = -np.array(pivot)
    parent.add_child(shape)
    return shape


def passenger_seat(source, properties):
    mesh = mesh_for(source, properties)
    points = mesh.positions[mesh.tris]
    #the source's only seat, cushion/back/headrest, bounded inside the cab shell
    low, high = np.array((-31, 28, 149)), np.array((18, 64, 203))
    keep = ((points >= low).all(axis=2) & (points <= high).all(axis=2)).all(axis=1)
    mesh.keep_triangles(keep)
    assert len(mesh.tris) >= 50, len(mesh.tris)
    return mesh


def collision(root, donor, wreck, wheels):
    body = clone_block(donor)
    #live tyres meet only vehicles, their full-bump copies meet the fixed world (the contact listener sorts them by
    #list key), the static wreck rests on terrain
    hull = np.array([(x, y, z) for y in (-76, 76) for x, z in
        ((-180, 150), (-170, 126), (126, 126), (153, 143), (153, 187),
         (47, 230), (-88, 237), (-180, 203))], dtype=float)
    chassis, vertices, _ = convex_shape(hull, 5)
    shapes = [chassis]
    def tyre(wheel, lift, terrain):
        center = np.array(wheel['centre'])+(0, 0, lift)
        #fnv convex init (0xccdf20) forces .1; terrain triangles (0xcb0820) add .5
        radius, half = wheel['radius']-((.1+.5) if terrain else .1)*7, wheel['half_width']-.1*7
        points = []
        for side, radial in ((-half, radius-3), (-half+6, radius),
                             (half-6, radius), (half, radius-3)):
            for angle in np.arange(32)*np.pi/16:
                points.append(center + (radial*np.cos(angle), side, radial*np.sin(angle)))
        return convex_shape(np.array(points), N.Fallout3HavokMaterial.MATRUBBERBALL)[0]
    shapes += [tyre(wheel, 0, wreck) for wheel in wheels.values()]
    if not wreck:
        #true size against bare triangles, heightfield terrain pads .5 and meets them a little early
        shapes += [tyre(wheel, BUMP, False) for wheel in wheels.values()]
    compound = N.bhkListShape()
    compound.material.material = 5
    compound.num_sub_shapes = compound.num_unknown_ints = len(shapes)
    compound.sub_shapes.update_size(); compound.unknown_ints.update_size()
    for i, shape in enumerate(shapes):
        compound.sub_shapes[i] = shape
    body.shape = compound
    body.translation.x = body.translation.y = body.translation.z = 0
    body.rotation.x = body.rotation.y = body.rotation.z = 0
    body.rotation.w = 1
    body.mass = MASS
    body.center.x, body.center.y, body.center.z = (0, 0, 65/7)
    extent = np.array((333, 284, 190))/7
    for row in range(3):
        for col in range(4):
            setattr(body.inertia, f'm_{row+1}{col+1}', 0)
    body.inertia.m_11 = MASS*(extent[1]**2+extent[2]**2)/12
    body.inertia.m_22 = MASS*(extent[0]**2+extent[2]**2)/12
    body.inertia.m_33 = MASS*(extent[0]**2+extent[1]**2)/12
    body.motion_system, body.quality_type = 3, 5
    body.linear_damping, body.angular_damping = 0, .05
    body.friction, body.restitution = .8, .04
    for filt in (body.havok_col_filter, body.havok_col_filter_copy):
        filt.layer = 4 if wreck else 35
        filt.flags_and_part_number = 0
    obj = N.bhkCollisionObject()
    obj.target, obj.body, obj.flags = root, body, 13 if wreck else 1
    root.collision_object = obj
    bsx = N.BSXFlags(); bsx.name = b'BSX'; bsx.integer_data = 322 if wreck else 146
    root.add_extra_data(bsx)
    return hull


def build(wreck=False):
    sources = json.loads((WORK/'geometry.json').read_text())
    donor_data = load(ROOT/'mod/meshes/drivables/hotrod/hotrod_onebody.nif')
    donor_root = donor_data.roots[0]
    donor = next(n for n in donor_root.tree() if isinstance(n, N.NiTriShape) and not any(isinstance(p, N.NiAlphaProperty) for p in n.properties))
    data = N.Data(version=0x14020007, user_version=11, user_version_2=34)
    data.header.endian_type = 1
    root = N.BSFadeNode(); root.name = b'DrivablesDynamicWreck' if wreck else b'HummerH1'; root.flags = 14
    data.roots = [root]
    control = root
    if not wreck:
        for name in ('Bip01', 'Base', 'RotControl'):
            node = make_node(name, (0, 0, 0)); control.add_child(node); control = node
    body = make_node('Body', (0, 0, 0)); control.add_child(body)
    properties = {key: material(donor, key, wreck) for key in ('body', 'paint', 'tires')}
    wheels, parents = {}, {}
    for axle, tag in (('F', 'F'), ('R', 'B')):
        for side in ('L', 'R'):
            source = next(s for s in sources if s['name'] == f'wheel_{tag}{side}_tires')
            points = np.array(source['vertices']); low, high = points.min(axis=0), points.max(axis=0)
            pivot = (low+high)/2
            name = axle+side
            wheels[name] = dict(centre=pivot.tolist(), radius=float(max(high[0]-low[0], high[2]-low[2])/2), half_width=float((high[1]-low[1])/2))
            holder = control
            if not wreck and axle == 'F':
                holder = make_node('Steer'+name, pivot); control.add_child(holder)
            spin = make_node('Wheel'+name, (0, 0, 0) if not wreck and axle == 'F' else pivot)
            holder.add_child(spin); parents[tag+side] = (spin, pivot)
            if not wreck:
                spin.add_child(make_node('DrvWheelRest', spin.translation.as_tuple()))
    for source in sources:
        name, key = source['name'], source['material']
        #the glows are source-game flare cards, the solid lamp lenses are in the body
        if key == 'lights':
            continue
        if key == 'glass':
            if wreck:
                continue
            mesh = mesh_for(source, [])
            labels = components(mesh)
            selections = {name: np.zeros(len(mesh.tris), dtype=bool) for name in GLASS}
            for group in np.unique(labels):
                p = mesh.positions[labels == group]; centre = (p.min(axis=0)+p.max(axis=0))/2
                pane = 'HummerGlassFront' if centre[0] > 40 else 'HummerGlass'+('Rear' if centre[0] < -10 else '')+('Left' if centre[1] > 0 else 'Right')
                selections[pane] |= (labels[mesh.tris] == group).all(axis=1)
            for pane, keep in selections.items():
                assert keep.any(), pane
                shape = attach(body, pane, mesh_for(source, [], keep))
                set_glass_material(shape, data, 1 if pane.endswith('Front') else 0)
            continue
        parent, pivot = body, (0, 0, 0)
        if name.startswith('wheel_'):
            parent, pivot = parents[name.split('_')[1]]
        shape_name = {'chassis_carpaint': 'HummerPaint', 'chassis_details': 'HummerDetails'}.get(name,
            'Hummer'+''.join(p.title() for p in name.split('_')))
        attach(parent, shape_name, mesh_for(source, properties[key]), pivot)
    paint = next(s for s in sources if s['name'] == 'chassis_carpaint')
    for i, seat in enumerate(PASSENGERS, 1):
        mesh = passenger_seat(paint, properties['paint'])
        mesh.positions += np.array(seat)-SEAT
        attach(body, 'HummerPassengerSeat'+str(i), mesh)
    if not wreck:
        for i, seat in enumerate((SEAT, *PASSENGERS)):
            body.add_child(make_node('DriverSeat' if i == 0 else 'PassengerSeat'+str(i), seat))
        nodes, node_parents = index_scene(root)
        for side in wheels:
            ensure_emitter('hummer', nodes, node_parents, side, 'TireSmoke', 24, False)
            ensure_emitter('hummer', nodes, node_parents, side, 'TireDust', 4, False)
        ensure_engine_smoke(nodes, node_parents, -170, False)
    hull = collision(root, donor_root.collision_object.body, wreck, wheels)
    from build_marine_apc import scene_metrics
    count, vertices, low, high = scene_metrics(root)
    bound = N.BSBound(); bound.name = b'BBX'
    bound.center.x, bound.center.y, bound.center.z = (low+high)/2
    bound.dimensions.x, bound.dimensions.y, bound.dimensions.z = (high-low)/2
    root.add_extra_data(bound)
    path = OUT/('hummer_hulk.nif' if wreck else 'hummer_onebody.nif')
    OUT.mkdir(parents=True, exist_ok=True)
    with path.open('wb') as stream:
        data.write(stream)
    return dict(file=str(path.relative_to(ROOT)), triangles=count, vertices=vertices,
        minimum=low.tolist(), maximum=high.tolist(), dimensions=(high-low).tolist(),
        wheels=wheels, driver_seat=SEAT, passenger_seats=PASSENGERS,
        support_hull=hull.tolist(), mass=MASS, cg_height=65, glass=() if wreck else GLASS)


def main():
    report = dict(live=build(), wreck=build(True))
    (WORK/'build_report.json').write_text(json.dumps(report, indent=2)+'\n')
    print(json.dumps(report['live'], indent=2))


if __name__ == '__main__':
    main()
