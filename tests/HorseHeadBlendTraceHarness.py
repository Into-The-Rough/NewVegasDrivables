"""Exercise the production observer's bounds and value-only native snapshot."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT/'drivables/HorsePivotTrace.cpp').read_text()
observer = source[source.index('\tvoid CaptureHeadBlend('):source.index('\n\tvoid CaptureNeck(')]
fixture = r'''
#include "drivables/HorseAnimTrace.h"
#include <cassert>
#include <cstring>
struct NiFixedString {
 const char* value;
 static NiFixedString Intern(const char*) { return {"Bip01 Head"}; }
 const char* Get() const {return value;}
};
struct NiInterpolator {};
struct NiBlendInterpolator {
 struct Item {NiInterpolator* interpolator;float weight,normalizedWeight;unsigned priority;float easeSpinner,updateTime;};
 unsigned flags=0,interpCount=0,highPriority=0,nextHighPriority=0,arraySize=0;
 float weightThreshold=0;
 Item* interpArray=nullptr;
};
struct NiControllerSequence {
 enum {kState_Inactive,kState_Animating};
 struct Block {NiInterpolator* interpolator;NiBlendInterpolator* blendInterpolator;};
 struct Tag {NiFixedString m_kAVObjectName;};
 void* manager=nullptr;
 unsigned state=1,numControlledBlocks=0;
 Block* controlledBlocks=nullptr;
 Tag* idTags=nullptr;
};
struct Ragdoll {unsigned isLookIK=1,byte0B3=1,byte0B2=0;};
struct Actor {Ragdoll* ragDollController=nullptr;};
struct Idle {NiControllerSequence* agSequence;};
struct AnimData {
 enum {kSequence_Movement=1};
 Actor* actor=nullptr;
 void* controllerMngr=nullptr;
 NiControllerSequence* animSequence[2]={};
 NiControllerSequence* animSeq100=nullptr;
 Idle* idleAnim=nullptr;
};
namespace HorseAnimTrace {
 Frame row={}; bool active=true;
 Frame* Current(){return active?&row:nullptr;}
}
'''
tests = r'''
int main(){
 using namespace HorseAnimTrace;
 AnimData data;Ragdoll ragdoll;Actor actor{&ragdoll};data.actor=&actor;
 int manager;data.controllerMngr=&manager;
 NiInterpolator interpolators[8];NiBlendInterpolator::Item entries[16]={};
 NiBlendInterpolator blend;blend.arraySize=16;blend.interpCount=8;blend.interpArray=entries;
 blend.flags=2;blend.highPriority=60;blend.nextHighPriority=30;blend.weightThreshold=.1f;
 for(unsigned i=0;i<8;++i)entries[i*2]={&interpolators[i],1,.125f,30,.25f,float(i)};
 NiControllerSequence::Block block{&interpolators[0],&blend};
 NiControllerSequence::Tag tag{NiFixedString::Intern("Bip01 Head")};
 NiControllerSequence move;move.manager=&manager;move.numControlledBlocks=1;
 move.controlledBlocks=&block;move.idTags=&tag;data.animSequence[1]=&move;
 NiControllerSequence action=move;NiControllerSequence::Block actionBlock{&interpolators[1],&blend};
 action.controlledBlocks=&actionBlock;Idle idle{&action};data.idleAnim=&idle;
 CaptureHeadBlend(&data);
 assert(row.headBlend.lookValid&&row.headBlend.lookActive&&row.headBlend.lookAllowed);
 assert(row.headBlend.count==8&&row.headBlend.captured==6&&row.headBlend.flags==2);
 assert(row.headBlend.items[0].owners==1&&row.headBlend.items[1].owners==2);
 assert(row.headBlend.items[5].slot==10&&row.headBlend.items[5].normalized==.125f);
 auto snapshot=row.headBlend;entries[0].easeSpinner=.9f;
 assert(snapshot.items[0].ease==.25f);
 blend.arraySize=33;CaptureHeadBlend(&data);assert(!row.headBlend.captured&&row.headBlend.count==8);
 blend.arraySize=16;blend.interpArray=nullptr;CaptureHeadBlend(&data);assert(!row.headBlend.captured);
 move.numControlledBlocks=129;data.idleAnim=nullptr;CaptureHeadBlend(&data);assert(!row.headBlend.token);
 move.numControlledBlocks=1;move.manager=nullptr;CaptureHeadBlend(&data);assert(!row.headBlend.token);
 move.manager=&manager;move.state=0;CaptureHeadBlend(&data);assert(!row.headBlend.token);
 move.state=1;move.idTags=nullptr;CaptureHeadBlend(&data);assert(!row.headBlend.token);
 data.actor=nullptr;CaptureHeadBlend(&data);assert(!row.headBlend.lookValid);
 CaptureHeadBlend(nullptr);active=false;CaptureHeadBlend(&data);
}
'''
with TemporaryDirectory() as directory:
    path = Path(directory)/'observer.cpp'
    path.write_text(fixture+observer+tests)
    exe = Path(directory)/'observer'
    subprocess.run(['g++', '-std=c++17', '-g', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-I', str(ROOT),
                    str(path), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print('PASS: bounded head blend snapshot, sparse entries, truncation, missing contexts and copy lifetime')
