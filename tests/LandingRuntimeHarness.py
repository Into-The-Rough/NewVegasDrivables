"""Replay landing candidate, rebound authorization, settling and takeoff seed."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import re
root=Path(__file__).resolve().parents[1]
source=subprocess.check_output(['git','show','5f7ebb83:Drivables.cpp'],cwd=root,text=True)
def section(start,end):
 a=source.index(start);return source[a:source.index(end,a)]
def function(marker):
 a=source.index('{',source.index(marker));depth=1;b=a
 while depth:b+=1;depth+=(source[b]=='{')-(source[b]=='}')
 return source[a+1:b]
fields=['landImpact','landCandidateImpact','landingGate','airDur','airSpd','airTerr','landCaptureHk','landCaptureTime','landReboundHk','landReboundTime','landReboundPending','landResponse']
bind={ 's_'+f:'state.'+f for f in fields }
bind.update({'s_airAttitude':'attitude','s_cur->vehRefID':'vehicleID','s_fSpringLen':'support.length','s_fWheelGnd':'support.grounded','s_fFrontGnd':'support.front','s_fRearGnd':'support.rear','chassisContact':'support.chassis','supportTotal':'support.total','airContactValid':'support.airValid','airContact':'support.air','s_dbgAirGap':'support.airGap','vzMS':'verticalSpeed','headingVel':'speed','QueueVehicleDetonation':'queueDetonation','SInt8':'signed char'})
def replace(text,mapping):
 for a,b in sorted(mapping.items(),key=lambda x:-len(x[0])):text=re.sub(r'(?<![\w.])'+re.escape(a)+r'\b',b,text)
 return text
capture=replace(section('\t\tif (contactEvent == DrivingDynamics::kLandingContactCandidate)', '\t\tif (contactEvent == DrivingDynamics::kLandingContactCommit)'),bind)
queue=replace(function('static bool QueueLandingResponse'),bind)
settle=section('\t\tbool responseSettled =','\t\tif (landedThisFrame && s_cfg.hopper)')
settle=settle.replace('(s_fWheelSupport[0] + s_fWheelSupport[1]\n\t\t\t\t\t+ s_fWheelSupport[2] + s_fWheelSupport[3])','supportTotal')
settle=replace(settle,{**{'s_'+f:'state.'+f for f in fields},'s_airborne':'airborne','s_fFrontGnd':'front','s_fRearGnd':'rear'})
seed=section('\t\t\tfloat forceTotal = releaseForce[0]','\n\t\t}')
seed=replace(seed,{'releaseForce':'support.force','releaseSupport':'support.support','releaseVelocity':'support.velocity','dynamicsRear':'launch.rearDistance','dynamicsWheelbase':'launch.wheelbase','dynamicsTrack':'launch.track','vzMS':'launch.verticalSpeed','s_aiDriving':'launch.ai','selfRightingAttitude':'launch.selfRighting','stabilizedAttitude':'launch.stabilized',**{'s_'+f:'state.'+f for f in ['fPitchVel','fRollVel','fPitchApply','fRollApply','airAttitude','airPresentation']}})
prefix=r'''
#include "drivables/LandingRuntime.h"
#include "drivables/ChassisAttitude.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
void Log(const char*,...){}
namespace Drivables{float Approach(float c,float t,float r,float dt){float f=r*dt;if(f>1)f=1;return c+(t-c)*f;}}
using namespace Drivables;using namespace LandingRuntime;
std::vector<UInt32> detonations;
void Detonate(UInt32 id){detonations.push_back(id);}
'''
functions='void BeforeCapture(State& state,const Config& c,const DrivingDynamics::AirborneAttitude& attitude,const Support& support,DrivingDynamics::LandingContactEvent contactEvent,float verticalSpeed,float speed){'+capture+'}\n'
functions+='bool BeforeQueue(State& state,DrivingDynamics::AirborneAttitude& attitude,const Config& c,UInt32 vehicleID,float frontDistance,float rearDistance,float halfTrack,void(*queueDetonation)(UInt32)){'+queue+'}\n'
functions+='void BeforeSettle(State& state,bool airborne,bool front,bool rear,float supportTotal,float dt){'+settle+'}\n'
functions+='void BeforeSeed(ChassisAttitude::State& state,const Config& c,const ChassisAttitude::ReleaseSupport& support,ChassisAttitude::Launch launch){'+seed+'}\n'
test=r'''
int main(){
 State a[3]{},b[3]{};ChassisAttitude::State ca[3]{},cb[3]{};Config c;
 c.mass=1200;c.restLenF=40;c.restLenR=45;c.travelF=20;c.travelR=25;c.crashDetonateSpeed=22;
 for(unsigned i=0;i<6000;++i){
  unsigned n=i%3;if(i%131==0){a[n]={};b[n]={};ca[n]={};cb[n]={};}
  if(i%197==0){a[n]=a[(n+1)%3];b[n]=b[(n+1)%3];ca[n]=ca[(n+1)%3];cb[n]=cb[(n+1)%3];}
  float len[4],force[4],release[4],velocity[4];bool grounded[4];
  for(unsigned w=0;w<4;++w){len[w]=float((i+w*7)%50);force[w]=float((i+w*53)%2000);release[w]=float((i+w)%5)*.25f;velocity[w]=float(int((i+w)%250)-125);grounded[w]=(i+w)%3!=0;}
  c.bicycle=i%7==0;c.rigidDeck=i%11==0;
  ca[n].fPitchVel=cb[n].fPitchVel=float(int(i%41)-20);ca[n].fRollVel=cb[n].fRollVel=5;
  ChassisAttitude::Launch launch{90,180,120,float(int(i%61)-30),i%3==0,i%5==0,i%7==0};
  BeforeSeed(ca[n],c,{release,force,velocity},launch);ChassisAttitude::BeginFlight(cb[n],c,{release,force,velocity},launch);
  a[n].airDur=b[n].airDur=float(i%41)*.03f;
  a[n].landingGate.candidate=b[n].landingGate.candidate=i%3==0;
  a[n].landingGate.flight=b[n].landingGate.flight=i%7==0;
  DrivingDynamics::AirborneContact air;air.upDot=.3f;air.contactGap=10;
  Support support{len,grounded,grounded[0]||grounded[1],grounded[2]||grounded[3],i%5==0,float(i%11)*.1f,i%3==0,air,9};
  auto event=i%2?DrivingDynamics::kLandingContactCandidate:DrivingDynamics::kLandingContactCommit;
  BeforeCapture(a[n],c,ca[n].airAttitude,support,event,-float(i%31),15);
  Capture(b[n],c,cb[n].airAttitude,support,event,-float(i%31),15);
  a[n].landImpact=a[n].landCandidateImpact;b[n].landImpact=b[n].landCandidateImpact;
  detonations.clear();bool x=BeforeQueue(a[n],ca[n].airAttitude,c,17,90,90,60,Detonate);auto ids=detonations;
  detonations.clear();bool y=QueueResponse(b[n],cb[n].airAttitude,c,17,90,90,60,Detonate);assert(x==y&&ids==detonations);
  BeforeSettle(a[n],i%7==0,support.front,support.rear,support.total,.02f);
  Settle(b[n],i%7==0,support.front,support.rear,support.total,.02f);
  CHECKS
 }
 puts("landing runtime: 6000 frames, launch/capture/bottoming/rebound budget/settling, callback order and banks PASS");
}
'''
checks=[]
for f in ['vertical','horizontal','energyKJ','severity','flight','pitch','roll','pitchRate','rollRate','upDot','axle','side','bottomed','chassis','tumbled']:checks.append(f'assert(a[n].landImpact.{f}==b[n].landImpact.{f});')
for f in ['strongestImpact','servicedImpact','reboundSpeedSquared','reboundBudgetSquared','separationTime','settledTime','responseCount','rearmed']:checks.append(f'assert(a[n].landResponse.{f}==b[n].landResponse.{f});')
for f in ['landCaptureHk','landCaptureTime','landReboundHk','landReboundTime','landReboundPending']:checks.append(f'assert(a[n].{f}==b[n].{f});')
for owner,fields in [('airAttitude',['pitch','roll','pitchRate','rollRate','tumbling']),('airPresentation',['heave','heaveRate','pitchJiggle','rollJiggle','pitchJiggleRate','rollJiggleRate','flight'])]:
 for f in fields:checks.append(f'assert(ca[n].{owner}.{f}==cb[n].{owner}.{f});')
checks.append('for(int w=0;w<4;++w){assert(ca[n].airPresentation.wheelOffset[w]==cb[n].airPresentation.wheelOffset[w]);assert(ca[n].airPresentation.wheelRate[w]==cb[n].airPresentation.wheelRate[w]);}')
test=test.replace('CHECKS','\n'.join(checks))
with TemporaryDirectory() as folder:
 cpp=Path(folder)/'landing.cpp';cpp.write_text(prefix+functions+test)
 for flags in [['-O2'],['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer']]:
  exe=Path(folder)/'landing'
  subprocess.run(['g++','-std=c++17',*flags,'-I',str(root),str(cpp),str(root/'drivables/LandingRuntime.cpp'),str(root/'drivables/ChassisAttitude.cpp'),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)
