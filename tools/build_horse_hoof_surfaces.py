"""Build finite vanilla-artwork snow powder and water hoof impacts."""
import argparse,io,os,sys
from pathlib import Path
if os.environ.get('PYTHONHASHSEED')!='0':
    os.execve(sys.executable,[sys.executable]+sys.argv,dict(os.environ,PYTHONHASHSEED='0'))
from build_roadside_burst import BSA,BSAReader,N,read,node,build_system,PARTICLE_FLAGS
from make_esp import write_atomic
ROOT=Path(__file__).resolve().parents[1]
DEST=ROOT/'mod/meshes/drivables/effects'
LIFETIME=.85


def serialize(data):
    out=io.BytesIO();data.write(out);return out.getvalue()


def snow():
    data=read((DEST/'horse_hoof_dust.nif').read_bytes());root,=data.roots
    root.name=b'HorseHoofSnow'
    obj=root.children[0];obj.name=b'HoofSnow'
    for m in obj.modifiers:
        if isinstance(m,N.NiPSysEmitter):
            m.initial_color.r,m.initial_color.g,m.initial_color.b=.88,.92,.98
        if isinstance(m,N.BSPSysSimpleColorModifier):
            for c in m.colors:c.r,c.g,c.b=.88,.92,.98
    return serialize(data)


def water():
    archive=BSAReader(str(BSA));blob=archive.extract('meshes/effects/watersplash.nif')
    data=read(blob);root=node('HorseHoofWater');data.roots=[root]
    gravity=node('Gravity');root.add_child(gravity)
    for donor,name,count,radius,speed,life in [
        (b'pWater02','HoofSplash',5,8,55,.40),
        (b'pWaterSmall','HoofDrops',7,1.5,70,.46)]:
        build_system(blob,donor,name,root,gravity,count,(0,0,speed),radius,life,(.86,.93,1,.85),False)
        obj=root.children[-1]
        for m in obj.modifiers:
            if isinstance(m,N.NiPSysEmitter):
                m.radius=2.5;m.height=1;m.speed_variation=speed*.2
                m.declination=.5;m.declination_variation=.35;m.planar_angle_variation=6.283185307
                m.life_span_variation=.08
            if isinstance(m,N.NiPSysGravityModifier):m.strength=160
            if isinstance(m,N.NiPSysGrowFadeModifier):m.grow_time=.02;m.fade_time=.15
        birth=obj.controller;birth.stop_time=birth.next_controller.stop_time=LIFETIME
        for k,(t,v) in zip(birth.interpolator.data.data.keys,((0,count/.10),(.10,count/.10),(.101,0),(LIFETIME,0))):k.time,k.value=t,v
    #keep the vanilla ring geometry, texture and controllers; discard addon dispatch nodes
    ripple=read(archive.extract('meshes/effects/impactwatersplashsm.nif'))
    ring=next(o for o in ripple.get_global_iterator() if isinstance(o,N.NiNode) and o.name==b'WaterRipple04')
    ring.name=b'HoofRipple';ring.translation.x=ring.translation.y=ring.translation.z=0
    transform=ring.controller;transform.flags=PARTICLE_FLAGS;transform.stop_time=.7
    for k,(t,v) in zip(transform.interpolator.data.scales.keys,((0,.3),(.7,1.15))):k.time,k.value=t,v
    for o in ring.get_global_iterator():
        if isinstance(o,N.NiAlphaController):
            o.flags=PARTICLE_FLAGS;o.stop_time=.7
            for k,(t,v) in zip(o.interpolator.data.data.keys,((0,0),(.06,.65),(.7,0))):k.time,k.value=t,v
    root.add_child(ring)
    return serialize(data)


def validate(blob,kind):
    data=read(blob);root,=data.roots;objects=list(data.get_global_iterator())
    parts=[o for o in objects if isinstance(o,N.NiParticleSystem)]
    assert len(parts)==(1 if kind=='snow' else 2)
    assert sum(p.data.bs_max_vertices for p in parts)==(9 if kind=='snow' else 20)
    assert not any(isinstance(o,(N.NiControllerManager,N.BSMasterParticleSystem,N.BSValueNode,N.bhkCollisionObject,N.NiPSysSpawnModifier,N.NiPSysColliderManager)) for o in objects)
    for p in parts:
        assert p.world_space and p.data.num_active==0
        birth=p.controller;update=birth.next_controller
        assert birth.flags==update.flags==PARTICLE_FLAGS and birth.target is p and update.target is p
        assert abs(birth.stop_time-LIFETIME)<1e-6 and abs(update.stop_time-LIFETIME)<1e-6
        assert birth.visibility_interpolator.bool_value
        emitter=next(m for m in p.modifiers if isinstance(m,N.NiPSysEmitter))
        assert emitter.emitter_object is root and birth.modifier_name==emitter.name
        assert .101+emitter.life_span+emitter.life_span_variation*.5<LIFETIME
        keys=birth.interpolator.data.data.keys
        births=sum((b.time-a.time)*(a.value+b.value)*.5 for a,b in zip(keys,keys[1:]))
        assert 4.9<births<7.1 and keys[-1].value==keys[-2].value==0
        for m in p.modifiers:
            assert m.active and m.target is p
            if isinstance(m,N.NiPSysGravityModifier):assert m.gravity_object is not root and m.gravity_object in objects
            if isinstance(m,N.NiPSysAgeDeathModifier):assert not m.spawn_on_death and m.spawn_modifier is None
    if kind=='water':
        ring=next(o for o in objects if isinstance(o,N.NiNode) and o.name==b'HoofRipple')
        assert ring.controller.flags==PARTICLE_FLAGS and ring.controller.target is ring
        alpha,=[o for o in objects if isinstance(o,N.NiAlphaController)]
        assert alpha.flags==PARTICLE_FLAGS and alpha.interpolator.data.data.keys[-1].value==0
        assert alpha.stop_time<LIFETIME and ring.controller.stop_time<LIFETIME
    print(f'PASS {kind}: finite emission/controllers, native artwork, targets and caps')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--check',action='store_true');args=parser.parse_args()
    for kind,builder in [('snow',snow),('water',water)]:
        blob=builder();validate(blob,kind);path=DEST/f'horse_hoof_{kind}.nif'
        if args.check:assert path.read_bytes()==blob,f'stale {path}'
        else:write_atomic(path,blob)
