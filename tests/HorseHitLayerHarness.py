"""A hit on a moving horse flinches the neck, head and tail over the gait; a standing hit plays the full clip.

Checks the stripped clips against their sources and the skeleton, runs the production private sequence
player and hit layer against the shared native ownership fixture, and pins the HorseMount wiring:
the legs at the start pick the layer, a full clip hands over at its own phase once the legs move,
a body layer never takes the legs, and no gait or life tier starts under the flinch.
"""
import ast
import hashlib
import io
import json
import re
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from build_horse_mounted_pat import rotation_at  # noqa: E402

HORSE = ROOT / 'mod/meshes/drivables/hap_horse'
CLIPS = (('HitFrontLeft', 'hit_front_left'), ('HitFrontRight', 'hit_front_right'), ('HitLeft', 'hit_left'),
         ('HitRight', 'hit_right'), ('HitBackLeft', 'hit_back_left'), ('HitBackRight', 'hit_back_right'))


def flat(text):
    return re.sub(r'\s+', '', text)


def read(path):
    data = N.Data()
    data.read(io.BytesIO(Path(path).read_bytes()))
    assert len(data.roots) == 1
    return data.roots[0]


def descriptor_bones():
    text = (ROOT / 'drivables/HorseReactionClips.h').read_text()
    body = re.search(r'kFlinch\[\]\s*=\s*\{(.*?)\};', text, re.S).group(1)
    seconds = {m.group(1): float(m.group(2)) for m in re.finditer(r'Hit\("(\w+)",\s*([0-9.]+)f\)', text)}
    return re.findall(r'"([^"]+)"', body), seconds


def skeleton_subtrees():
    root = read(HORSE / 'skeleton.nif')
    under = {}

    def walk(node):
        names = [node.name.decode()]
        for child in node.children:
            if isinstance(child, N.NiNode):
                names += walk(child)
        under[node.name.decode()] = names
        return names
    walk(root)
    return under


def assets():
    bones, seconds = descriptor_bones()
    assert len(bones) == 12 and len(set(bones)) == 12
    under = skeleton_subtrees()
    carried = ('Thigh', 'Calf', 'Foot', 'Clavicle', 'UpperArm', 'Forearm', 'Hand', 'DrvHorseSaddle',
               'MountPoint', 'Stirrup', 'DrvHorseReinGrip')
    for bone in bones:
        assert bone in under, bone
        hits = [n for n in under[bone] if any(word in n for word in carried)]
        assert not hits, f'{bone} carries {hits}'
    for keep in ('Bip01', 'Bip01 NonAccum', 'Bip01 Spine0', 'Bip01 Pelvis', 'Bip01 Spine', 'Bip01 Spine1', 'Bip01 Spine2'):
        assert keep not in bones, keep
    manifest = json.loads((ROOT / 'assets/game/horse-hits/manifest.json').read_text())
    rows = {Path(row['path']).stem: row for row in manifest['files']}
    assert set(rows) == {name for name, _ in CLIPS} == set(seconds)
    for name, source in CLIPS:
        path = HORSE / 'hits' / (name + '.kf')
        raw = path.read_bytes()
        assert hashlib.sha256(raw).hexdigest() == rows[name]['sha256'], name
        seq, src = read(path), read(HORSE / 'actions' / (source + '.kf'))
        assert seq.name.decode() == 'DrvHorseReaction_' + name and seq.target_name == b'Bip01'
        assert seq.start_time == 0 and seq.frequency == 1 and seq.cycle_type == N.CycleType.CYCLECLAMP
        assert seq.text_keys is None or seq.text_keys.num_text_keys == 0
        assert seq.stop_time == src.stop_time, name
        assert abs(seq.stop_time - seconds[name]) < 1e-6, name
        assert sorted(b.node_name.decode() for b in seq.controlled_blocks) == sorted(bones)
        reference = {b.node_name: b.interpolator for b in src.controlled_blocks}
        for block in seq.controlled_blocks:
            assert block.priority == 98 and block.controller_type == b'NiTransformController'
            assert isinstance(block.interpolator, N.NiTransformInterpolator)
            for i in range(31):
                t = min(seq.stop_time * i / 30, seq.stop_time - 1e-4)
                a = rotation_at(block.interpolator, t).as_quat()
                b = rotation_at(reference[block.node_name], t).as_quat()
                assert min(abs(a - b).max(), abs(a + b).max()) < 1e-6, (name, block.node_name, t)
    return bones, seconds


