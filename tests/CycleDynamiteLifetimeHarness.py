"""Execute production item teardown around native callbacks and world resets."""
import subprocess
from CycleQueueHarness import extract, root

src=(root/'drivables/RaceDynamite.cpp').read_text()
fixture=r'''
#include "dynamics/RaceDynamite.h"
#include <cassert>
#include <cstdio>
using namespace RaceDynamite;using UInt32=unsigned;
'''+extract(src,'struct Owned {')+r''';
struct Visual {unsigned id=0;};
Owned s_refs[kPickups],s_cleanup[kPickups];
Hand s_hands[kRacers];Rider s_riders[kRacers];Visual s_visual[kRacers];
unsigned s_flights[kFlights]{},s_generation=1,s_cleanupCount=0,s_count=0,s_pickupCount=0,s_threatCount=0;
float s_poseAge[kRacers]{};int s_press=0;bool s_active=false,s_aimCaptured=false; const char* s_failure=nullptr;
unsigned shots=0,retired=0,detached=0;bool resetFire=false,resetRetire=false,replaceCleanup=false;
bool Fire(unsigned i,Release r,const Track*){
 assert(r.fire && r.drop && r.fuse==s_hands[i].fuse);++shots;
 if(resetFire){++s_generation;s_active=true;s_count=5;s_hands[0].phase=Armed;}
 return true;
}
void Detach(Visual&){++detached;}
void Retire(Owned& owned){
 assert(owned.id<100);owned={};++retired;
 if(resetRetire){++s_generation;s_count=6;s_refs[1].id=100;}
 if(replaceCleanup){s_cleanup[0].id=101;s_cleanupCount=1;replaceCleanup=false;}
}
'''+extract(src,'void Stop(')+extract(src,'void Cleanup(')+r'''
void start(){
 resetFire=resetRetire=replaceCleanup=false;s_active=true;s_count=8;s_pickupCount=8;s_threatCount=8;s_press=1;
 shots=retired=detached=0;s_cleanupCount=2;
 for(unsigned i=0;i<8;++i){s_hands[i]={};s_refs[i]={i+1,50};s_visual[i]={i+1};s_riders[i]={};s_poseAge[i]=9;s_cleanup[i]={i+1,50};}
 s_hands[0].phase=Lit;s_hands[0].fuse=.2f;s_hands[1].phase=Throwing;s_hands[1].fuse=1;
 s_hands[2].phase=Preparing;s_hands[3].phase=Armed;
}
int main(){
 start();Stop(false);assert(shots==2 && detached==8 && retired==8 && !s_active && !s_count && !s_press);
 start();Stop(true);assert(!shots && !retired && detached==8 && !s_count && !s_cleanupCount);
 start();resetFire=true;Stop(false);assert(shots==1 && !retired && !detached && s_active && s_count==5 && s_hands[0].phase==Armed);
 start();resetRetire=true;Stop(false);assert(shots==2 && retired==1 && s_count==6 && s_refs[1].id==100);
 start();replaceCleanup=true;Cleanup();assert(retired==2 && s_cleanupCount==1 && s_cleanup[0].id==101);
 start();resetRetire=true;Cleanup();assert(retired==1 && s_count==6);
 puts("production dynamite teardown: lit drops once, unlit abort, old-world deletion avoided, callback generations and cleanup snapshots passed");
}
'''
out=root/'build/cycle_dynamite_20260916';out.mkdir(parents=True,exist_ok=True)
cpp=out/'lifetime.cpp';exe=out/'lifetime';cpp.write_text(fixture)
subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-I'+str(root),str(cpp),'-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
