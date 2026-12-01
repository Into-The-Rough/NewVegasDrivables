import json
from pathlib import Path
import numpy as np
from pyffi.formats.nif import NifFormat as N
from build_vehicle_onebody import load, world_map, transform_point
from validate_hotrod_wheel_lighting import validate_shape
from build_truck_puncture import validate_wheel
from build_vehicle_door_props import validate_prop

ROOT=Path(__file__).resolve().parents[1]
MESH=ROOT/'mod/meshes/drivables/interceptor'
WORK=ROOT/'assets/work/interceptor'


def surface(root):
    area=0.0;moment=np.zeros(3);bounds=[]
    worlds=world_map(root)
    for shape in root.tree():
        if not isinstance(shape,N.NiTriShape):continue
        name=shape.name.decode()
        if name.endswith('Inner') or name.startswith(('Head','RearLamp','DrvDirt')):continue
        if name.startswith('InterceptorGlass') and name != 'InterceptorGlassFront':continue
        if name == 'InterceptorBayShell':continue
        vertices=np.array([transform_point(worlds[id(shape)],v) for v in shape.data.vertices])
        faces=vertices[np.array(list(shape.data.get_triangles()))]
        weights=np.linalg.norm(np.cross(faces[:,1]-faces[:,0],faces[:,2]-faces[:,0]),axis=1)*.5
        area+=weights.sum();moment+=(faces.mean(axis=1)*weights[:,None]).sum(axis=0)
        bounds.extend(vertices)
    bounds=np.array(bounds)
    return area,moment/area,bounds.min(axis=0),bounds.max(axis=0)


def main():
    from validate_interceptor_glass import validate as validate_glass
    validate_glass()
    from validate_interceptor_engine_bay import validate as validate_bay
    validate_bay()
    model=load(MESH/'interceptor_onebody.nif');root=model.roots[0]
    nodes={b.name.decode():b for b in root.tree() if getattr(b,'name',b'')}
    report=json.loads((WORK/'parts_report.json').read_text())
    before=surface(load(MESH/'interceptor.nif').roots[0]);after=surface(root)
    assert abs(before[0]-after[0])/before[0]<1e-6,(before[0],after[0])
    assert np.max(np.abs(before[1]-after[1]))<.001
    for axis in (2,3):assert np.max(np.abs(before[axis]-after[axis]))<.01
    wheels=[]
    for side in ('FL','FR','RL','RR'):
        wheel=nodes['Wheel'+side];shape=nodes['Wheel'+side+'Tyres']
        wheels.append(validate_wheel(wheel,shape))
        validate_shape(shape)
    for row in report['parts']:
        node=nodes[row['node']]
        assert isinstance(node,N.NiNode) and node.num_children
        assert np.max(np.abs(np.array(node.translation.as_tuple())-row['pivot']))<.001
        prop=load(ROOT/'mod/meshes'/row['path'])
        assert prop.roots[0].name.decode()==row['marker']
        result=dict(row,path=ROOT/'mod/meshes'/row['path'],door=row['node'],collision_y=(-87.7206,87.7206))
        validate_prop(result)
    for side in ('L','R'):
        anchor=nodes['Headlight'+side]
        assert 185<anchor.translation.x<205 and abs(anchor.translation.z-56.7)<.01
        for prefix in ('HeadlightCone','HeadlampDead','HeadlampGlow'):
            shape=nodes[prefix+side]
            assert isinstance(shape,N.NiTriShape) and shape in anchor.children and shape.flags&1
            assert shape.data.num_triangles
        for prefix in ('RearLampBrakeGlow','RearLampReverseGlow'):
            assert nodes[prefix+side].data.num_triangles
    assert nodes['BrakeLights'].flags&1 and nodes['ReverseLights'].flags&1
    for side in (0,1):
        assert nodes[f'RearLampDead{side}Brake'].flags&1
        assert nodes[f'RearLampDead{side}Reverse'].flags&1
    steering=nodes['SteeringWheel']
    assert sum(s.data.num_triangles for s in steering.children)==576
    assert abs(sum(v*v for v in report['steering']['axis'])-1)<.000001
    bodies=[b for b in model.get_global_iterator() if isinstance(b,N.bhkRigidBody)]
    assert len(bodies)==1 and bodies[0].mass==1700 and bodies[0].havok_col_filter.layer==35
    output=dict(passed=True,surface_area_relative_error=abs(before[0]-after[0])/before[0],
        surface_centroid_error=np.max(np.abs(before[1]-after[1])),tyres=wheels,
        props=len(report['parts']),steering_triangles=576,headlights=2,rear_lamp_sides=2)
    (WORK/'parts_validation.json').write_text(json.dumps(output,indent=2)+'\n')
    print('Interceptor: closed surfaces, five detachable props, doors/bonnet/steering, four puncture rigs and full lights passed')


if __name__=='__main__':main()
