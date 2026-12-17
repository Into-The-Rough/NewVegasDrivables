"""Compare private playback against d721ace1 with fixtures read from all accepted KFs.

This observes calls and ownership, not native rendering or engine scheduling.
HorseAnimClockHarness.py separately checks the documented native time accumulator.
"""
import argparse
import difflib
import hashlib
import io
import math
import wave
import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from pyffi.formats.nif import NifFormat as N


ROOT = Path(__file__).resolve().parents[1]
BASELINE = ROOT / "tests/fixtures/HorseReactionAnimationBaseline.cpp"
BASELINE_SHA = "f44c6e1f5ad3e7a918fa28234811aeb1380fe9f27a9afa29446e63478dfa6929"
MANIFEST_SHA = "e7e7b18aebb0df968b3d2f84e571d4fd28a582df3fa59556630a7363a8007d2c"
NAMES = ("CareStill", "CareRide", "Greeting", "AlarmStill", "AlarmRide",
         "RecoveryStill", "RecoveryRide", "Tail", "CalmIdle", "CalmWalk",
         "CalmWalkBack", "CalmWalkLeft", "CalmWalkRight", "CalmTrot", "CalmTrotLeft",
         "CalmTrotRight", "CalmGallop", "CalmGallopLeft", "CalmGallopRight",
         "CalmSprint", "CalmSprintLeft", "CalmSprintRight", "CalmCanter",
         "CalmCanterLeft", "CalmCanterRight")


def sha(data):
    return hashlib.sha256(data).hexdigest()


def spook_assets():
    base = ROOT / 'mod/meshes/drivables/hap_horse/reactions'
    rotations = {}
    for name in ('SpookFront', 'SpookLeft', 'SpookRight'):
        nif = N.Data()
        nif.read(io.BytesIO((base / (name + '.kf')).read_bytes()))
        seq = nif.roots[0]
        assert seq.name.decode() == 'DrvHorseReaction_' + name and seq.target_name == b'Bip01'
        assert seq.start_time == 0 and seq.stop_time == 1 and seq.frequency == 1
        assert seq.cycle_type == N.CycleType.CYCLECLAMP and not seq.text_keys.num_text_keys
        assert {b.node_name for b in seq.controlled_blocks} == {b'Bip01 Neck2', b'Bip01 Head', b'Bip01 Ear L', b'Bip01 Ear R'}
        for b in seq.controlled_blocks:
            assert b.priority == 98 and b.controller_type == b'NiTransformController'
            keys = b.interpolator.data.quaternion_keys
            assert len(keys) == 31 and keys[0].time == 0 and keys[-1].time == 1
            q = [tuple(getattr(keys[i].value, v) for v in 'xyzw') for i in (0, 6, -1)]
            assert abs(sum(x*y for x,y in zip(q[0], q[2]))) > .99999
            distance = 2 * math.acos(min(1,abs(sum(x*y for x,y in zip(q[0], q[1])))))
            assert distance > math.radians(6)
            rotations[name, b.node_name] = q[1]
    neck = b'Bip01 Neck2'
    separation = abs(sum(x*y for x,y in zip(rotations['SpookLeft', neck], rotations['SpookRight', neck])))
    assert separation < math.cos(math.radians(20)/2)
    with wave.open(str(ROOT / 'mod/sound/fx/drivables/rider/soothe.wav')) as audio:
        assert audio.getnchannels() == 1 and audio.getframerate() == 44100 and audio.getsampwidth() == 2
        assert audio.getnframes() == 44100 and any(audio.readframes(44100))