def wiring():
    mount = flat((ROOT / 'drivables/HorseMount.cpp').read_text())
    need = [
        'boolbody=HorseWasMoving((Actor*)horse)&&Drivables::HorseHitLayer::Begin(horse->refID,clip,0);',
        'if(!r.hitBody&&!FormOwned(horseData,horseForm)&&IdleQueue::Available(horseData,horseData->actor))horseData->PlayIdle(horseForm);',
        'if(r.hitBody?Drivables::HorseHitLayer::Playing(r.horseRefID):SequenceActive(horseSeq))r.hitHorseSeen=true;',
        'if(!r.hitBody&&r.hitHorseSeen&&horseData&&HorseWasMoving((Actor*)horse)){',
        'boolbody=Drivables::HorseHitLayer::Begin(r.horseRefID,clip,phase);',
        'if(r.hitBody){IdleCleanup::StopForm(horseData,horseForm);',
        'if(pair.Current()&&r.actionSerial==serial&&r.hitActive&&r.hitBody)Drivables::HorseHitLayer::Begin(r.horseRefID,r.hitClip,r.hitElapsed);',
        'boolmoving=HorseWasMoving(horse);',
        'boolbody=moving&&Drivables::HorseHitLayer::Begin(refID,clip,0);',
        'if(!state.body&&state.seen&&animData&&HorseWasMoving(horse)){',
        'boolbody=Drivables::HorseHitLayer::Begin(refID,clip,phase);',
        'if(finished.body)Drivables::HorseHitLayer::Stop(finished.refID,finished.clip);elseIdleCleanup::StopForm(animData,hitForm);',
        'Drivables::HorseHitLayer::Stop(horseData->actor->refID,clip);',
        'booloverlay=HorseLife::PoseActive(r.slot)||(hitLayer&&!HorseMotion::ReadStatus(r.slot).active);',
        'life.eligible=life.eligible&&HorseMotion::OverlayReady(r.slot)&&!hitLayer;',
        #movement during the hit is unchanged: hits still coast the player and stop the gait bank
        'returns_player.hitActive||ActionCoastsRider(s_player);',
        'boolgaitSafe=r.active&&!r.suspended&&!r.deathActive&&!r.hitActive',
        'boolmoving=gaitSafe&&!signals.soloBusy&&supported&&',
        #the layer is picked from the legs, not from speed or gait
        'if(!SequenceActive(movement))returnfalse;UInt32group=animData->animGroupIDs[AnimData::kSequence_Movement]&0xFF;returngroup!=LivingMount::kIdleGroup;',
        #log lines the game session reads
        '"%s:paired%srequested,horseonthe%s"', '"%s:paired%s%sonthe%safter%.2fs"',
        '"%s:paired%slegsmoving,horsehandedtothebodylayerat%.2fs"', '"horsemount:horse%08Xbegins%sonthe%s"',
        '"horsemount:horse%08X%slegsmoving,handedtothebodylayerat%.2fs"', '"horsemount:horse%08X%s%sonthe%safter%.2fs"',
    ]
    for text in need:
        assert text in mount, text
    #the hit clip and the hit timer stay as they were
    for row in ('{"frontlefthit","SpecialIdle_DrvHorse_Rider_HitFrontLeft.kf","hit_front_left.kf",1.733333f}',
                '{"lefthit","SpecialIdle_DrvHorse_Rider_HitLeft.kf","hit_left.kf",2.166667f}',
                '{"backrighthit","SpecialIdle_DrvHorse_Rider_HitBackRight.kf","hit_back_right.kf",1.433333f}'):
        assert row in mount, row
    begin = mount.index('staticboolBeginHitRider(')
    assert mount.index('boolbody=HorseWasMoving', begin) < mount.index('r.hitBody=body;', begin) < mount.index('RequestHitPair(r,riderData,horseData,clip);', begin)
    layer = flat((ROOT / 'drivables/HorseHitLayer.h').read_text())
    assert 'returnbody?"bodylayer":"fullclip";' in layer
    motion = (ROOT / 'drivables/HorseMotion.cpp').read_text()
    return float(re.search(r'constexpr float kEase = ([0-9.]+)f;', motion).group(1))


