#!/usr/bin/env python3
"""Exercise the shot-door initializer with the production debris visibility helper."""

from pathlib import Path
import argparse
import subprocess
import tempfile


def function(code,marker):
    start=code.index(marker);brace=code.index('{',start);depth=0
    for i in range(brace,len(code)):
        depth+=(code[i]=='{')-(code[i]=='}')
        if not depth:return code[start:i+1]
    raise AssertionError(marker)


ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--baseline')
    args = parser.parse_args()
    source = subprocess.check_output(['git', 'show', f'{args.baseline}:Drivables.cpp'], cwd=ROOT, text=True) \
        if args.baseline else (ROOT / 'drivables/DoorDamageRuntime.cpp').read_text()
    initialize = function(source, 'static bool InitializeDetachedDoorProp(')
    start = source.index('\tstruct DetachedDoorProp\n')
    state = source[start:source.index('\n\tconstexpr UInt32 kDetachedDoorPropCount', start)]
    code = r'''
#define main OtherDebrisTests
#include "tests/BonnetDebrisHarness.cpp"
#undef main
//only OtherDebrisTests reaches these, and it is linked but never run
namespace Drivables::VehicleAddonParts {
const BonnetProfiles::Profile* FindBonnetProp(unsigned){return nullptr;}
const BootProfiles::Profile* FindBootProp(unsigned){return nullptr;}
const BumperProfiles::Part* FindBumperProp(unsigned){return nullptr;}
const char* PropMarker(unsigned id){return id==0x01000C98?"DeSotoDoorRLDebris":nullptr;}
}
#include "drivables/DoorDamage.h"
#define __declspec(x)
using namespace Drivables;
constexpr unsigned kFunc_ActivateEntity=0xC9C1D0,kFunc_ApplyLinearImpulse=0x9B0C50;
static float s_hkImpScale=1;
static unsigned activated=0,impulses=0;
static float applied[4];
template<class T> T ThisCall(unsigned address,UInt8*) { assert(address==kFunc_ActivateEntity);++activated; }
template<class T> T ThisCall(unsigned address,UInt8*,float (*impulse)[4]) {
    assert(address==kFunc_ApplyLinearImpulse);++impulses;memcpy(applied,*impulse,sizeof(applied));
}
STATE
INITIALIZE
int main() {
    Fixture car(70),rear(71);
    rear.base.refID=0x01000C98;
    forms[rear.base.refID]=&rear.base;
    rear.root.name="DeSotoDoorRLDebris";
    NiAVObject glass;
    glass.name="DeSotoGlass_RearLeft_DoorRL";
    rear.root.child=&glass;
    rear.ref.root=nullptr;
    nextProp=&rear.ref;
    assert(BonnetDebris::Spawn(&car.ref,0xC98,NiTransform(),{},{},"DeSotoGlass_RearLeft_DoorRL"));
    assert(!(glass.m_flags&1));
    forms.erase(car.ref.refID);
    rear.ref.root=&rear.root;
    BonnetDebris::Update(.01f);
    assert((glass.m_flags&1)&&rear.root.alphaUpdates==1);
    BonnetDebris::Reset();
    BonnetDebris::ShowImmediately(nullptr);
    NiAVObject ordinary;ordinary.fadeNode=false;
    BonnetDebris::ShowImmediately(&ordinary);assert(ordinary.m_flags==0x10);
    Fixture immediate(1);DetachedDoorProp first;NiAVObject pane;pane.name="GlassL";immediate.root.child=&pane;
    first.refID=1;first.launchVelocity={140,-180,180};first.shatteredGlass="GlassL";
    assert(InitializeDetachedDoorProp(first,&immediate.ref));
    assert(pane.m_flags&1);
    assert(first.lifecycle.physicsInitialized&&first.lifecycle.physicsAge==0);
    assert(immediate.root.currentFade==1&&immediate.root.lastFade==1&&immediate.root.shaderFade==1);
    assert(immediate.root.m_flags==(0x10|NiAVObject::kNiFlag_IgnoreFade|NiAVObject::kNiFlag_TopFadeNode));
    assert(activated==1&&impulses==1&&immediate.root.alphaUpdates==1);
    assert(std::fabs(applied[0]-140*35*.0699219f)<.001f&&applied[3]==0);
    for(unsigned i=0;i<30;++i)assert(!InitializeDetachedDoorProp(first,&immediate.ref));
    assert(immediate.root.alphaUpdates==1&&impulses==1);
    Fixture delayed(2);DetachedDoorProp pending;
    pending.refID=2;pending.launchVelocity={1,2,3};delayed.ref.body=nullptr;
    for(unsigned i=0;i<5;++i) {
        DoorDamage::AdvanceDebris(pending.lifecycle,.0054f);
        assert(!InitializeDetachedDoorProp(pending,&delayed.ref));
    }
    assert(!pending.lifecycle.physicsInitialized&&delayed.root.alphaUpdates==0);
    delayed.ref.body=&delayed.body;delayed.body.pWorld=nullptr;
    delayed.root.lastFade=.1f;delayed.root.currentFade=.2f;delayed.root.shaderFade=.2f;
    assert(InitializeDetachedDoorProp(pending,&delayed.ref));
    assert(delayed.body.pWorld&&delayed.root.lastFade==1&&delayed.root.currentFade==1&&delayed.root.shaderFade==1);
    assert(std::fabs(pending.lifecycle.age-.027f)<.0001f&&pending.lifecycle.physicsAge==0);
    assert(delayed.body.filterFlags&hkpWorldObject::kFilterFlag_NoCollision);
    DoorDamage::AdvanceDebris(pending.lifecycle,.149f);assert(!DoorDamage::ShouldArmCollision(pending.lifecycle,.15f));
    DoorDamage::AdvanceDebris(pending.lifecycle,.002f);assert(DoorDamage::ShouldArmCollision(pending.lifecycle,.15f));
    for(unsigned i=0;i<30;++i)assert(!InitializeDetachedDoorProp(pending,&delayed.ref));
    assert(delayed.root.alphaUpdates==1&&impulses==2);
    Fixture invalid(3);DetachedDoorProp rejected;rejected.refID=3;
    invalid.body.motion.bodyMassInv=0;invalid.collision.allowMotionChange=false;
    assert(!InitializeDetachedDoorProp(rejected,&invalid.ref));
    assert(invalid.root.alphaUpdates==0&&!rejected.lifecycle.physicsInitialized&&impulses==2);
    assert(!InitializeDetachedDoorProp(rejected,nullptr));
    std::puts("shot-door initializer PASS: immediate/deferred full opacity, fade-state/shader contract, one visibility update, unchanged impulse/collision timing, failed initialization");
}
'''.replace('STATE', state).replace('INITIALIZE', initialize)
    with tempfile.TemporaryDirectory(prefix='detached-door-fade-') as temporary:
        path = Path(temporary) / 'test.cpp'
        path.write_text(code)
        for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie']):
            binary = Path(temporary) / 'test'
            subprocess.run(['g++', '-std=c++17', *flags, '-I', str(ROOT), str(path), '-o', str(binary)], check=True)
            subprocess.run([str(binary)], check=True)


if __name__ == '__main__':
    main()
