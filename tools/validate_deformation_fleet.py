#!/usr/bin/env python3
"""Check the fleet's rigid conversion against the original skin at closed/open poses."""

import json
from pathlib import Path
import struct

import numpy as np
from pyffi.formats.nif import NifFormat as N
from prepare_deformation_fleet import ROOT, WORK, SHELLS, named, one, usable_triangles
from build_vehicle_onebody import load
from build_vehicle_door_props import rigid_owner


def vertices(shape, root):
    p, n = shape.get_skin_deformation()
    transform = shape.get_transform(root)
    rotation = transform.get_matrix_33()
    return np.array([(v*transform).as_list() for v in p]), np.array([(v*rotation).as_list() for v in n])


def diffuse(shape):
    #a part moved onto another sheet since the conversion maps its uvs afresh
    return next((bytes(p.texture_set.textures[0]) for p in shape.properties
        if isinstance(p, N.BSShaderPPLightingProperty) and p.texture_set), b'')


def check_car(vehicle):
    relative = Path(f'mod/meshes/drivables/{vehicle}/{vehicle}_onebody.nif')
    before = load(WORK/'before'/relative)
    after = load(ROOT/relative)
    oldroot, newroot = before.roots[0], after.roots[0]
    oldnames, newnames = named(oldroot), named(newroot)
    converted = [one(oldnames, key) for key in SHELLS[vehicle] if key in oldnames and one(oldnames, key).skin_instance]
    maximum = 0.0
    for key in SHELLS[vehicle]:
        #parts authored after the rigid conversion have no skinned original to match
        if key not in oldnames and key+'_Body' not in oldnames:
            continue
        source = one(oldnames, key if key in oldnames else key+'_Body')
        if source in converted:
            continue
        part = one(newnames, source.name.decode())
        triangles = list(source.data.get_triangles())
        if vehicle != 'patrol_car':
            triangles = usable_triangles(source.data, triangles)
        oldindices, newindices = np.array(triangles), np.array(part.data.get_triangles())
        assert oldindices.shape == newindices.shape
        assert source.get_transform(oldroot).as_list() == part.get_transform(newroot).as_list()
        for attr in ('vertices', 'normals', 'bitangents', 'tangents', 'vertex_colors'):
            def values(v):
                return (v.r, v.g, v.b, v.a) if attr == 'vertex_colors' else v.as_list()
            old = np.array([values(v) for v in getattr(source.data, attr)])
            new = np.array([values(v) for v in getattr(part.data, attr)])
            if not len(old):
                assert not len(new)
                continue
            assert np.array_equal(old[oldindices], new[newindices]), (vehicle, key, attr)
        if diffuse(source) == diffuse(part):
            old = np.array([v.as_list() for v in source.data.uv_sets[0]])
            new = np.array([v.as_list() for v in part.data.uv_sets[0]])
            assert np.array_equal(old[oldindices], new[newindices])
    for angle in (0, 60):
        if angle:
            radians = np.radians(angle)
            for names in (oldnames, newnames):
                for key in ('DoorFL', 'DoorFR'):
                    if key not in names:
                        continue
                    node = one(names, key)
                    node.rotation.set_identity()
                    node.rotation.m_11 = node.rotation.m_22 = np.cos(radians)
                    node.rotation.m_12 = np.sin(radians)
                    node.rotation.m_21 = -np.sin(radians)
        for source in converted:
            owners = rigid_owner(source)
            groups = {}
            for triangle in source.data.get_triangles():
                owner = {owners[v] for v in triangle}
                assert len(owner) == 1
                groups.setdefault(owner.pop(), []).append(triangle)
            oldpos, oldnorm = vertices(source, oldroot)
            for bone, triangles in groups.items():
                key = source.name.decode()
                if len(groups) > 1:
                    key += '_'+source.skin_instance.bones[bone].name.decode()
                part = one(newnames, key)
                assert not part.skin_instance
                if source.skin_instance.bones[bone].name == b'Body' and vehicle != 'patrol_car':
                    triangles = usable_triangles(source.data, triangles)
                newpos, newnorm = vertices(part, newroot)
                oldindices, newindices = np.array(triangles), np.array(part.data.get_triangles())
                assert oldindices.shape == newindices.shape
                position_error = float(np.max(np.abs(oldpos[oldindices]-newpos[newindices])))
                normal_error = float(np.max(np.abs(oldnorm[oldindices]-newnorm[newindices])))
                assert position_error < .001 and normal_error < .0001, (vehicle, key, angle, position_error, normal_error)
                maximum = max(maximum, position_error)
                if diffuse(source) == diffuse(part):
                    oldu = np.array([uv.as_list() for uv in source.data.uv_sets[0]])
                    newu = np.array([uv.as_list() for uv in part.data.uv_sets[0]])
                    assert np.array_equal(oldu[oldindices], newu[newindices])
    print(vehicle, 'converted', [s.name.decode() for s in converted], 'closed/open position error', maximum, flush=True)
    return dict(vehicle=vehicle, converted=[s.name.decode() for s in converted], maximum_error=maximum)


def main():
    profiles = json.loads((WORK/'profiles.json').read_text())
    for profile in profiles:
        for part in profile['parts']:
            matrix = np.array(part['transform'])
            scale = float(np.linalg.norm(matrix[0,:3]))
            rotation = (matrix[:3,:3]/scale).T
            pose = (*rotation.flatten(), *matrix[3,:3], scale)
            (WORK/part['binary']).with_suffix('.pose').write_bytes(struct.pack('<13f', *pose))
    results = [check_car(profile['vehicle']) for profile in profiles]
    (WORK/'pose-validation.json').write_text(json.dumps(results, indent=2)+'\n')


if __name__ == '__main__':
    main()