def assets():
    raw_manifest = (ROOT / "assets/game/horse-reactions/manifest.json").read_bytes()
    assert sha(raw_manifest) == MANIFEST_SHA, "accepted d721ace1 asset manifest changed"
    manifest = json.loads(raw_manifest)
    by_name = {Path(row["path"]).stem: row for row in manifest["files"]}
    assert set(by_name) == set(NAMES) and len(manifest["files"]) == 25
    result = []
    for name in NAMES:
        row = by_name[name]
        raw = (ROOT / "mod" / row["path"]).read_bytes()
        assert sha(raw) == row["sha256"], f"accepted asset changed: {name}"
        nif = N.Data()
        nif.read(io.BytesIO(raw))
        assert len(nif.roots) == 1 and isinstance(nif.roots[0], N.NiControllerSequence)
        seq = nif.roots[0]
        tracks = []
        for link in seq.controlled_blocks:
            interp = link.interpolator
            assert isinstance(interp, N.NiTransformInterpolator)
            assert interp.data.translations.num_keys == interp.data.scales.num_keys == 0
            tracks.append({"bone": link.node_name.decode(), "controller": link.controller_type.decode(),
                           "priority": int(link.priority), "rotation_keys": int(interp.data.num_rotation_keys),
                           "translation": list(interp.translation.as_list()), "scale": float(interp.scale)})
        assert set(row["tracks"]) == {t["bone"] for t in tracks}
        assert abs(seq.stop_time - row["seconds"]) < 0.000001
        assert bool(seq.cycle_type == N.CycleType.CYCLELOOP) == row["loop"]
        assert seq.name.decode() == "DrvHorseReaction_" + name
        assert seq.target_name == b"Bip01" and seq.start_time == 0 and seq.frequency == 1
        assert seq.text_keys is None or seq.text_keys.num_text_keys == 0
        assert all(t["controller"] == "NiTransformController" and t["priority"] == 98 for t in tracks)
        if name.startswith("Calm"):
            assert all(v < -3e38 for v in tracks[0]["translation"]) and tracks[0]["scale"] < -3e38
        result.append({"name": name, "path": row["path"], "sha256": sha(raw),
                       "duration": float(seq.stop_time), "cycle": int(seq.cycle_type),
                       "tracks": tracks})
    return result


def function(text, signature):
    start = text.index(signature)
    end = text.index("{", start) + 1
    depth = 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]


def metadata(rows):
    lines = ["struct Asset {const char* name;float duration;unsigned cycle,count;const char* bones[5];const char* types[5];unsigned priorities[5];};", "const Asset assets[]={"]
    for row in rows:
        def strings(key):
            return ",".join(json.dumps(t[key]) for t in row["tracks"])
        lines.append("{%s,%sf,%s,%s,{%s},{%s},{%s}}," % (
            json.dumps(row["name"]), repr(row["duration"]), row["cycle"], len(row["tracks"]),
            strings("bone"), strings("controller"), ",".join(str(t["priority"]) for t in row["tracks"])))
    return "\n".join(lines) + "\n};\n"


