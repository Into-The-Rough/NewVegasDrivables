"""Check dismount trace lifetime, sampling and non-developer exclusion."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = '\n'.join(line for line in (root / 'src/RiderOnFootTrace.cpp').read_text().splitlines()
                   if not line.startswith('#include'))
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <string>
#include "src/RiderOnFootTrace.h"
struct Actor;
struct NiVector3 {float x=1,y=2,z=3;};
struct Node {struct Transform {NiVector3 translate;} m_transformWorld,m_transformLocal;};
struct Form {unsigned refID=42;};
struct TESPackage : Form {unsigned type=4;};
struct Sequence {unsigned state=1;float weight=1,lastScaledTime=.125f;const char* sequenceName="SpecialIdle_DrvCy_RideLoop_01.kf";};
struct Idle {Form* idleForm=nullptr;};
struct AnimData {Actor* actor=nullptr;Node* nSceneRoot=nullptr;Node* nPelvis=nullptr;Idle* idleAnim=nullptr;Idle* queuedIdleAnim=nullptr;Sequence* animSequence[8]{};unsigned animGroupIDs[8]{};};
struct BaseProcess {AnimData* data=nullptr;TESPackage* package=nullptr;AnimData* GetAnimData(){return data;}TESPackage* GetCurrentPackage(){return package;}};
struct Actor {unsigned refID=99,lifeState=0,sitSleepState=0;BaseProcess* baseProcess=nullptr;NiVector3 position;bool IsSneaking(){return true;}};
namespace Drivables {unsigned logs=0;std::string text;
void Log(const char* format,...){char buf[1024];va_list a;va_start(a,format);vsnprintf(buf,sizeof buf,format,a);va_end(a);text+=buf;text+='\n';++logs;}}
'''
checks = r'''
using namespace Drivables;
int main(){
 RiderOnFootTrace::State state;Actor actor;BaseProcess process;AnimData data;Sequence sequence;TESPackage package;
 actor.baseProcess=&process;process.data=&data;process.package=&package;data.actor=&actor;data.animSequence[0]=&sequence;
 auto tick=[&](bool riding,float dt){RiderOnFootTrace::Update(state,&actor,17,riding,true,dt);};
 tick(false,.1f);assert(!logs);
 tick(true,.1f);tick(false,.1f);
#if DRIVABLES_BUILD_MODE == 0
 assert(logs==3&&text.find("SpecialIdle_DrvCy_RideLoop_01.kf")!=std::string::npos);
 assert(text.find("combat 1 sneak 1")!=std::string::npos);
 auto before=logs;tick(false,.1f);assert(logs==before);
 for(int i=0;i<700;++i)tick(false,.1f);
 before=logs;for(int i=0;i<50;++i)tick(false,.1f);assert(logs==before);
 tick(true,.1f);tick(false,.1f);assert(logs==before+3);
 before=logs;actor.baseProcess=nullptr;tick(true,.1f);tick(false,.1f);assert(logs==before+1);
 before=logs;RiderOnFootTrace::Update(state,nullptr,17,false,false,.1f);assert(logs==before);
#else
 assert(!logs&&!state.ridden&&!state.remaining);
#endif
 puts("on-foot trace: dismount edge, sampling, expiry, remount and build-mode exclusion passed");
}
'''
with TemporaryDirectory() as folder:
    cpp = Path(folder) / 'trace.cpp'
    binary = Path(folder) / 'trace'
    cpp.write_text(fixture + source + checks)
    for mode in (0, 1, 2):
        subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                        '-fno-omit-frame-pointer', f'-DDRIVABLES_BUILD_MODE={mode}',
                        '-I', str(root), str(cpp), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
journeys = (root / 'drivables/RiderJourneys.cpp').read_text()
assert journeys.index('RiderOnFootTrace::Update(') < journeys.index('if (fighting && (j.trip.suspended || j.trip.stage')
