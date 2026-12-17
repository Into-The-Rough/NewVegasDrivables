"""Assemble DeSoto's existing road-vehicle rig, collision and FX contracts."""
import os
import sys
from pathlib import Path
if os.environ.get('PYTHONHASHSEED')!='0':
    os.execve(sys.executable,[sys.executable]+sys.argv,dict(os.environ,PYTHONHASHSEED='0'))
import build_vehicle_onebody as one
import build_phys_proxy as physics
import build_skeleton_collision as skeleton
import add_tire_fx_nodes as fx
import add_vehicle_headlights as lights
import add_vehicle_headlamp_lenses as lenses
ROOT=Path(__file__).resolve().parents[1]

def rear_lamps(path):
    model=one.load(path);root=model.roots[0];body=one.named_nodes(root,'Body')[0]
    source=next(b for b in root.tree() if getattr(b,'name',None)==b'DeSotoBody')
    rear_tris=[tuple((-v[0],v[1],v[2]) for v in tri) for tri in lights.tri_list(source,root)]
    for name,height,colour in [('BrakeLights',67,(1,.015,.003)),('ReverseLights',49.5,(1,.9,.72))]:
        parent=fx.make_node(name,(0,0,0));parent.flags=15
        for side in (-1,1):
            shape=one.NifFormat.NiTriShape();shape.name=f'{name}Glow{side}'.encode();shape.flags=14
            shape.rotation.set_identity();shape.rotation.m_11=-1;shape.rotation.m_22=-1
            shape.scale=1
            surface=lights.face_x(rear_tris,side*75.2,height);assert surface is not None
            shape.translation.x=-surface-.7
            shape.translation.y=side*75.2;shape.translation.z=height
            shape.data=lenses.build_glow_disc(4.5)
            props=one.lamp_properties(colour);shape.num_properties=len(props);shape.properties.update_size()
            for i,prop in enumerate(props):shape.properties[i]=prop
            parent.add_child(shape)
        body.add_child(parent)
    with path.open('wb') as stream:model.write(stream)

def main():
    fx.TARGETS['desoto']=(Path('mod/meshes/drivables/desoto/skeleton.nif'),('FL','FR','RL','RR'),145.0)
    fx.process_target('desoto',False,None)
    print(skeleton.build('desoto',3,11,True))
    physics.build('desoto','',True,False,1800,19,35,20,0,'',False)
    physics.build('desoto','',True,False,1800,0,0,0,0,'desoto_parkedproxy.nif',True)
    one.SPECS['desoto']=(1800,5)
    one.build('desoto')
    os.chdir(ROOT)
    path='mod/meshes/drivables/desoto/desoto_onebody.nif'
    lights.LAMPS={path:((67.6,61.85),(-67.6,61.85))}
    lenses.DISC_RADIUS={'desoto':6.2}
    lenses.fresh_glow_props=lambda: one.lamp_properties((1,.93,.72))
    sys.argv=[sys.argv[0],'desoto'];lights.main();lenses.main()
    rear_lamps(ROOT/path)
if __name__=='__main__':main()