def fixture_source():
    module = ast.parse((ROOT / 'tests/HorseMotionLifetimeHarness.py').read_text())
    fixture = next(ast.literal_eval(n.value) for n in module.body if isinstance(n, ast.Assign)
                   and any(isinstance(t, ast.Name) and t.id == 'fixture' for t in n.targets))
    swaps = [
        ('#include "drivables/HorseMotion.h"', '#include "drivables/HorseReactionAnimation.h"\n#include "drivables/HorseReactionClips.h"\n#include "drivables/HorseHitLayer.h"\n#include "dynamics/HorseHitDirection.h"\n#include <set>'),
        ('static NiFixedString Intern(const char* value){return {value};}', 'static NiFixedString Intern(const char* value){static std::set<std::string> pool;return {pool.insert(value).first->c_str()};}'),
        ('Event {None,Clone,Add,Activate,Deactivate}', 'Event {None,Load,Clone,Add,Activate,Deactivate}'),
        ('unsigned m_uiNumKeys=2;', 'unsigned m_uiNumKeys=0;'),
        ('ControlledBlock blocks[2]', 'ControlledBlock blocks[12]'),
        ('unsigned char priority=90;', 'unsigned char priority=90;void* controller=(void*)1;void* blendInterpolator=(void*)1;'),
        ('void* idTags=blocks;', 'struct IDTag {NiFixedString m_kAVObjectName,m_kCtlrType;}; IDTag tags[12];IDTag* idTags=tags;'),
        ('struct Actor:TESForm {BaseProcess* baseProcess=nullptr;};', 'struct Actor:TESForm {BaseProcess* baseProcess=nullptr;bool dead=false;bool IsDeleted(){return false;}bool GetDisabled(){return false;}bool GetDead(){return dead;}};'),
        ('bool Activate(char,bool,float value,float ease,', 'bool Activate(char priority,bool,float value,float ease,'),
        ('state=ease>0?kState_EaseIn:kState_Animating;weight=value;', 'state=ease>0?kState_EaseIn:kState_Animating;weight=value;activatedPriority=priority;activatedEase=ease;'),
        ('virtual bool Deactivate(float ease,bool){', 'virtual bool Deactivate(float ease,bool){deactivatedEase=ease;'),
        ('auto* copy=new NiControllerSequence;', 'auto* copy=new NiControllerSequence;copy->cycleType=source->cycleType;copy->endKeyTime=source->endKeyTime;'),
    ]
    for old, new in swaps:
        assert fixture.count(old) == 1, old
        fixture = fixture.replace(old, new)
    fixture = fixture.replace('struct NiControllerManager;', 'struct NiControllerManager;\nint activatedPriority=0;float activatedEase=-1,deactivatedEase=-1;', 1)
    a = fixture.index('struct ModelLoader {')
    b = fixture.index('template<class T>', a)
    loader = r'''
struct ModelLoader {
 static constexpr unsigned Count=Drivables::HorseReactionAnimation::Count;
 BSAnimGroupSequence sources[Count];KFModel models[Count];
 ModelLoader(){for(unsigned i=0;i<Count;++i)models[i].controllerSequence=&sources[i];}
 static ModelLoader* GetSingleton(){static ModelLoader loader;return &loader;}
 KFModel* LoadKFModel(const char* path){
  namespace D=Drivables::HorseReactionClips;
  unsigned i=0;
  for(;i<Count;++i){const auto& d=*D::Get(static_cast<Drivables::HorseReactionAnimation::Clip>(i));
   std::string expected=std::string("Meshes\\drivables\\hap_horse\\")+d.directory+"\\"+d.name+".kf";if(expected==path)break;}
  assert(i<Count);const auto& d=*D::Get(static_cast<Drivables::HorseReactionAnimation::Clip>(i));
  auto& s=sources[i];s.cycleType=d.cycle==D::Cycle::Loop?NiControllerSequence::kCycle_Loop:NiControllerSequence::kCycle_Clamp;
  s.endKeyTime=d.nominalDuration;s.numControlledBlocks=d.count;
  for(unsigned j=0;j<d.count;++j){s.blocks[j].priority=98;s.tags[j]={{d.bones[j]},{"NiTransformController"}};}
  Dispatch(Event::Load);return &models[i];
 }
};
'''
    fixture = fixture[:a] + loader + fixture[b:]
    fixture += '\ntemplate<std::size_t N,class... A>void sprintf_s(char(&out)[N],const char* format,A... args){std::snprintf(out,N,format,args...);}\n'
    production = ''
    for name in ('drivables/HorseReactionAnimation.cpp', 'drivables/HorseHitLayer.cpp'):
        production += '\n'.join(line for line in (ROOT / name).read_text().splitlines() if not line.startswith('#include')) + '\n'
    return fixture + '\n#define HORSE_REACTION_ANIMATION_TEST\n' + production


