import os
import sys
from pathlib import Path

if os.environ.get('PYTHONHASHSEED') != '0':
    env = os.environ.copy()
    env['PYTHONHASHSEED'] = '0'
    os.execve(sys.executable, [sys.executable, *sys.argv], env)

import add_tire_fx_nodes as fx
import build_vehicle_onebody as onebody


def add_lamps():
    from pyffi.formats.nif import NifFormat as N
    path = onebody.ROOT/'mod/meshes/drivables/interceptor/interceptor_onebody.nif'
    data = onebody.load(path)
    root = data.roots[0]
    body = onebody.named_nodes(root, 'Body')[0]
    for side, y in (('L', 54.0), ('R', -54.0)):
        body.add_child(fx.make_node('Headlight'+side, (199.0,y,65.0)))
    source = next(b for b in root.tree() if isinstance(b,N.NiTriShape) and b.name == b'InterceptorLights')
    triangles = []
    for triangle in source.data.get_triangles():
        vertices = [source.data.vertices[i] for i in triangle]
        normals = [source.data.normals[i] for i in triangle]
        if all(v.x < -198 and 66 < v.z < 80 for v in vertices) and sum(n.x for n in normals)<-1.5:
            triangles.append(triangle)
    if not triangles:
        raise ValueError('no rear lamp surfaces found')
    used = sorted({i for triangle in triangles for i in triangle})
    remap = {v:i for i,v in enumerate(used)}
    geometry = onebody.copy_vertex_data(source.data,used,[tuple(remap[i] for i in t) for t in triangles])
    geometry.has_vertex_colors = True
    geometry.vertex_colors.update_size()
    for colour in geometry.vertex_colors:
        colour.r = colour.g = colour.b = colour.a = 1.0
    for v,n in zip(geometry.vertices,geometry.normals):
        v.x += n.x*.25
        v.y += n.y*.25
        v.z += n.z*.25
    onebody.set_bound(geometry)
    glow = N.NiTriShape()
    glow.name = b'RearLampBrakeGlow'
    glow.flags = 14
    glow.rotation.set_identity()
    glow.scale = 1
    glow.data = geometry
    properties = onebody.lamp_properties((1.0,.055,.025))
    glow.num_properties = len(properties)
    glow.properties.update_size()
    for i,prop in enumerate(properties):
        glow.properties[i] = prop
    brake = fx.make_node('BrakeLights',(0,0,0))
    brake.flags |= 1
    brake.add_child(glow)
    body.add_child(brake)
    with path.open('wb') as stream:
        data.write(stream)
    print(f'interceptor lamps: two headlight anchors, {len(triangles)} rear brake glow triangles')


def main():
    fx.TARGETS['interceptor'] = (Path('mod/meshes/drivables/interceptor/skeleton.nif'),
        ('FL','FR','RL','RR'), 120.0)
    fx.process_target('interceptor',False,120.0)
    onebody.SPECS['interceptor'] = (1700.0,5.0)
    onebody.build('interceptor')
    add_lamps()


if __name__ == '__main__':
    main()
