"""Build the steady mist and drops a wheel throws up from a wet road."""
import argparse,io,os,sys
from pathlib import Path
if os.environ.get('PYTHONHASHSEED')!='0':
    os.execve(sys.executable,[sys.executable]+sys.argv,dict(os.environ,PYTHONHASHSEED='0'))
from build_roadside_burst import BSA,BSAReader,N,read,node,build_system,PARTICLE_FLAGS
from make_esp import write_atomic
ROOT=Path(__file__).resolve().parents[1]
DEST=ROOT/'mod/meshes/drivables/effects/wheel_spray.nif'
#the emitter runs for EMIT seconds so effects spawned that far apart join into one stream
EMIT=.8
LIFETIME=1.15
#donor, name, births a second, particle radius, launch speed, seconds alive, alpha
SYSTEMS=[
    (b'pWater02','SprayMist',50,23,175,.30,.5),
    (b'pWaterSmall','SprayDrops',40,1.9,230,.30,.8)]


def build():
    blob=BSAReader(str(BSA)).extract('meshes/effects/watersplash.nif')
    data=read(blob);root=node('WheelSpray');data.roots=[root]
    gravity=node('Gravity');root.add_child(gravity)
    for donor,name,rate,radius,speed,life,alpha in SYSTEMS:
        count=int(rate*(life+.06)+.999)
        #x runs along the vehicle, so the sheet leaves up and to the rear
        build_system(blob,donor,name,root,gravity,count,(-.55*speed,0,.835*speed),radius,life,(.86,.93,1,alpha),False)
        obj=root.children[-1]
        for m in obj.modifiers:
            if isinstance(m,N.NiPSysEmitter):
                m.radius=6;m.height=1;m.speed_variation=speed*.35
                m.declination_variation=.3;m.planar_angle_variation=.5
                m.life_span_variation=.06
            if isinstance(m,N.NiPSysGravityModifier):m.strength=220
            if isinstance(m,N.NiPSysGrowFadeModifier):m.grow_time=.05;m.fade_time=.16
        birth=obj.controller;birth.stop_time=birth.next_controller.stop_time=LIFETIME
        for k,(t,v) in zip(birth.interpolator.data.data.keys,((0,rate),(EMIT,rate),(EMIT+.001,0),(LIFETIME,0))):k.time,k.value=t,v
    out=io.BytesIO();data.write(out);return out.getvalue()


def validate(blob):
    data=read(blob);root,=data.roots;objects=list(data.get_global_iterator())
    parts=[o for o in objects if isinstance(o,N.NiParticleSystem)]
    assert len(parts)==len(SYSTEMS)
    assert not any(isinstance(o,(N.NiControllerManager,N.BSMasterParticleSystem,N.BSValueNode,N.bhkCollisionObject,N.NiPSysSpawnModifier,N.NiPSysColliderManager,N.NiTriStrips)) for o in objects)
    for p,(donor,name,rate,radius,speed,life,alpha) in zip(parts,SYSTEMS):
        assert p.world_space and p.data.num_active==0 and p.name==name.encode()
        birth=p.controller;update=birth.next_controller
        assert birth.flags==update.flags==PARTICLE_FLAGS and birth.target is p and update.target is p
        assert abs(birth.stop_time-LIFETIME)<1e-6 and abs(update.stop_time-LIFETIME)<1e-6
        assert birth.visibility_interpolator.bool_value
        emitter=next(m for m in p.modifiers if isinstance(m,N.NiPSysEmitter))
        assert emitter.emitter_object is root and birth.modifier_name==emitter.name
        #the last particle is gone before the engine deletes the effect
        assert EMIT+.001+emitter.life_span+emitter.life_span_variation*.5<LIFETIME
        assert p.data.bs_max_vertices>=rate*(emitter.life_span+emitter.life_span_variation*.5)
        keys=birth.interpolator.data.data.keys
        assert len(keys)==4 and keys[0].value==keys[1].value==rate and keys[-1].value==keys[-2].value==0
        assert abs(keys[1].time-EMIT)<1e-6
        for m in p.modifiers:
            assert m.active and m.target is p
            if isinstance(m,N.NiPSysGravityModifier):assert m.gravity_object is not root and m.gravity_object in objects
            if isinstance(m,N.NiPSysAgeDeathModifier):assert not m.spawn_on_death and m.spawn_modifier is None
    print('PASS wheel spray: steady emission to the join, finite controllers, native artwork, no ground ring')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--check',action='store_true');args=parser.parse_args()
    blob=build();validate(blob)
    if args.check:assert DEST.read_bytes()==blob,f'stale {DEST}'
    else:write_atomic(DEST,blob)
