"""Split a stock static into the loose piece and the fixed remainder left standing."""
import numpy as np

from build_roadside_burst import N
from build_vehicle_onebody import copy_vertex_data
from build_dynamic_wrecks import shape_for, fit


def subset_shape(geom, triangles):
    used = sorted({v for t in triangles for v in t})
    remap = {old: new for new, old in enumerate(used)}
    shape = N.NiTriShape()
    shape.name = geom.name
    shape.flags = geom.flags
    shape.translation.x, shape.translation.y, shape.translation.z = geom.translation.as_tuple()
    shape.rotation = geom.rotation
    shape.scale = geom.scale
    shape.num_properties = geom.num_properties
    shape.properties.update_size()
    for i, prop in enumerate(geom.properties):
        shape.properties[i] = prop
    shape.data = copy_vertex_data(geom.data, used, [tuple(remap[v] for v in t) for t in triangles])
    return shape


def replace_geometry(root, geom, triangles):
    shape = subset_shape(geom, triangles)
    for i, child in enumerate(root.children):
        if child is geom:
            root.children[i] = shape
            return shape
    raise AssertionError('geometry is not a root child')


def fixed_shape(groups, material):
    #the stock fixed body keeps its static settings, only its shape loses the loose piece
    shapes = []
    for group in groups:
        ps = np.unique(np.array(group), axis=0)
        ps[:, 2] = np.maximum(ps[:, 2], 0.5)
        vertices, hull = fit(ps / 7.0)
        shapes.append(shape_for(vertices, hull, material))
    compound = N.bhkListShape()
    compound.material.material = material
    compound.num_sub_shapes = compound.num_unknown_ints = len(shapes)
    compound.sub_shapes.update_size()
    compound.unknown_ints.update_size()
    for i, shape in enumerate(shapes):
        compound.sub_shapes[i] = shape
    return compound