FIXTURE = r'''
#include <cassert>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include "drivables/HorseReactionAnimation.h"
using UInt32=unsigned;
struct NiRefObject {unsigned refs=0;virtual ~NiRefObject()=default;};
void Drop(NiRefObject* object){assert(object&&object->refs);if(!--object->refs)delete object;}
struct TempNiRefObject {NiRefObject* object;TempNiRefObject(NiRefObject* p):object(p){if(p)++p->refs;}~TempNiRefObject(){if(object)Drop(object);}};
struct NiFixedString {
 const char* text=nullptr;
 static NiFixedString Intern(const char* p){static std::set<std::string> pool;return {pool.insert(p).first->c_str()};}
 const char* Get()const{return text;}
};
struct NiTextKeyExtraData {unsigned m_uiNumKeys=0;};
struct NiControllerManager;
enum class Event {None,Load,Clone,Add,Activate,Deactivate};
Event trigger=Event::None;
std::function<void()> callback;
void Dispatch(Event e){if(e==trigger){trigger=Event::None;auto call=callback;call();}}
unsigned liveClones=0,clones=0,loads=0,activations=0,deactivations=0,seeds=0;
bool failLoad=false,failClone=false,failAdd=false,failActivate=false,missingLoader=false;
struct NiControllerSequence:NiRefObject {
 enum {kCycle_Loop,kCycle_Reverse,kCycle_Clamp};
 enum {kState_Inactive,kState_Animating,kState_EaseIn,kState_EaseOut};
 struct ControlledBlock {unsigned char priority=98;void* controller=(void*)1;void* blendInterpolator=(void*)1;};
 struct IDTag {NiFixedString m_kAVObjectName,m_kCtlrType;};
 ControlledBlock blocks[5];ControlledBlock* controlledBlocks=blocks;IDTag tags[5];IDTag* idTags=tags;
 NiTextKeyExtraData keys;NiTextKeyExtraData* textKeyData=&keys;
 unsigned state=kState_Inactive,cycleType=kCycle_Clamp,numControlledBlocks=0,unk6C=0,word70=0;
 float beginKeyTime=0,endKeyTime=3,frequency=1,lastScaledTime=0,weight=1;
 float lastTime=-FLT_MAX,weightedLastTime=0,offset=0,destFrame=-FLT_MAX;
 NiControllerManager* manager=nullptr;NiControllerSequence* partnerSequence=nullptr;
 unsigned clip=0;bool cloned=false;
 NiControllerSequence* Clone(){
  std::printf("clone %u\n",clip);++clones;if(failClone)return nullptr;
  auto* copy=new NiControllerSequence;
  copy->clip=clip;copy->manager=manager;copy->partnerSequence=partnerSequence;copy->numControlledBlocks=numControlledBlocks;
  copy->cycleType=cycleType;copy->beginKeyTime=beginKeyTime;copy->endKeyTime=endKeyTime;copy->frequency=frequency;
  copy->cloned=true;++liveClones;Dispatch(Event::Clone);return copy;
 }
 bool Activate(char priority,bool restart,float value,float ease,NiControllerSequence* partner=nullptr,bool transition=false){
  std::printf("activate %u %d %d %.9g %.9g %d %d\n",clip,int(priority),restart,value,ease,partner!=nullptr,transition);
  ++activations;if(failActivate||state!=kState_Inactive)return false;
  state=ease>0?kState_EaseIn:kState_Animating;weight=value;partnerSequence=partner;Dispatch(Event::Activate);return true;
 }
 bool Deactivate(float ease,bool transition){
  std::printf("deactivate %u %.9g %d\n",clip,ease,transition);++deactivations;
  state=ease>0?kState_EaseOut:kState_Inactive;if(ease<=0)partnerSequence=nullptr;Dispatch(Event::Deactivate);return true;
 }
 ~NiControllerSequence(){if(cloned)--liveClones;}
};
struct BSAnimGroupSequence:NiControllerSequence {};
struct NiControllerManager:NiRefObject {
 std::map<std::string,NiControllerSequence*> sequences;
 NiControllerSequence* GetSequenceByName(const NiFixedString& name){auto found=sequences.find(name.Get());return found==sequences.end()?nullptr:found->second;}
 bool AddSequence(NiControllerSequence* seq,const NiFixedString& name,bool bind){
  std::printf("add %u %s %d\n",seq->clip,name.Get(),bind);
  if(failAdd||seq->manager)return false;
  seq->manager=this;++seq->refs;assert(sequences.emplace(name.Get(),seq).second);Dispatch(Event::Add);return true;
 }
 void RemoveAll(){auto previous=std::move(sequences);sequences.clear();for(auto& entry:previous)Drop(entry.second);}
 ~NiControllerManager(){RemoveAll();}
};
struct NiNode:NiRefObject {
 NiControllerManager* manager;
 NiNode(){refs=1;manager=new NiControllerManager;manager->refs=1;}
 ~NiNode(){Drop(manager);}
};
struct TESForm {unsigned refID=0;bool actor=true;bool IsActor()const{return actor;}virtual ~TESForm()=default;};
struct Actor;
struct IdleAnim {BSAnimGroupSequence* agSequence=nullptr;};
struct AnimData {IdleAnim* idleAnim=nullptr;IdleAnim* queuedIdleAnim=nullptr;Actor* actor=nullptr;NiNode* nSceneRoot=nullptr;NiControllerManager* controllerMngr=nullptr;float timePassed=0;};
struct BaseProcess {AnimData* animation=nullptr;AnimData* GetAnimData(){return animation;}};
struct Actor:TESForm {BaseProcess* baseProcess=nullptr;bool dead=false,disabled=false,deleted=false;bool GetDead(){return dead;}bool GetDisabled(){return disabled;}bool IsDeleted(){return deleted;}};
namespace Drivables {std::map<unsigned,TESForm*> forms;TESForm* LookupForm(unsigned id){auto it=forms.find(id);return it==forms.end()?nullptr:it->second;}}
struct KFModel {BSAnimGroupSequence* controllerSequence=nullptr;};
struct ModelLoader {
 BSAnimGroupSequence sources[25];KFModel models[25];
 static ModelLoader* Storage(){static ModelLoader loader;return &loader;}
 static ModelLoader* GetSingleton(){return missingLoader?nullptr:Storage();}
 KFModel* LoadKFModel(const char* path){
  ++loads;std::printf("load %s\n",path);unsigned index=25;
  for(unsigned i=0;i<25;++i){std::string expected="Meshes\\drivables\\hap_horse\\reactions\\";expected+=assets[i].name;expected+=".kf";if(path==expected)index=i;}
  assert(index<25);Dispatch(Event::Load);return failLoad?nullptr:&models[index];
 }
 void Prepare(){
  for(unsigned i=0;i<25;++i){auto& s=sources[i];s=BSAnimGroupSequence{};s.controlledBlocks=s.blocks;s.idTags=s.tags;s.textKeyData=&s.keys;
   s.clip=i;s.endKeyTime=assets[i].duration;s.cycleType=assets[i].cycle;s.numControlledBlocks=assets[i].count;
   for(unsigned j=0;j<s.numControlledBlocks;++j){s.blocks[j].priority=assets[i].priorities[j];s.tags[j]={{assets[i].bones[j]},{assets[i].types[j]}};}
   models[i].controllerSequence=&s;
  }
 }
};
void Log(const char*,...){}
template<std::size_t N,class... A>void sprintf_s(char(&out)[N],const char* format,A... args){std::snprintf(out,N,format,args...);}
'''


