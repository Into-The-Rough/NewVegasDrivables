#!/usr/bin/env python3
"""Exercise the production post-listener observer with independently chained originals."""

import subprocess
import tempfile
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]


def main():
    source=(ROOT/'drivables/BumperContacts.cpp').read_text()
    start=source.index('\ttemplate<unsigned Site> static void __cdecl DispatchHook(')
    hook=source[start:source.index('\n\tvoid InitHooks()',start)]
    code=r'''
#define main OtherTests
#include "tests/BumperContactsHarness.cpp"
#undef main
#define __cdecl
namespace HavokContact {using EntityListeners=hkpRigidBody;}
namespace Drivables::BumperContacts {
using Dispatch=void(*)(hkpRigidBody*,HavokContact::Event*);
static Dispatch s_original[4];
HOOK
}
static unsigned called[4]={};static bool reject=false;
template<unsigned Site> void Original(hkpRigidBody*,HavokContact::Event* e){++called[Site];if(reject)e->properties->flags|=8;}
int main(){
 using namespace BumperContacts;
 s_live=true;s_hkImpScale=2;
 s_original[0]=Original<0>;s_original[1]=Original<1>;s_original[2]=Original<2>;s_original[3]=Original<3>;
 Fixture a(1,0xB03),b(2,0xB03);hkpRigidBody ra,rb;At(a,ra,0,0,0);At(b,rb,400,0,0);
 HavokContact::Point point{{175.f/7,0,5,0},{-1,0,0,0}};
 HavokContact::Properties props;float speed=-10*HavokBody::kVelScale*70*s_hkImpScale;
 HavokContact::Event e;e.body[0]=&ra;e.body[1]=&rb;e.point=&point;e.properties=&props;e.separatingVelocity=&speed;
 DispatchHook<0>(&ra,&e);Flush();assert(!Bumpers::Find(1,0xB03));
 e.source=1;reject=true;DispatchHook<1>(&rb,&e);reject=false;Flush();assert(!Bumpers::Find(1,0xB03));
 props.flags=0;e.source=0;rb.count=0;DispatchHook<0>(&ra,&e);Flush();
 assert(Damage(1,0xB03,0)==60&&Damage(2,0xB03,1)==60);
 Bumpers::Reset();At(a,ra,0,0,0);At(b,rb,400,0,0);rb.count=1;e.source=0;e.type=0;
 DispatchHook<2>(&ra,&e);Flush();assert(!Bumpers::Find(1,0xB03));
 e.source=1;DispatchHook<3>(&rb,&e);Flush();assert(Damage(1,0xB03,0)==60&&Damage(2,0xB03,1)==60);
 assert(called[0]==2&&called[1]==1&&called[2]==1&&called[3]==1);
 puts("bumper observer PASS: all four originals chained, final-entity dispatch, later listener rejection, absent second listener, TOI");
}
'''.replace('HOOK',hook)
    with tempfile.TemporaryDirectory(prefix='bumper-contact-hook-') as tmp:
        path=Path(tmp)/'hook.cpp';path.write_text(code)
        for flags in (['-O2'],['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer']):
            exe=Path(tmp)/'hook'
            subprocess.run(['g++','-std=c++17','-pthread','-Wno-multichar',*flags,'-I',str(ROOT),str(path),str(ROOT/'drivables/VehicleAddonParts.cpp'),str(ROOT/'tests/VehicleAddonPartsLegacyFixtures.cpp'),'-o',str(exe)],check=True)
            subprocess.run([str(exe)],check=True)


if __name__=='__main__':main()
