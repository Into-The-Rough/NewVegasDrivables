"""Check private render state, face orientation, dial pivots and camera sightlines."""
import numpy as np
from build_small_plane import ROOT, OUT, N, load, find
from build_small_plane_cockpit import DIALS


def intersections(start, end, triangles):
    direction = end-start
    a = triangles[:, 1]-triangles[:, 0]
    b = triangles[:, 2]-triangles[:, 0]
    p = np.cross(direction, b)
    det = np.einsum('ij,ij->i', a, p)
    valid = abs(det) > 1e-7
    inv = np.where(valid, 1/np.where(valid, det, 1), 0)
    delta = start-triangles[:, 0]
    u = np.einsum('ij,ij->i', delta, p)*inv
    q = np.cross(delta, a)
    v = q@direction*inv
    distance = np.einsum('ij,ij->i', b, q)*inv
    return valid & (u >= 0) & (v >= 0) & (u+v <= 1) & (distance > .001) & (distance < .99)


def main():
    root = load(OUT/'smallplane_onebody.nif').roots[0]
    camera = np.array(find(root, 'PlaneCamera').get_transform(root).get_translation().as_list())
    panel = find(root, 'PlaneInstruments')
    assert panel in find(root, 'Body').children
    assert find(root, 'PlaneCockpitNight').flags & 1
    assert not find(root, 'PlaneCockpitDay').flags & 1
    geometry = []
    for obj in root.tree():
        if not isinstance(obj, N.NiTriBasedGeom) or obj.flags & 1: continue
        if any(isinstance(p, N.NiAlphaProperty) for p in obj.properties): continue
        if obj.name.startswith((b'PlaneFace', b'PlaneNeedle', b'PlaneDialHub')): continue
        points = np.array([(v*obj.get_transform(root)).as_list() for v in obj.data.vertices])
        geometry.append((obj.name, points[np.array(obj.data.get_triangles())]))
    shaders = set()
    for name, _, _, _ in DIALS:
        pivot = find(root, 'PlaneDial'+name)
        assert pivot in panel.children
        assert find(root, 'PlaneNeedleNight'+name).flags & 1
        assert not find(root, 'PlaneNeedleDay'+name).flags & 1
        face = find(root, 'PlaneFace'+name)
        center = np.array((face.data.vertices[0]*face.get_transform(root)).as_list())
        normal = np.array(face.data.normals[0].as_list()) @ np.array(face.get_transform(root).get_matrix_33().as_list())
        assert np.dot(normal, camera-center) > 0, ('inside-out dial', name)
        blockers = [label for label, tris in geometry if intersections(camera, center, tris).any()]
        assert not blockers, ('occluded dial', name, blockers)
        for suffix in ('', 'Lit'):
            obj = find(root, 'PlaneFace'+name+suffix)
            for p in obj.properties:
                if isinstance(p, (N.BSShaderNoLightingProperty, N.BSShaderPPLightingProperty)):
                    assert id(p) not in shaders
                    shaders.add(id(p))
                if isinstance(p, N.BSShaderNoLightingProperty):
                    assert int(p.shader_type) == 33 and p.shader_flags_2.sf_2_z_buffer_write
                    assert not p.shader_flags.sf_vertex_alpha and not p.shader_flags.sf_alpha_texture
                    assert (ROOT/'mod'/p.file_name.decode().replace('\\', '/')).exists()
            assert obj.controller is None and obj.collision_object is None
    print('PASS cockpit: four unobstructed dials, correct normals, private native shaders and hidden night state')


if __name__ == '__main__':
    main()
