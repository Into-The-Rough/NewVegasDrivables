"""Build a small finite hoof puff from vanilla dust artwork."""
import argparse,io,os,sys
from pathlib import Path
if os.environ.get('PYTHONHASHSEED')!='0':
    os.execve(sys.executable,[sys.executable]+sys.argv,dict(os.environ,PYTHONHASHSEED='0'))
from build_roadside_burst import BSA,BSAReader,N,read,node,build_system,DUST,PARTICLE_FLAGS
from make_esp import write_atomic
ROOT=Path(__file__).resolve().parents[1]
OUTPUT=ROOT/'mod/meshes/drivables/effects/horse_hoof_dust.nif'
LIFETIME=.85

def build():
    blob=BSAReader(str(BSA)).extract(DUST);data=read(blob);root=node('HorseHoofDust');data.roots=[root]
    build_system(blob,b'pTornadoWisps','HoofDust',root,None,5,(0,0,24),12,.62,(.57,.46,.32,.8),True)
    obj=root.children[0];emitter=next(m for m in obj.modifiers if isinstance(m,N.NiPSysEmitter))
    emitter.radius=2;emitter.height=1;emitter.speed_variation=4;emitter.radius_variation=3
    emitter.life_span_variation=.12
    birth=obj.controller;birth.stop_time=birth.next_controller.stop_time=LIFETIME
    for key,(t,v) in zip(birth.interpolator.data.data.keys,((0,50),(.1,50),(.101,0),(LIFETIME,0))):key.time,key.value=t,v
    for m in obj.modifiers:
        if isinstance(m,N.NiPSysGrowFadeModifier):m.grow_time=.035;m.fade_time=.24
        if isinstance(m,N.BSPSysSimpleColorModifier):m.fade_in_percent=.05;m.fade_out_percent=.6
    stream=io.BytesIO();data.write(stream);result=stream.getvalue();check=read(result)
    parts=[o for o in check.get_global_iterator() if isinstance(o,N.NiParticleSystem)]
    assert len(parts)==1 and parts[0].world_space and parts[0].data.bs_max_vertices==9
    assert not parts[0].data.num_active
    e=next(m for m in parts[0].modifiers if isinstance(m,N.NiPSysEmitter))
    assert .101+e.life_span+e.life_span_variation*.5<LIFETIME
    #fxwisps02 peaks at alpha 137/255; preserve readable contrast after modulation
    color=next(m for m in parts[0].modifiers if isinstance(m,N.BSPSysSimpleColorModifier))
    assert color.colors[1].a*137/255 >= .4 and e.initial_radius >= 10
    c=parts[0].controller
    assert c.flags==c.next_controller.flags==PARTICLE_FLAGS
    assert abs(c.stop_time-LIFETIME)<1e-6 and abs(c.next_controller.stop_time-LIFETIME)<1e-6
    assert c.interpolator.data.data.keys[-1].value==c.interpolator.data.data.keys[-2].value==0
    assert not any(isinstance(o,(N.bhkCollisionObject,N.NiPSysSpawnModifier,N.BSMasterParticleSystem)) for o in check.get_global_iterator())
    return result
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--check',action='store_true');args=p.parse_args();result=build()
    if args.check:assert OUTPUT.read_bytes()==result,'stale hoof dust'
    else:write_atomic(OUTPUT,result)
    print('hoof dust PASS: 100ms emission, 9 particle cap, 850ms effect, readable wisps opacity')
