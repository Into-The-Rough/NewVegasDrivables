"""Exercise the actual distance-gate hook against native full/cheap movement selection."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/RiderAnim.cpp").read_text()


def block(name):
    start = source.index(name)
    end, depth = source.index("{", start) + 1, 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


fixture = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#define __fastcall
#define __thiscall
using UInt32=std::uintptr_t;using LONG=long;
constexpr unsigned kMaxAiSessions=8;
volatile LONG s_livingMountRootMotionRefIDs[1+kMaxAiSessions]={};
LONG InterlockedCompareExchange(volatile LONG* p,LONG value,LONG expected){auto old=*p;if(old==expected)*p=value;return old;}
struct Actor{UInt32 refID;bool nativeFull=false;};
unsigned calls=0,installs=0;
bool Original(Actor* actor){++calls;return actor && actor->nativeFull;}
struct CallDetour {
 bool ReplaceCall(UInt32 at,UInt32 hook){assert(at==0x92F7BC && hook);++installs;return true;}
 UInt32 GetOverwrittenAddr(){return reinterpret_cast<UInt32>(&Original);}
};
void Log(const char*,...){}
'''
production = block("static bool IsActiveLivingMount(") + block("namespace MountedPhysics")
tests = r'''
int main(){
 using namespace MountedPhysics;
 InitHooks();InitHooks();assert(installs==1);
 Actor horse{42},foreign{43},native{44,true};
 assert(!NeedsControllerUpdate(&horse,nullptr));
 for(unsigned slot=0;slot<=kMaxAiSessions;++slot){
  s_livingMountRootMotionRefIDs[slot]=42;
  assert(NeedsControllerUpdate(&horse,nullptr));
  assert(!NeedsControllerUpdate(&foreign,nullptr));
  assert(NeedsControllerUpdate(&native,nullptr));
  s_livingMountRootMotionRefIDs[slot]=0;
  assert(!NeedsControllerUpdate(&horse,nullptr));
 }
 assert(calls==1+4*(kMaxAiSessions+1));
 s_livingMountRootMotionRefIDs[kMaxAiSessions]=42;
 //native mobileobject::move uses the predicate to bypass its distant navmesh shortcut.
 bool distant=true;
 assert(!(!distant || Original(&horse)));
 assert(!distant || NeedsControllerUpdate(&horse,nullptr));
 assert(!(!distant || NeedsControllerUpdate(&foreign,nullptr)));
 s_livingMountRootMotionRefIDs[kMaxAiSessions]=0;
 assert(!NeedsControllerUpdate(&horse,nullptr));
 std::puts("mounted physics: native result chained once, all ownership slots, distant selection and release passed");
}
'''
with TemporaryDirectory() as directory:
    path = Path(directory)
    (path / "physics.cpp").write_text(fixture + production + tests)
    subprocess.run(["g++", "-std=c++17", "-O1", "-g", "-fsanitize=address,undefined", "-no-pie",
                    "-Wall", "-Wextra", "-Werror", str(path / "physics.cpp"), "-o", str(path / "physics")], check=True)
    subprocess.run([str(path / "physics")], check=True)