TESTS = r'''
using namespace Drivables::HorseReactionAnimation;
namespace Layer=Drivables::HorseHitLayer;
namespace D=Drivables::HorseReactionClips;
struct Horse {
 Actor actor;BaseProcess process;AnimData data;
 Horse(){actor.refID=1;actor.baseProcess=&process;process.animation=&data;data.actor=&actor;Replace();Drivables::forms[1]=&actor;}
 void Replace(){auto* old=data.nSceneRoot;data.nSceneRoot=new NiNode;data.controllerMngr=data.nSceneRoot->manager;if(old)Release(old);}
 ~Horse(){Reset();Drivables::forms.clear();Release(data.nSceneRoot);}
 NiControllerSequence* Seq(Clip clip){return data.controllerMngr->GetSequenceByName(s_sources[clip].name);}
};
void Near(float a,float b){assert(std::fabs(a-b)<1e-5f);}
int main(){
 for(unsigned dir=0;dir<HorseHitDirection::kDirectionCount;++dir){
  const auto& d=*D::Get(static_cast<Clip>(HitFrontLeft+dir));
  assert(d.lane==Body&&d.target==D::Target::Horse&&d.clock==D::Clock::Own&&d.cycle==D::Cycle::Clamp);
  assert(d.priority==98&&d.interrupts&&!std::strcmp(d.directory,"hits")&&d.count==12);
  assert(d.enterEase<GAIT_FADE&&d.releaseEase==.5f&&d.interruptedEase==.2f);
  for(const char* leg:{"Bip01 Pelvis","Bip01 Spine0","Bip01 Spine","Bip01 Spine1","Bip01 Spine2","Bip01 L Thigh","Bip01 R Clavicle","Bip01 NonAccum"})
   assert(!D::Allows(d,leg));
  assert(D::Overlaps(d,*D::Get(AlarmRide))&&D::Overlaps(d,*D::Get(AlarmStill))&&D::Overlaps(d,*D::Get(Tail)));
  assert(!D::Overlaps(d,*D::Get(CalmRider)));
 }
 for(unsigned i=0;i<HitFrontLeft;++i)for(unsigned j=0;j<HitFrontLeft;++j)
  if(D::Get(static_cast<Clip>(i))->lane!=D::Get(static_cast<Clip>(j))->lane)assert(!D::Overlaps(*D::Get(static_cast<Clip>(i)),*D::Get(static_cast<Clip>(j))));
 {
  //moving hit from the start: the body flinch at the hit's own priority and short ease
  Horse h;assert(!Layer::Playing(1));assert(Layer::Begin(1,HorseHitDirection::kLeft,0));
  auto* seq=h.Seq(HitLeft);assert(seq&&seq->state==NiControllerSequence::kState_EaseIn);
  assert(activatedPriority==98);Near(activatedEase,.1f);Near(seq->lastScaledTime,0);assert(Layer::Playing(1));
  assert(!Layer::Begin(1,HorseHitDirection::kLeft,0));
  //head and tail reactions wait for the flinch
  assert(!Start(1,AlarmRide)&&!Start(1,Tail)&&!Start(1,CareRide));
  seq->lastScaledTime=seq->endKeyTime-.5001f;Update();assert(seq->state==NiControllerSequence::kState_EaseIn);
  seq->lastScaledTime=seq->endKeyTime-.5f;Update();assert(seq->state==NiControllerSequence::kState_EaseOut);Near(deactivatedEase,.5f);
  assert(Layer::Playing(1));seq->state=NiControllerSequence::kState_Inactive;Update();assert(!Layer::Playing(1));
  assert(Start(1,AlarmRide));
 }
 {
  //a full clip handed over mid-hit continues at its phase
  Horse h;assert(Layer::Begin(1,HorseHitDirection::kFrontRight,.7f));Near(h.Seq(HitFrontRight)->lastScaledTime,.7f);
 }
 {
  //a remainder shorter than the release is left to the clip already playing
  Horse h;const auto& d=*D::Get(HitBackLeft);
  assert(!Layer::Begin(1,HorseHitDirection::kBackLeft,d.nominalDuration-d.releaseEase));
  assert(!Layer::Begin(1,HorseHitDirection::kBackLeft,-.1f)&&!Layer::Begin(1,HorseHitDirection::kBackLeft,NAN));
  assert(!Layer::Begin(1,HorseHitDirection::kDirectionCount,0));assert(!Layer::Playing(1));
  assert(Layer::Begin(1,HorseHitDirection::kBackLeft,d.nominalDuration-d.releaseEase-.01f));
 }
 {
  //a reaction already on the head or tail yields to the flinch
  Horse h;assert(Start(1,AlarmStill));assert(Start(1,Tail));
  assert(Layer::Begin(1,HorseHitDirection::kRight,0));
  assert(h.Seq(AlarmStill)->state==NiControllerSequence::kState_EaseOut&&h.Seq(Tail)->state==NiControllerSequence::kState_EaseOut);
  assert(h.Seq(HitRight)->state==NiControllerSequence::kState_EaseIn);
 }
 {
  //stopping the hit eases the flinch out, an already fading flinch keeps its own release
  Horse h;assert(Layer::Begin(1,HorseHitDirection::kFrontLeft,0));Layer::Stop(1,HorseHitDirection::kFrontLeft);
  auto* seq=h.Seq(HitFrontLeft);assert(seq->state==NiControllerSequence::kState_EaseOut);Near(deactivatedEase,.2f);
  deactivatedEase=-1;Layer::Stop(1,HorseHitDirection::kFrontLeft);Near(deactivatedEase,-1);
 }
 {
  //a dead horse drops the flinch at once
  Horse h;assert(Layer::Begin(1,HorseHitDirection::kLeft,0));h.actor.dead=true;Update();
  assert(h.Seq(HitLeft)->state==NiControllerSequence::kState_Inactive);
 }
 assert(liveClones==0);
 std::puts("PASS: body flinch lane, phase, release, pre-emption and stop");
}
'''


def main():
    bones, seconds = assets()
    fade = wiring()
    source = fixture_source().replace('GAIT_FADE', repr(fade) + 'f') + TESTS.replace('GAIT_FADE', repr(fade) + 'f')
    with TemporaryDirectory(prefix='horse-hit-layer-') as tmp:
        src = Path(tmp) / 'test.cpp'
        exe = Path(tmp) / 'test'
        src.write_text(source)
        subprocess.run(['g++', '-std=c++17', '-g', '-fsanitize=address,undefined', '-I', str(ROOT), str(src), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
    print(f'PASS: {len(seconds)} flinch clips match their sources on {len(bones)} bones clear of legs, saddle and root; HorseMount wiring pinned')


if __name__ == '__main__':
    main()