TESTS = r'''
using namespace Drivables::HorseReactionAnimation;
Lane ExpectedLane(unsigned clip){return clip==7?Dropping:clip<8?Head:Gesture;}
void Case(const char* name,unsigned a=0,unsigned b=0){
 Reset();assert(liveClones==0);for(auto& source:s_sources)source={};
 trigger=Event::None;callback={};failLoad=failClone=failAdd=failActivate=missingLoader=false;
 ModelLoader::Storage()->Prepare();std::printf("case %s %u %u\n",name,a,b);
}
struct Pair {
 Actor actor,otherActor;BaseProcess process;AnimData data,otherData;BSAnimGroupSequence base,foreignBase;IdleAnim idle,foreign;
 unsigned id;std::vector<NiControllerManager*> detached;
 Pair(unsigned value=1):id(value){actor.refID=id;actor.baseProcess=&process;process.animation=&data;data.actor=&actor;
  otherActor.refID=id;otherActor.baseProcess=&process;ReplaceRoot();Drivables::forms[id]=&actor;
  idle.agSequence=&base;foreign.agSequence=&foreignBase;data.queuedIdleAnim=&foreign;
 }
 void ReplaceRoot(){auto* old=data.nSceneRoot;data.nSceneRoot=new NiNode;data.controllerMngr=data.nSceneRoot->manager;if(old)Drop(old);}
 void ReplaceManager(){auto* manager=new NiControllerManager;manager->refs=1;detached.push_back(manager);data.controllerMngr=manager;}
 void Wrist(unsigned clip){base.manager=data.controllerMngr;base.state=NiControllerSequence::kState_Animating;base.endKeyTime=assets[clip].duration;
  base.frequency=1.4f;base.lastScaledTime=assets[clip].duration*.27f;data.idleAnim=&idle;data.timePassed=12;
 }
 NiControllerSequence* Seq(unsigned clip){std::string name="DrvHorseReaction_";name+=assets[clip].name;return data.controllerMngr->GetSequenceByName(NiFixedString::Intern(name.c_str()));}
 void CheckIdle(){assert(data.queuedIdleAnim==&foreign);}
 ~Pair(){Reset();trigger=Event::None;callback={};Drivables::forms.erase(id);Drop(data.nSceneRoot);for(auto* manager:detached)Drop(manager);}
};
bool Begin(Pair& p,unsigned clip){bool ok=Start(p.id,static_cast<Clip>(clip));std::printf("start %u %u %d\n",p.id,clip,ok);return ok;}
float Observe(Pair& p,Lane lane){float value=Progress(p.id,lane);std::printf("progress %u %u %.9g\n",p.id,unsigned(lane),value);return value;}
void Near(float a,float b){assert(std::fabs(a-b)<.00001f);}
void AllClips(){
 for(unsigned clip=0;clip<25;++clip){Case("playback",clip);Pair p;if(clip>=8)p.Wrist(clip);auto lane=ExpectedLane(clip);
  unsigned before=clones;assert(Begin(p,clip));auto* seq=p.Seq(clip);assert(seq&&clones==before+1);
  Near(seq->frequency,clip>=8?1.4f:1);Near(seq->lastScaledTime,clip>=8?p.base.lastScaledTime:0);Near(Observe(p,lane),0);
  assert(!Begin(p,clip));p.CheckIdle();if(clip>=8)assert(p.data.idleAnim==&p.idle);
  if(clip>=8){p.data.timePassed=13;p.base.frequency=.83f;p.base.lastScaledTime=assets[clip].duration*.61f;Update();
   Near(Observe(p,lane),1);Near(seq->frequency,.83f);Near(seq->lastScaledTime,p.base.lastScaledTime);
   p.data.timePassed=14.349f;Update();assert(seq->state!=NiControllerSequence::kState_EaseOut);
   p.data.timePassed=14.351f;Update();
  }else{seq->lastScaledTime=seq->endKeyTime-.6501f;Update();assert(seq->state!=NiControllerSequence::kState_EaseOut);
   seq->lastScaledTime=seq->endKeyTime-.65f;Update();Near(Observe(p,lane),seq->lastScaledTime);}
  assert(seq->state==NiControllerSequence::kState_EaseOut);assert(!Begin(p,clip));
  seq->state=NiControllerSequence::kState_Inactive;Update();assert(Observe(p,lane)<0);
  if(clip>=8)p.Wrist(clip);assert(Begin(p,clip)&&clones==before+1);Stop(p.id,lane,.37f);
  assert(seq->state==NiControllerSequence::kState_EaseOut);Reset();assert(Observe(p,lane)<0);p.CheckIdle();
 }
}
void Sources(){
 //one bad field at a time; each case clears only the test's cached templates.
 for(unsigned clip=0;clip<25;++clip)for(unsigned fault=0;fault<40;++fault){Case("source",clip,fault);Pair p;if(clip>=8)p.Wrist(clip);
  auto* loader=ModelLoader::Storage();auto& s=loader->sources[clip];bool accepted=fault>=22&&fault<=25;
  switch(fault){
   case 0:missingLoader=true;break;case 1:failLoad=true;break;case 2:loader->models[clip].controllerSequence=nullptr;break;
   case 3:s.manager=p.data.controllerMngr;break;case 4:s.partnerSequence=&s;break;case 5:s.unk6C=1;break;case 6:s.word70=1;break;
   case 7:s.state=s.kState_Animating;break;case 8:--s.numControlledBlocks;break;case 9:s.controlledBlocks=nullptr;break;
   case 10:s.idTags=nullptr;break;case 11:s.cycleType=s.kCycle_Reverse;break;case 12:s.beginKeyTime=.01f;break;
   case 13:s.endKeyTime=0;break;case 14:s.endKeyTime=3.5f;break;case 15:s.endKeyTime=NAN;break;
   case 16:s.frequency=1.1f;break;case 17:s.keys.m_uiNumKeys=1;break;case 18:s.tags[0].m_kAVObjectName={nullptr};break;
   case 19:s.tags[0].m_kAVObjectName={"Bip01 Pelvis"};break;case 20:s.tags[0].m_kCtlrType={nullptr};break;
   case 21:s.blocks[0].priority=97;break;
   case 22:s.textKeyData=nullptr;break;
   case 23:for(unsigned j=1;j<s.numControlledBlocks;++j)s.tags[j]=s.tags[0];break;
   case 24:if(clip>=8)s.endKeyTime=p.base.endKeyTime=.125f;break;
   case 25:if(clip>=8)s.endKeyTime=p.base.endKeyTime=3.4f;break;
   case 26:s.endKeyTime=-INFINITY;break;case 27:s.endKeyTime=INFINITY;break;
   case 28:s.beginKeyTime=NAN;break;case 29:s.beginKeyTime=INFINITY;break;
   case 30:s.frequency=NAN;break;case 31:s.frequency=INFINITY;break;case 32:s.frequency=0;break;case 33:s.frequency=-1;break;
   case 34:s.endKeyTime=p.base.endKeyTime=std::nextafter(clip>=8?3.4f:s.endKeyTime,INFINITY);break;
   case 35:s.endKeyTime=p.base.endKeyTime=std::nextafter(clip>=8?3.4f:s.endKeyTime,0.f);accepted=clip>=8;break;
   case 36:s.endKeyTime=p.base.endKeyTime=std::nextafter(0.f,1.f);accepted=clip>=8;break;
   case 37:s.endKeyTime=-1;break;case 38:++s.numControlledBlocks;break;case 39:s.state=s.kState_EaseOut;break;
  }
  unsigned before=loads;assert(Begin(p,clip)==accepted);if(!accepted){assert(Observe(p,ExpectedLane(clip))<0);
   missingLoader=failLoad=false;loader->Prepare();assert(!Begin(p,clip));assert(loads==before+(fault==0?0:1));}
  p.CheckIdle();
 }
 for(unsigned clip=0;clip<25;++clip)for(unsigned track=0;track<assets[clip].count;++track)for(unsigned fault=0;fault<3;++fault){Case("track-rejection",clip,track*3+fault);Pair p;if(clip>=8)p.Wrist(clip);
  auto& s=ModelLoader::Storage()->sources[clip];
  if(fault==0)s.tags[track].m_kCtlrType={"NiFloatExtraDataController"};
  else if(fault==1)s.tags[track].m_kAVObjectName={"Bip01 Pelvis"};else s.blocks[track].priority=97;
  assert(!Begin(p,clip));}
 Case("source-cache");Pair p;assert(Begin(p,7));unsigned loaded=loads;Reset();assert(Begin(p,7)&&loads==loaded);
}
void Lanes(){
 for(unsigned first=0;first<25;++first)for(unsigned second=0;second<25;++second){Case("lanes",first,second);Pair p;
  if(first>=8)p.Wrist(first);assert(Begin(p,first));if(second>=8)p.Wrist(second);
  assert(Begin(p,second)==(ExpectedLane(first)!=ExpectedLane(second)));p.CheckIdle();
 }
 Case("capacity");std::vector<std::unique_ptr<Pair>> actors;
 for(unsigned i=0;i<33;++i){actors.emplace_back(new Pair(i+1));assert(Begin(*actors.back(),7)==(i<32));}
 Stop(1,Dropping,0);assert(Begin(*actors.back(),7));Reset();for(auto& p:actors)assert(Observe(*p,Dropping)<0);actors.clear();
}
void Bases(){
 for(unsigned clip=8;clip<25;++clip)for(unsigned fault=0;fault<11;++fault)for(unsigned running=0;running<2;++running){Case(running?"base-loss":"base-admission",clip,fault);
  Pair p;p.Wrist(clip);if(running)assert(Begin(p,clip));
  switch(fault){case 0:p.data.idleAnim=nullptr;break;case 1:p.base.manager=nullptr;break;case 2:p.base.state=p.base.kState_EaseIn;break;
   case 3:p.base.lastScaledTime=NAN;break;case 4:p.base.frequency=NAN;break;case 5:p.base.frequency=0;break;
   case 6:p.base.frequency=-1;break;case 7:p.base.endKeyTime+=.002f;break;case 8:p.base.endKeyTime+=.0005f;break;
   case 9:p.base.frequency=INFINITY;break;case 10:p.base.lastScaledTime=INFINITY;break;}
  if(running){Update();assert(p.Seq(clip)->state==((fault==7||fault==8)?NiControllerSequence::kState_EaseIn:NiControllerSequence::kState_EaseOut));}
  else assert(Begin(p,clip)==(fault==8));p.CheckIdle();
 }
 for(unsigned clip=8;clip<25;++clip){Case("base-replaced",clip);Pair p;p.Wrist(clip);assert(Begin(p,clip));
  p.foreignBase.manager=p.data.controllerMngr;p.foreignBase.state=p.foreignBase.kState_Animating;p.data.idleAnim=&p.foreign;
  Update();assert(p.Seq(clip)->state==NiControllerSequence::kState_EaseOut);assert(p.data.idleAnim==&p.foreign);p.CheckIdle();}
}
void Lifetimes(){
 for(Event event:{Event::Load,Event::Clone,Event::Add,Event::Activate})for(unsigned change=0;change<8;++change){Case("callback",unsigned(event),change);Pair p;
  trigger=event;callback=[&]{assert(!Start(p.id,CareRide));Update();
   switch(change){case 0:Reset();break;case 1:Stop(p.id,Dropping);break;case 2:p.ReplaceRoot();break;
    case 3:p.ReplaceManager();break;case 4:p.otherData=p.data;p.process.animation=&p.otherData;break;
    case 5:Drivables::forms[p.id]=&p.otherActor;break;case 6:p.actor.dead=true;break;case 7:p.actor.disabled=true;break;}
  };
  assert(!Begin(p,7));assert(trigger==Event::None&&Observe(p,Dropping)<0);p.CheckIdle();
 }
 for(unsigned change=0;change<4;++change){Case("deactivate-callback",change);Pair p;assert(Begin(p,7));assert(Begin(p,1));
  trigger=Event::Deactivate;callback=[&]{if(change==0)Reset();else if(change==1)Stop(p.id,Head,0);else if(change==2)p.ReplaceRoot();else p.ReplaceManager();};
  Stop(p.id,Dropping);assert(trigger==Event::None);Update();p.CheckIdle();}
 for(unsigned failure=0;failure<3;++failure){Case("startup-failure",failure);Pair p;failClone=failure==0;failAdd=failure==1;failActivate=failure==2;
  assert(!Begin(p,7));assert(Observe(p,Dropping)<0);failClone=failAdd=failActivate=false;assert(Begin(p,7));}
 for(unsigned changed=0;changed<7;++changed){Case("active-invalidated",changed);Pair p;assert(Begin(p,7));
  if(changed==0)p.actor.dead=true;else if(changed==1)p.actor.disabled=true;else if(changed==2)p.actor.deleted=true;
  else if(changed==3)p.ReplaceRoot();else if(changed==4)p.ReplaceManager();else if(changed==5)p.data.controllerMngr->RemoveAll();
  else p.Seq(7)->manager=nullptr;
  Update();assert(Observe(p,Dropping)<0);p.CheckIdle();}
 Case("invalid-ids");Pair p;assert(!Start(0,Tail)&&!Start(1000,Tail)&&!Start(p.id,Count)&&!Start(p.id,static_cast<Clip>(999)));
 for(unsigned flag=0;flag<3;++flag){p.actor.dead=flag==0;p.actor.disabled=flag==1;p.actor.deleted=flag==2;assert(!Begin(p,7));}
 p.actor.dead=p.actor.disabled=p.actor.deleted=false;assert(Begin(p,7));p.Seq(7)->lastScaledTime=NAN;assert(Observe(p,Dropping)<0);
}
int main(){
#ifdef DESCRIPTOR_CHECKS
 CheckDescriptors();
#endif
 AllClips();Sources();Lanes();Bases();Lifetimes();assert(liveClones==0);
 std::printf("totals %u %u %u %u %u\n",loads,clones,activations,deactivations,seeds);}
'''


