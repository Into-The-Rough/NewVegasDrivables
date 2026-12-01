"""Replay the original heave block against the extracted owner across support changes."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess
root=Path(__file__).resolve().parents[1]
old=subprocess.check_output(['git','show','5f7ebb83:Drivables.cpp'],cwd=root,text=True)
a=old.index('\t\t//supported motion filters the moving spring datum')
old=old[a:old.index('\t\t//actor z is controller-owned',a)]
bindings={'s_airborne':'support.airborne','inclineAngle':'support.incline','s_fSuspF':'support.force','s_fPlus':'support.penetration','s_fLastEff':'support.effectiveLength','s_fWheelGnd':'support.grounded','s_fSpringLen':'support.length','s_landReboundTime':'landing.reboundTime','s_landingGate.candidate':'landing.candidate','s_landCaptureTime':'landing.captureTime','s_dbgPlusMax':'diagnostics.penetrationMax','s_dbgBodyConstraint':'diagnostics.constraints','s_dbgBodyTarget':'diagnostics.target','s_dbgBodySettled':'diagnostics.settled'}
for field in ['bodyOff','fVertVel2','fVertAcc','iStuck']:bindings['s_'+field]='state.'+field
for before,after in sorted(bindings.items(),key=lambda x:-len(x[0])):old=old.replace(before,after)
prefix=r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include "drivables/BodyHeaveRuntime.h"
using namespace Drivables;using namespace BodyHeaveRuntime;
void Before(State& state,const Config& c,const Support& support,Landing landing,float dt,Diagnostics& diagnostics){
'''
test=r'''
int main(){
 State a[3],b[3];Diagnostics before;Config c;
 c.mass=1000;c.restLenF=40;c.restLenR=50;c.travelF=20;c.travelR=25;c.stiffF=800;c.stiffR=900;
 for(unsigned i=0;i<12000;++i){
  unsigned n=i%3;if(i%101==0){a[n]={};b[n]={};}
  if(i%157==0){a[n]=a[(n+1)%3];b[n]=b[(n+1)%3];}
  float force[4],pen[4],len[4],oldEff[4],newEff[4];bool grounded[4];
  for(unsigned w=0;w<4;++w){force[w]=float((i+w*53)%15000);pen[w]=float(int((i+w*7)%45)-30);len[w]=float((i+w*13)%60);oldEff[w]=newEff[w]=len[w];grounded[w]=(i/11+w)%5!=0;}
  c.rigidDeck=i%97==0;bool air=i%17<5;float dt=i%149==0?0:float(i%5+1)/240;
  Landing landing{i%19<3,i%23<4?0.5f:0,i%29<3?0.1f:0};
  Before(a[n],c,{force,pen,len,oldEff,grounded,air,float(i%30)*.01f},landing,dt,before);
  Advance(b[n],c,{force,pen,len,newEff,grounded,air,float(i%30)*.01f},landing,dt);
  assert(a[n].bodyOff==b[n].bodyOff&&a[n].fVertVel2==b[n].fVertVel2&&a[n].fVertAcc==b[n].fVertAcc&&a[n].iStuck==b[n].iStuck);
  for(unsigned w=0;w<4;++w)assert(oldEff[w]==newEff[w]);
  assert(before.penetrationMax==diagnostics.penetrationMax&&before.target==diagnostics.target&&before.constraints==diagnostics.constraints&&before.settled==diagnostics.settled);
  assert(std::isfinite(b[n].bodyOff)&&b[n].bodyOff>=-30&&b[n].bodyOff<=45);
  if(c.rigidDeck)assert(b[n].bodyOff==0&&b[n].fVertVel2==0&&b[n].fVertAcc==0&&!b[n].iStuck);
 }
 puts("body heave: 12000 frames, support loss/landing/rigid deck, bank copies/resets and diagnostics PASS");
}
'''
with TemporaryDirectory() as folder:
 cpp=Path(folder)/'heave.cpp';cpp.write_text(prefix+old+'}\n'+test)
 for flags in [['-O2'],['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer']]:
  exe=Path(folder)/'heave'
  subprocess.run(['g++','-std=c++17',*flags,'-I',str(root),str(cpp),str(root/'drivables/BodyHeaveRuntime.cpp'),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)
