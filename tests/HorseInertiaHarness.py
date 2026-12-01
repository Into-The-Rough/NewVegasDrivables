"""Run the production inertia owner and wrist solver against native scene contracts."""
from pathlib import Path
import json
import gzip
import subprocess
import tempfile

ROOT=Path(__file__).resolve().parents[1]
scene=(ROOT/'tests/BoardingHarness.cpp').read_text().split('constexpr unsigned kFormType_TESObjectREFR')[0]
scene=scene.replace('NiMatrix33() = default;','NiMatrix33() = default; operator const float*() const { return &cr[0][0]; }')
scene=scene.replace('struct NiAVObject\n{','struct NiAVObject\n{\n int references=0;')
rider=(ROOT/'drivables/RiderAnim.cpp').read_text()
def section(start,end):
    pos=rider.index(start)
    return rider[pos:rider.index(end,pos)]
code=scene+r'''
#include <functional>
#include <map>
#include "dynamics/RiderIK.h"
#include "drivables/RiderArmIK.h"
#include "drivables/HorseInertiaPolicy.h"
#include "drivables/HorseInertia.h"
#include "drivables/HorseAnimTrace.h"
#include "drivables/HorseRiderTrace.h"
#include "drivables/SessionLimits.h"
namespace HorseAnimTrace {Frame row;Frame* Current(){return &row;}}
#define __thiscall
struct NiNode : NiAVObject {};
struct TempNiRefObject {
 NiAVObject* value; TempNiRefObject(NiAVObject* p):value(p){if(p)++p->references;}
 ~TempNiRefObject(){if(value){assert(value->references>0);--value->references;}}
};
struct TESObjectCELL {};
struct TESForm { UInt32 refID=0; bool IsActor()const{return true;} };
struct TESObjectREFR : TESForm { NiVector3 position,rotation; TESObjectCELL* parentCell=nullptr; };
struct NiControllerSequence {enum {kState_Animating=1}; unsigned state=1;};
struct IdleAnim { NiControllerSequence* agSequence=nullptr; };
struct Actor;
struct AnimData {Actor* actor=nullptr;NiNode* nSceneRoot=nullptr;IdleAnim* idleAnim=nullptr;};
struct BaseProcess {
 AnimData* data=nullptr;bool weapon=false;
 AnimData* GetAnimData(){return data;} bool IsWeaponOut(){return weapon;}bool GetWantsWeaponOut(){return weapon;}
};
struct Actor : TESObjectREFR {BaseProcess* baseProcess=nullptr;};
namespace Drivables {
void ClaimRiderBone(BicycleRider&,NiAVObject*){}
void CommitRiderBone(BicycleRider&,NiAVObject*){}
std::map<UInt32,TESForm*> forms;
TESForm* LookupForm(UInt32 id){auto it=forms.find(id);return it==forms.end()?nullptr:it->second;}
std::function<void()> callback;
void Publish(NiAVObject* node){
 if(node->m_parent)ThisCall<NiTransform*>(0x62C250,&node->m_parent->m_transformWorld,&node->m_transformWorld,&node->m_transformLocal);
 else std::memcpy(&node->m_transformWorld,&node->m_transformLocal,sizeof(NiTransform));
 for(auto* child:node->children)Publish(child);
}
void UpdateSceneObject(UInt8* object){Publish((NiAVObject*)object);if(callback){auto call=callback;callback=nullptr;call();}}
void Log(const char*,...){}
void NativeMultiply(NiMatrix33* a,NiMatrix33* out,NiMatrix33* b){NiMatrix33 product=*a;product.MultiplyMatrices(*b);*out=product;}
const auto kAddr_MatrixMultiply=&NativeMultiply;
namespace RideContinuation {
 struct Token {UInt32 id;Actor* actor;AnimData* animation;};
 Token Capture(Actor* actor,AnimData* animation=nullptr){return {actor->refID,actor,animation?animation:actor->baseProcess->data};}
 bool Current(const Token& t){return LookupForm(t.id)==t.actor && t.actor->baseProcess->data==t.animation;}
}
'''
code+=section('\tstatic NiVector3 VectorSub(', '\tstatic bool BicycleRiderNodesReady(')
code+=section('\tstatic RiderIK::Vec3 ToIK(', '\t//elbows on upright bars')
code+='\n}\n#define OCCUPANT_SWAY_TEST\n#include "drivables/OccupantSway.cpp"\n'
code+='\n'.join(line for line in (ROOT/'drivables/HorseRiderTrace.cpp').read_text().splitlines() if not line.startswith('#include'))
code+='\n'.join(line for line in (ROOT/'drivables/HorseInertia.cpp').read_text().splitlines() if not line.startswith('#include'))
code+=r'''
static float Distance(NiVector3 a,NiVector3 b){return std::sqrt((a.x-b.x)*(a.x-b.x)+(a.y-b.y)*(a.y-b.y)+(a.z-b.z)*(a.z-b.z));}
struct Pair {
 Actor rider,horse; BaseProcess process,hprocess; AnimData data,hdata; NiNode root;NiAVObject frame;
 IdleAnim idle;NiControllerSequence base; std::vector<NiAVObject> bones;
 Pair(unsigned slot,unsigned count):bones(count){
  rider.refID=10+slot*2;horse.refID=rider.refID+1;rider.baseProcess=&process;horse.baseProcess=&hprocess;
  data.actor=&rider;data.nSceneRoot=&root;data.idleAnim=&idle;idle.agSequence=&base;process.data=&data;hprocess.data=&hdata;
  Drivables::forms[rider.refID]=&rider;Drivables::forms[horse.refID]=&horse;
 }
 void Attach(unsigned i,int parent,const char* name,NiVector3 p,NiMatrix33 rotation){
  auto& bone=bones[i];bone.name=name;bone.m_parent=parent<0?&root:&bones[parent];bone.m_parent->children.push_back(&bone);
  bone.LocalTranslate()=p;bone.LocalRotate()=rotation;
 }
};
'''
fixtures=json.loads(gzip.decompress((ROOT/'tests/fixtures/horse-stance-native.json.gz').read_bytes()))
def number(v):
    text=format(float(v),'.9g')
    return text+'f' if '.' in text or 'e' in text else text+'.0f'