DESCRIPTOR_CHECKS = r'''
#include "drivables/HorseReactionClips.h"
#define DESCRIPTOR_CHECKS
void CheckDescriptors(){
 namespace D=Drivables::HorseReactionClips;
 using namespace Drivables::HorseReactionAnimation;
 assert(AttendLeft==25&&WhistleEars==29&&CareAcceptLeft==30&&HitFrontLeft==36&&SpookFront==42&&Count==45&&!D::Get(Count)&&!D::Get(static_cast<Clip>(999)));
 for(unsigned i=0;i<25;++i){const auto* d=D::Get(static_cast<Clip>(i));const auto& a=assets[i];bool rider=i>=8;
  assert(d&&std::strcmp(d->name,a.name)==0&&d->count==a.count&&d->nominalDuration==a.duration);
  assert(d->target==(rider?D::Target::Rider:D::Target::Horse));
  assert(d->lane==(i==7?Dropping:rider?Gesture:Head));
  assert(d->cycle==(a.cycle==NiControllerSequence::kCycle_Loop?D::Cycle::Loop:D::Cycle::Clamp));
  assert(d->durationRule==(rider?D::DurationRule::LegacyGaitRange:D::DurationRule::Exact));
  assert(d->clock==(rider?D::Clock::RiderIdle:D::Clock::Own)&&d->side==D::Side::Unspecified);
  assert(d->priority==98&&d->enterEase==.45f&&d->releaseEase==.65f&&d->interruptedEase==.2f);
  assert(d->cue==(rider?-1.f:i==7?1.8f:.12f)&&d->contact==(rider?1.f:-1.f));
  assert(d->completion==(rider?2.2f:a.duration));
  assert(d->activeSeconds==(rider?2.35f:0.f)&&d->baseDurationTolerance==(rider?.001f:0.f));
  for(const auto& candidate:assets)for(unsigned j=0;j<candidate.count;++j){bool expected=false;
   for(unsigned k=0;k<a.count;++k)if(!std::strcmp(candidate.bones[j],a.bones[k]))expected=true;
   assert(D::Allows(*d,candidate.bones[j])==expected);
  }
  assert(!D::Allows(*d,nullptr)&&!D::Allows(*d,"Bip01 Pelvis")&&D::ValidDuration(*d,a.duration));
  for(float value:{-INFINITY,-1.f,0.f,INFINITY,NAN})assert(!D::ValidDuration(*d,value));
  assert(D::ValidDuration(*d,.125f)==rider&&D::ValidDuration(*d,3.4f)==rider);
  assert(D::ValidDuration(*d,std::nextafter(3.4f,INFINITY))==false);
  assert(D::ValidDuration(*d,std::nextafter(0.f,1.f))==rider);
 }
}
'''


