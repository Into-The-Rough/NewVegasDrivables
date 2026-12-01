"""Check read-only trace bounds and type guards, not the live animation pipeline."""
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root/'drivables/RiderAnim.cpp').read_text()
a = source.index('\tstatic void TraceMotorcycleAnimation(')
b = source.index('\tstatic bool ApplyMotorcycleGripPose(', a)
code = r'''
#include <cassert>
#include <cmath>
#include <cstring>
#include <initializer_list>
using UInt32=unsigned;
struct V {float x=0,y=0,z=0;};
V VectorSub(V a,V b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
float VectorLength(V v){return sqrtf(v.x*v.x+v.y*v.y+v.z*v.z);}
struct Node {
 Node* m_parent=nullptr;void* m_controller=nullptr;V p;struct {float scale=1;} m_transformLocal;
 V& LocalTranslate(){return p;} V& WorldTranslate(){return p;} const char* GetName(){return "test";}
};
using NiAVObject=Node;
struct NiInterpolator {UInt32 vtbl=0;float flt08=0;};
constexpr UInt32 kVtbl_NiTransformInterpolator=123;
constexpr UInt32 kVtbl_NiBSplineTransformInterpolator=124,kVtbl_NiBSplineCompTransformInterpolator=125;
struct NiQuatTransform {V translate;struct {float w=1,x=0,y=0,z=0;} rotate;float scale=1;};
struct NiTransformInterpolator:NiInterpolator {NiQuatTransform transformValue;};
struct NiBSplineTransformInterpolator:NiInterpolator {NiQuatTransform transformValue;};
struct Blend {
 struct Item {NiInterpolator* interpolator=nullptr;unsigned priority=0;float weight=0,normalizedWeight=0,easeSpinner=0,updateTime=0;};
 Item* interpArray=nullptr;unsigned arraySize=0,interpCount=0,flags=0;NiInterpolator* singleInterp=nullptr;
};
struct Sequence {
 struct Block {NiInterpolator* interpolator=nullptr;void* controller=nullptr;Blend* blendInterpolator=nullptr;unsigned blendIdx=0,priority=0;};
 struct Tag {struct {const char* name=nullptr;const char* Get(){return name;}} m_kAVObjectName;};
 Block* controlledBlocks=nullptr;Tag* idTags=nullptr;unsigned numControlledBlocks=0,state=1;
 const char* sequenceName="test";float weight=1,lastScaledTime=0;
};
struct Manager {struct {Sequence** data=nullptr;unsigned numItems=0,capacity=0;} seqArray44;};
struct AnimData {Node* nSceneRoot=nullptr;Manager* controllerMngr=nullptr;};
struct Process {AnimData* data=nullptr;AnimData* GetAnimData(){return data;}};
struct Ragdoll {unsigned footIKAvailable=1,footIKEnabled=1,footIKActive=1,footIKEasingOut=0,footIKPendingEaseOut=0;float footIKPelvisOffset=-2.5f;};
struct Actor {Process* baseProcess=nullptr;Node* root=nullptr;Ragdoll* ragDollController=nullptr;Node* GetRefNiNode(){return root;}};
bool player=true;bool IsPlayerRider(Actor*){return player;}
struct BicycleRider {
 Node *nodesRoot=nullptr,*legSceneRoot=nullptr,*visualPivot=nullptr,*motorcycleNonAccum=nullptr;
 struct {Node* spine=nullptr;} nodes;
 struct {Node *pelvis=nullptr,*thighL=nullptr,*calfL=nullptr,*footL=nullptr;} legNodes;
};
float s_speed=0;struct {float throttle=0,reverse=0;} s_actions;
unsigned lines=0,branches=0,weights=0,values=0,sequences=0,nativeFoot=0;
void Log(const char* format,...){
 ++lines;
 if(strstr(format,"motorcycle branch:"))++branches;
 if(strstr(format,"motorcycle root weight:"))++weights;
 if(strstr(format,"motorcycle root value:"))++values;
 if(strstr(format,"motorcycle sequence:"))++sequences;
 if(strstr(format,"motorcycle native foot:"))++nativeFoot;
}
'''+source[a:b]+r'''
int main(){
 Node node;Actor actor;BicycleRider rider;Process process;AnimData data;Manager manager;
 actor.baseProcess=&process;actor.root=&node;rider.nodesRoot=&node;process.data=&data;data.nSceneRoot=&node;data.controllerMngr=&manager;
 player=false;TraceMotorcycleAnimation(rider,&actor);assert(!lines);player=true;
 rider.nodesRoot=nullptr;TraceMotorcycleAnimation(rider,&actor);assert(!lines);rider.nodesRoot=&node;
 node.m_parent=&node;rider.nodes.spine=&node;
 TraceMotorcycleAnimation(rider,&actor);assert(branches==8);node.m_parent=nullptr;rider.nodes.spine=nullptr;
 Sequence seq;Sequence* entries[]={nullptr,&seq};manager.seqArray44={entries,2,2};
 Sequence::Block blocks[2];Sequence::Tag tags[2];seq.controlledBlocks=blocks;seq.idTags=tags;seq.numControlledBlocks=2;
 tags[0].m_kAVObjectName.name="Bip01 NonAccum";tags[1].m_kAVObjectName.name="Bip01";
 Blend blend;Blend::Item item;NiTransformInterpolator transform;transform.vtbl=kVtbl_NiTransformInterpolator;
 blend.interpArray=&item;blend.arraySize=1;blocks[0].blendInterpolator=&blend;blocks[0].interpolator=&transform;
 NiInterpolator foreign;blocks[1].interpolator=&foreign;
 TraceMotorcycleAnimation(rider,&actor);assert(sequences==1&&weights==1&&values==1);
 blocks[0].blendIdx=255;TraceMotorcycleAnimation(rider,&actor);assert(weights==1&&values==2);
 seq.numControlledBlocks=257;TraceMotorcycleAnimation(rider,&actor);assert(sequences==2);
 manager.seqArray44.numItems=65;manager.seqArray44.capacity=65;TraceMotorcycleAnimation(rider,&actor);assert(sequences==2);
 manager.seqArray44.numItems=2;manager.seqArray44.capacity=1;TraceMotorcycleAnimation(rider,&actor);assert(sequences==2);
 assert(transform.vtbl==kVtbl_NiTransformInterpolator&&transform.transformValue.scale==1&&blocks[0].blendIdx==255);
 manager.seqArray44={entries,2,2};seq.numControlledBlocks=2;
 Ragdoll ragdoll;actor.ragDollController=&ragdoll;
 NiBSplineTransformInterpolator spline;
 for(unsigned type:{kVtbl_NiBSplineTransformInterpolator,kVtbl_NiBSplineCompTransformInterpolator}){
  spline.vtbl=type;spline.flt08=1.25f;spline.transformValue.translate.z=66.3f;
  auto before=spline;blocks[0].interpolator=&spline;unsigned count=values;
  TraceMotorcycleAnimation(rider,&actor);assert(values==count+1);
  assert(!memcmp(&before,&spline,sizeof(spline))&&ragdoll.footIKPelvisOffset==-2.5f);
 }
 assert(nativeFoot==2);
 blocks[0].interpolator=nullptr;unsigned count=values;TraceMotorcycleAnimation(rider,&actor);assert(values==count);
 actor.ragDollController=nullptr;unsigned footCount=nativeFoot;TraceMotorcycleAnimation(rider,&actor);assert(nativeFoot==footCount);
 Node replacement;data.nSceneRoot=&replacement;unsigned before=lines;
 TraceMotorcycleAnimation(rider,&actor);assert(lines==before);
 data.nSceneRoot=nullptr;TraceMotorcycleAnimation(rider,&actor);assert(lines==before);
}
'''
work = root/'build/motorcycle_foot_trigger'
work.mkdir(parents=True, exist_ok=True)
cpp=work/'trace.cpp';cpp.write_text(code)
for name,flags in [('trace',['-O2']),('trace_san',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer'])]:
    exe=work/name
    subprocess.run(['g++','-std=c++17',*flags,str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('motorcycle trace: root identity, bounded parent/sequence/block reads, sparse entries, blend slot and interpolator type guards PASS')