def matrix(q):
    w,x,y,z=q
    return [1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w),2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w),2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)]
names=list(fixtures[0]['pose'])
code+='struct BonePose {NiVector3 p; NiMatrix33 m;};\nstatic const BonePose poses['+str(len(fixtures))+']['+str(len(names))+']={\n'
for fixture in fixtures:
    assert list(fixture['pose'])==names
    code+='{\n'
    for name in names:
        pose=fixture['pose'][name];p=pose['p'];m=matrix(pose['q'])
        if name=='Bip01':p=[0,0,0];m=[1,0,0,0,1,0,0,0,1]
        if name=='Bip01 NonAccum':p=[0,0,0];m=[0,-1,0,1,0,0,0,0,1]
        code+='{{'+','.join(map(number,p))+'},NiMatrix33('+','.join(map(number,m))+')},\n'
    code+='},\n'
code+='};\nstatic const char* names[]={'+','.join(map(json.dumps,names))+'};\n'
code+='static const int parents[]={'+','.join(str(names.index(fixtures[0]['parents'][n])) if fixtures[0]['parents'][n] else '-1' for n in names)+'};\n'
code+='static const char* labels[]={'+','.join(json.dumps(f['gait']+' '+str(f['phase'])) for f in fixtures)+'};\n'
code+='int main(){setvbuf(stdout,nullptr,_IONBF,0);unsigned checked=0,rejected=0;for(unsigned sample=0;sample<'+str(len(fixtures))+';++sample){Pair pair(0,'+str(len(names))+');for(unsigned i=0;i<'+str(len(names))+';++i)pair.Attach(i,parents[i],names[i],poses[sample][i].p,poses[sample][i].m);\n'
code+=r'''
 Drivables::Publish(&pair.root);Drivables::Publish(&pair.frame);
 for(auto& bone:pair.bones)for(unsigned a=0;a<3;++a)for(unsigned b=0;b<3;++b){
  float dot=0;for(unsigned c=0;c<3;++c)dot+=bone.WorldRotate().cr[a][c]*bone.WorldRotate().cr[b][c];
  assert(std::fabs(dot-(a==b?1.f:0.f))<.0001f);
 }
 NiFixedString pelvisName=NiFixedString::Intern("Bip01 Pelvis"),headName=NiFixedString::Intern("Bip01 Head");
 NiFixedString left=NiFixedString::Intern("Bip01 L Hand"),right=NiFixedString::Intern("Bip01 R Hand");
 auto* pelvis=pair.root.GetObjectByName(&pelvisName);auto* head=pair.root.GetObjectByName(&headName);
 NiAVObject* hands[]={pair.root.GetObjectByName(&left),pair.root.GetObjectByName(&right)};
 for(float pitch:{-.065f,0.f,.065f})for(float roll:{-.055f,0.f,.055f}){
  Drivables::OccupantSway::State pose;pose.motion.pitch.position=pitch;pose.motion.roll.position=roll;
  auto support=pelvis->WorldTranslate();NiVector3 targets[]={hands[0]->WorldTranslate(),hands[1]->WorldTranslate()};
  NiMatrix33 wrists[]={hands[0]->WorldRotate(),hands[1]->WorldRotate()};
  NiVector3 bend[2];
  for(unsigned side=0;side<2;++side){
   auto* elbow=hands[side]->m_parent;auto* shoulder=elbow->m_parent;
   bend[side]=Drivables::VectorCross(Drivables::VectorSub(hands[side]->WorldTranslate(),shoulder->WorldTranslate()),
    Drivables::VectorSub(elbow->WorldTranslate(),shoulder->WorldTranslate()));
  }
  auto beforeHead=head->WorldTranslate();
  bool applied=Drivables::OccupantSway::Apply(pose,&pair.root,&pair.frame,true,true);
  assert((pose.diagnostic.result==Drivables::OccupantSway::Result::Applied)==applied);
  if(applied){assert(pose.diagnostic.captured&&pose.diagnostic.attempts>=1&&pose.diagnostic.attempts<=4);assert(pose.diagnostic.gain>0);}
  if(!applied && (pitch||roll)){++rejected;std::printf("declined %s pitch %.3f roll %.3f\n",labels[sample],pitch,roll);}
  if(!applied)assert(Distance(head->WorldTranslate(),beforeHead)<.0001f);
  if(sample<4 && (pitch||roll))assert(applied);
  assert(Distance(pelvis->WorldTranslate(),support)<.00001f);
  for(unsigned side=0;side<2;++side){
   assert(Distance(hands[side]->WorldTranslate(),targets[side])<.35f);
   auto* elbow=hands[side]->m_parent;auto* shoulder=elbow->m_parent;
   auto after=Drivables::VectorCross(Drivables::VectorSub(hands[side]->WorldTranslate(),shoulder->WorldTranslate()),
    Drivables::VectorSub(elbow->WorldTranslate(),shoulder->WorldTranslate()));
   if(Drivables::VectorLength(bend[side])>1)assert(Drivables::VectorDot(bend[side],after)>0);
   for(unsigned r=0;r<3;++r)for(unsigned c=0;c<3;++c){
    float error=std::fabs(hands[side]->WorldRotate().cr[r][c]-wrists[side].cr[r][c]);
    assert(error<.0001f);
   }
  }
  if(applied && pitch>0 && !roll)assert(head->WorldTranslate().y<beforeHead.y);
  if(applied && roll>0 && !pitch)assert(head->WorldTranslate().x>beforeHead.x);
  Drivables::OccupantSway::Restore(pose,&pair.root);
  assert(Distance(head->WorldTranslate(),beforeHead)<.0001f);++checked;
 }
 for(unsigned i=0;i<60;++i){
  HorseInertia::BeginFrame();pair.horse.position.y=i*i*.03f;
  HorseInertia::Update(0,&pair.rider,&pair.horse,&pair.data,1.f/60,true);
 }
 auto& state=HorseInertia::s_states[0];float angle=state.motion.pitch.angle;
 assert(angle>.01f);HorseInertia::Update(0,&pair.rider,&pair.horse,&pair.data,1.f/60,true);assert(angle==state.motion.pitch.angle);
 HorseInertia::Apply(0,&pair.rider,&pair.root,&pair.frame);
 assert(HorseAnimTrace::row.rider.apply==HorseAnimTrace::InertiaApply::Sway);
 assert(HorseAnimTrace::row.rider.updated&&HorseAnimTrace::row.rider.eligible);
 assert(HorseAnimTrace::row.rider.token[0]&&HorseAnimTrace::row.rider.token[8]);
 auto once=head->WorldTranslate();HorseInertia::Apply(0,&pair.rider,&pair.root,&pair.frame);
 assert(Distance(once,head->WorldTranslate())<.0001f);
 Drivables::callback=[&]{HorseInertia::Clear(0);HorseInertia::Apply(0,&pair.rider,&pair.root,&pair.frame);};
 HorseInertia::Apply(0,&pair.rider,&pair.root,&pair.frame);assert(!state.pose.applied && !state.riderID && !state.busy);
 assert(HorseAnimTrace::row.rider.apply==HorseAnimTrace::InertiaApply::ContextLost);
 HorseInertia::Update(0,&pair.rider,&pair.horse,&pair.data,1.f/60,true);
 pair.process.weapon=true;HorseInertia::Apply(0,&pair.rider,&pair.root,&pair.frame);assert(!state.riderID);
 assert(HorseAnimTrace::row.rider.apply==HorseAnimTrace::InertiaApply::Weapon);
 pair.process.weapon=false;
 HorseInertia::Update(0,&pair.rider,&pair.horse,&pair.data,1.f/60,true);
 NiNode replacement;pair.data.nSceneRoot=&replacement;HorseInertia::Apply(0,&pair.rider,&replacement,&pair.frame);assert(!state.riderID);
 assert(HorseAnimTrace::row.rider.apply==HorseAnimTrace::InertiaApply::RootChanged);
 pair.data.nSceneRoot=&pair.root;HorseInertia::ClearAll();
 HorseInertia::Update(0,&pair.rider,&pair.horse,&pair.data,1.f/60,true);
 HorseInertia::Apply(0,&pair.rider,nullptr,&pair.frame);assert(!state.riderID);
 HorseInertia::Update(0,&pair.rider,&pair.horse,&pair.data,1.f/60,true);
 Drivables::forms.erase(pair.rider.refID);HorseInertia::Apply(0,&pair.rider,&pair.root,&pair.frame);assert(!state.riderID);
 for(auto& bone:pair.bones)assert(bone.references==0);
 Drivables::forms.clear();
 }
'''
code+=r'''
 {
  Pair player(0,0),companion(1,0);
  HorseInertia::BeginFrame();
  HorseInertia::Update(0,&player.rider,&player.horse,&player.data,1.f/60,true);
  HorseInertia::Update(1,&companion.rider,&companion.horse,&companion.data,1.f/60,true);
  HorseInertia::Clear(0);assert(HorseInertia::s_states[1].riderID==companion.rider.refID);
  HorseInertia::ClearAll();assert(!HorseInertia::s_states[1].riderID);
  Drivables::forms.clear();
 }
 std::printf("declined total %u\n",rejected);
 std::printf("horse inertia: %u native pose/angle combinations; production wrist IK, frame ownership, repeat publication, callback cancellation, weapon yield and root replacement passed\n",checked);
}
'''
with tempfile.TemporaryDirectory() as directory:
    path=Path(directory)/'horse.cpp';path.write_text(code)
    binary=Path(directory)/'horse'
    subprocess.run(['g++','-std=c++20','-O0','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I',str(ROOT),'-I',str(ROOT/'tests'),str(path),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