def main():
    spook_assets()
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=ROOT / "drivables/HorseReactionAnimation.cpp")
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    baseline = BASELINE.read_bytes()
    assert sha(baseline) == BASELINE_SHA, "frozen d721ace1 fixture changed"
    rows = assets()
    clock_source = (ROOT / "drivables/HorseAnimClock.cpp").read_text()
    clock = function(clock_source, "void SeedPhase(").replace("void SeedPhase(", "void SeedPhaseImpl(", 1)
    clock = "namespace HorseAnimClock {\n" + clock + r'''
void SeedPhase(NiControllerSequence* s,float phase,float clock){
 std::printf("seed %u %.9g %.9g %.9g\n",s->clip,phase,s->frequency,clock);++seeds;SeedPhaseImpl(s,phase,clock);
}
}
'''
    implementations = {"baseline": baseline.decode(), "current": args.source.read_text()}
    results = {}
    with TemporaryDirectory(prefix="horse-descriptors-") as directory:
        directory = Path(directory)
        for mode, flags in (("optimized", ["-O2"]), ("asan-ubsan", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"])):
            traces = {}
            for label, text in implementations.items():
                production = "\n".join(line for line in text.splitlines() if not line.startswith("#include"))
                prefix = metadata(rows) + FIXTURE + clock
                if 'HorseReactionClips.h' in text:
                    prefix += DESCRIPTOR_CHECKS
                source = directory / f"{mode}-{label}.cpp"
                source.write_text(prefix + "\n#define HORSE_REACTION_ANIMATION_TEST\n" + production + TESTS)
                exe = source.with_suffix("")
                subprocess.run(["g++", "-std=c++17", *flags, "-I", str(ROOT), str(source), "-o", str(exe)], check=True)
                run = subprocess.run([str(exe)], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
                if run.returncode:
                    print("\n".join(run.stdout.splitlines()[-30:]))
                    raise RuntimeError(f"{mode}/{label}: {run.stderr}")
                assert not run.stderr, run.stderr
                traces[label] = run.stdout
            if traces["baseline"] != traces["current"]:
                diff = "\n".join(difflib.unified_diff(traces["baseline"].splitlines(), traces["current"].splitlines(), fromfile="d721ace1", tofile="current"))
                raise AssertionError("observable playback changed:\n" + diff[:16000])
            trace = traces["current"]
            results[mode] = {"matched": True, "trace_sha256": sha(trace.encode()),
                             "cases": sum(line.startswith("case ") for line in trace.splitlines()),
                             "events": len(trace.splitlines()), "totals": trace.splitlines()[-1]}
            print(f"PASS {mode}: {results[mode]['cases']} scenarios; all 25 asset-backed clips match d721ace1")
    assert results["optimized"]["trace_sha256"] == results["asan-ubsan"]["trace_sha256"]
    if args.report:
        report = {"baseline_commit": "d721ace1", "baseline_source_sha256": BASELINE_SHA,
                  "current_source_sha256": sha(args.source.read_bytes()),
                  "descriptor_sha256": sha((ROOT / "drivables/HorseReactionClips.h").read_bytes()),
                  "harness_sha256": sha(Path(__file__).read_bytes()), "accepted_manifest_sha256": MANIFEST_SHA,
                  "clock_source_sha256": sha(clock_source.encode()), "assets": rows, "runs": results,
                  "limitations": ["Offline call/ownership preservation; no game executable launched.",
                                  "No native rendering, engine scheduling, or in-game approval is implied.",
                                  "Native time-accumulator evidence remains in HorseAnimClockHarness.py.",
                                  "Source duration range and duplicate permitted names intentionally remain accepted."]}
        args.report.parent.mkdir(parents=True, exist_ok=True)
        args.report.write_text(json.dumps(report, indent=2) + "\n")


if __name__ == "__main__":
    main()
