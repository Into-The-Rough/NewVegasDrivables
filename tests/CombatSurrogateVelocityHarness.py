"""Exercise production target preparation against the native aim velocity contract."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]


def block(file, marker):
    source = (root / file).read_text()
    start = source.index(marker)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


fixture = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
using UInt32=unsigned; using UInt8=unsigned char;
struct Vector { float x=0,y=0,z=0,w=0; };
struct hkpCharacterProxy { Vector velocity; };
struct hkpWorldObject { enum { kFilterFlag_NoCollision=0x4000 }; void* pWorld=nullptr; unsigned filterFlags=0; };
struct bhkWorldObject { void* refObject=nullptr; void UpdateCollisionFilter() {} };
struct bhkCharacterController {
 void* refObject=nullptr; Vector velocity; float gravityMult=1,startingHeight=0,fallTimeElapsed=10;
 bhkWorldObject* chrPhantom=nullptr;
};
struct NiNode { void Hide() {} void ToggleCollision(unsigned) {} };
struct Actor {
 bhkCharacterController* cc=nullptr; NiNode* root=nullptr; Vector position{10,20,40,0};
 NiNode* GetRefNiNode() { return root; } float GetScale() { return .05f; }
};
struct Identity { unsigned id=1; Actor* ptr=nullptr; };
struct Candidate {
 unsigned serial=1; Identity actor; uintptr_t root=0,controller=0,phantom=0,worldObject=0,physicsWorld=0;
 bool collisionUpdated=false;
};
bool current=true, restrained=true;
unsigned SpawnedActorWorld() { return 1; }
bool RestrainCandidate(Candidate&) { return restrained; }
bool CandidateCurrent(Candidate&,unsigned,unsigned) { return current; }
Actor* ResolveIdentity(Identity i) { return i.ptr; }
bool CandidatePhysicsReady(Candidate&,Actor* a) { return a && a->cc; }
UInt8* GetCharCtrl(Actor* a) { return (UInt8*)a->cc; }
void Log(const char*,...) {}
'''
source = '\n'.join([
    block('drivables/ParkedVehicles.cpp', 'void SetWalkerVelocity('),
    block('drivables/ParkedVehicles.cpp', 'void ClearWalkerVelocity('),
    block('Drivables.cpp', 'void ResetFallTime(Actor* actor, UInt8* rawCtrl)'),
    block('drivables/VehicleCombat.cpp', 'static bool PrepareCandidate('),
])
tests = r'''
int main() {
 hkpCharacterProxy hk; hk.velocity={0,0,-120,0};
 bhkCharacterController cc; cc.refObject=&hk; cc.velocity={0,0,0,0};
 Actor actor; actor.cc=&cc; Candidate entry; entry.actor.ptr=&actor;
 //0x9a8660 reads proxy velocity even when controller velocity has already been cleared.
 assert(PrepareCandidate(entry,&actor));
 assert(hk.velocity.z==0 && cc.gravityMult==0 && cc.fallTimeElapsed==0 && cc.startingHeight==40);
 assert(cc.velocity.x==0 && cc.velocity.y==0 && cc.velocity.z==0);
 //subsequent preparation and rebuilt controllers must keep the same contract.
 hk.velocity={1,2,-300,4}; cc.velocity={5,6,-9,8}; cc.gravityMult=1;
 assert(PrepareCandidate(entry,&actor));
 assert(hk.velocity.x==0 && hk.velocity.y==0 && hk.velocity.z==0 && hk.velocity.w==0);
 assert(cc.velocity.x==0 && cc.velocity.y==0 && cc.velocity.z==0 && cc.velocity.w==0 && cc.gravityMult==0);
 bhkCharacterController replacement; hkpCharacterProxy fresh; fresh.velocity.z=-12;
 replacement.refObject=&fresh; actor.cc=&replacement;
 assert(PrepareCandidate(entry,&actor)); assert(fresh.velocity.z==0 && replacement.gravityMult==0);
 //missing native proxies and controllers are normal during 3d replacement.
 replacement.refObject=nullptr; replacement.gravityMult=1;
 assert(PrepareCandidate(entry,&actor)); assert(replacement.gravityMult==0);
 actor.cc=nullptr; assert(!PrepareCandidate(entry,&actor));
 actor.cc=&replacement; replacement.gravityMult=1; current=false;
 assert(!PrepareCandidate(entry,&actor)); assert(replacement.gravityMult==1);
 current=true; restrained=false;
 assert(!PrepareCandidate(entry,&actor)); assert(replacement.gravityMult==1);
 puts("combat target velocity: native proxy, gravity, repeat, replacement and lifetime gates passed");
}
'''
with TemporaryDirectory(prefix='combat-target-velocity-') as temporary:
    cpp = Path(temporary) / 'test.cpp'
    exe = Path(temporary) / 'test'
    cpp.write_text(fixture + source + tests)
    subprocess.run(['g++', '-std=c++20', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie',
                    str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
