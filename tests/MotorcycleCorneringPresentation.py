"""Exercise the production Havok visual rotation, including the cornering input."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'Drivables.cpp').read_text()
source = source.replace('s_cur->springs.fWheelSupport', 's_fWheelSupport')
render = (root / 'drivables/ChassisPresentation.cpp').read_text()
start = render.index('\t\tconst float* R =')
end = render.index('\n\t\tfloat* q =', start)
rotation = render[start:end]
# bind explicit presentation inputs to this fixture's existing scenarios
for current, original in {'bodyRoot':'s_hkRoot','config':'s_cfg','state.':'s_cur->', 'motion.speed':'s_speed','motion.worldX':'s_fvWX','motion.worldY':'s_fvWY','motion.heading':'s_heading','motion.yawRate':'s_fSpeedAlpha','rider.passive':'s_cur->passiveMotion','rider.flight':'s_cur->flightAuthority','rider.rollover':'s_rollover','rider.physicalRollover':'s_hkRollover.active','rider.bicycleLean':'s_bicycleLean','rider.supportSeen':'s_cur->flight.supportEverSeen','rider.supportGap':'s_cur->flight.supportGap'}.items():
    rotation=rotation.replace(current,original)
rotation=rotation.replace('rider.', 's_cur->')
start = source.index('\t\tif (s_cfg.motorcycle && !s_cfg.hoverBike && HkActive()')
update = source[start:source.index('\n\t\t//space wheelie nose-up', start)]

stub = r'''
#include <cmath>
#include <cstring>
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include "dynamics/DynamicsCore.h"
#include "drivables/RideControlsPolicy.h"
#include "dynamics/MotorcyclePitch.h"
#include "dynamics/HoverBikeDodge.h"
#include "dynamics/HopperFeel.h"
#include "dynamics/BalloonSwing.h"
#include <algorithm>
#include <cstdint>
#define __cdecl
using UInt8=unsigned char;
struct NiVector3 {float x=0,y=0,z=0;};
struct NiAVObject {struct {struct {float cr[3][3];} rotate;} m_transformWorld;};
struct Config {
 bool motorcycle=true,hoverBike=false,deckPropulsion=false,balanceSteering=false,rotorcraftPresentation=false,fixedWing=false,vtol=false,hopper=false;
 float hoverPitchScale=1,hoverBankScale=1,hoverBankCap=25,hoverWobble=0;struct{float swingPivot=0;}balloonParams;
 bool actionWheelie=true,hoverRigidFlight=false;unsigned keyAction=1,keyBoost=2,keyBack=3;
 float idleRock=0,speedWobble=0,topSpeed=5000,hoverHeight=0,wheelieMax=.7f,dynamicsRearDistance=50,dynamicsFrontDistance=71,mass=300,dynamicsCGHeight=42,wheelieRiderPull=.9f,stoppieRiderPush=.72f,wheelieYank=.9f;
}s_cfg;
float EffectiveDynamicsFrontDistance(const Config& c){return c.dynamicsFrontDistance;}
float EffectiveDynamicsRearDistance(const Config& c){return c.dynamicsRearDistance;}
struct Session {
 MotorcyclePitch::State motorcyclePitch;
 HoverBikeDodge::State hoverDodge;
 bool passiveMotion=false,flightAuthority=false;
 float deckFlipTime=0,deckManualTime=0,wheelieTime=0,leanRockPhase=0;
 float hoverLeanPrevV=0,hoverLeanPitch=0,hoverLeanRoll=0,hoverWobblePhase=0,station=0,whipYaw=0,whipRoll=0,spinYaw=0,grindSink=0;
 const HopperFeel::State* hopper=nullptr;
 struct {bool supportEverSeen=false;float supportGap=0;}flight;
}session,*s_cur=&session;
bool s_rollover=false;
struct {bool active=false;}s_hkRollover;
float s_bicycleLean=0,s_speed=0,s_fvWX=0,s_fvWY=0,s_heading=0,s_fSpeedAlpha=0;
bool activeBody=true,s_aiDriving=false,s_airborne=false,s_dbDrawn=false,actionHeld=true,boostHeld=false,backHeld=false;
unsigned s_mountPhase=0,s_vehRefID=1;
float s_fWheelSupport[4]={1,1,1,1};
struct {float forward=10;struct{float forceLong=0,wheelOmega=0;}patch[4];}s_dynamics;
struct {float brake=0,reverse=0,handbrake=0,throttle=0,steer=0;}s_actions;
bool HkActive(){return activeBody;}
bool KeyHeld(unsigned key){return key==1?actionHeld:key==2?boostHeld:backHeld;}
namespace RideControls {
 using Drivables::RideControls::Action;
 bool Held(Action action){
  switch(action){
  case Action::Jump:return KeyHeld(s_cfg.keyAction);
  case Action::Boost:return KeyHeld(s_cfg.keyBoost);
  case Action::MoveBack:return KeyHeld(s_cfg.keyBack);
  default:assert(false);return false;
  }
 }
}
template<class...T>void Log(const char*,T...){}
struct TESObjectREFR {unsigned refID=1;};
constexpr std::uintptr_t kAddr_GetObjectByName=0;
bool IsBalloon(const Config&){return false;}
namespace Balloon{bool Pose(unsigned,float,BalloonSwing::Pose&){return false;}}
bool IsHangGlider(const Config&){return false;}
namespace HangGlider{bool Pose(unsigned,float&,float&){return false;}}
NiVector3 HangingShift(const float*,const BalloonSwing::Pose&,float,float){return {};}
namespace HordePickups{bool BoostFor(unsigned){return false;}}
namespace HoverBikeHandling{template<class A,class B>float Bank(A,B){return 0;}}
unsigned stoppieSounds=0,wheelieSounds=0,rearLandSounds=0;
void PlayAttachedVehicleSound(const char* path,float gain){
 if(strcmp(path,"Data\\Sound\\fx\\drivables\\motorcycle\\wheelie_land.wav")==0){assert(gain==1||gain==.8f);if(gain==1)++wheelieSounds;else ++rearLandSounds;return;}
 assert(strcmp(path,"Data\\Sound\\fx\\drivables\\motorcycle\\stoppie.wav")==0);
 assert(gain>=.917f && gain<=1);
 ++stoppieSounds;
}
'''
config = (root/'drivables/Config.h').read_text()
a = config.index('\tinline bool UsesHoverBikeThrusters(')
stub += config[a:config.index('\n\t}',a)+3] + '\n'
start = source.index('\t\tfloat throttle = s_actions.throttle - s_actions.reverse;')
controls = source[start:source.index('\n\t\tbool boostKey =', start)]
stub += 'void Controls(float& drive,float& brake,float& turn){\n'+controls+'\n drive=throttle;brake=serviceBrake;turn=steer;\n}\n'
contact_start = source.index('\t\t\t\tbool wheelieTouchdown = PoseMotorcycleContacts(')
contact_cue = source[contact_start:source.index('\n\t\t\t\tWheelClearance::Correct(', contact_start)]
stub += 'bool contactNow=false; bool PoseMotorcycleContacts(int,int,int,int){return contactNow;}\n'
stub += 'void PublishContact(){int veh=0,pc=0,fi=0,wheelVisual=0;\n'+contact_cue+'\n}\n'
stub += 'void Advance(float dt){\n'+update+'\n}\n' + r'''
NiVector3 lastShift;
void Present(const float* bodyRotation,const float* rootRotation,bool same,float* result){
 NiAVObject body,reference;
 memcpy(body.m_transformWorld.rotate.cr,bodyRotation,36);
 memcpy(reference.m_transformWorld.rotate.cr,rootRotation,36);
 NiAVObject* s_hkRoot=&body;
 TESObjectREFR vehicle;TESObjectREFR* veh=&vehicle;
 UInt8* root=(UInt8*)(same?&body:&reference);
 alignas(16) UInt8 node[96]={};
'''
stub += rotation + r'''
 memcpy(result,out,36);lastShift=stuntShift;
}
void Multiply(const float* a,const float* b,float* out){
 for(int r=0;r<3;r++)for(int c=0;c<3;c++){
  out[r*3+c]=0;for(int k=0;k<3;k++)out[r*3+c]+=a[r*3+k]*b[k*3+c];
 }
}
void Near(const float* a,const float* b){for(int i=0;i<9;i++)assert(fabsf(a[i]-b[i])<.00001f);}
int main(){
 const float identity[]={1,0,0,0,1,0,0,0,1};

 {
  session={};session.motorcyclePitch.angle=.5f;session.motorcyclePitch.balance=.5f;
  float drive,brake,turn,out[9];s_actions.steer=0;
  Controls(drive,brake,turn);assert(turn>0 && turn<.3f);
  Present(identity,identity,true,out);
  assert(fabsf(atan2f(out[7],out[4])-MotorcyclePitch::BalanceRoll(session.motorcyclePitch))<.00001f);
  s_actions.steer=-turn;Controls(drive,brake,turn);assert(fabsf(turn)<.00001f);
  session.motorcyclePitch.balanceSpeed=1;session.motorcyclePitch.balance=1;
  Present(identity,identity,true,out);
  assert(fabsf(atan2f(out[7],out[4])-.5759587f)<.00001f);
  s_actions.steer=0;Controls(drive,brake,turn);assert(turn==1);
  session.motorcyclePitch.balance=-1;Controls(drive,brake,turn);assert(turn==-1);
  session.motorcyclePitch.balance=.5f;session.motorcyclePitch.balanceSpeed=0;
  for(int gate=0;gate<12;++gate){
   s_actions.steer=.2f;
   switch(gate){
    case 0:s_cfg.motorcycle=false;break;case 1:s_cfg.hoverBike=true;break;
    case 2:s_cfg.actionWheelie=false;break;case 3:activeBody=false;break;
    case 4:s_aiDriving=true;break;case 5:session.passiveMotion=true;break;
    case 6:s_mountPhase=1;break;case 7:s_airborne=true;break;
    case 8:s_rollover=true;break;case 9:s_hkRollover.active=true;break;
    case 10:session.flightAuthority=true;break;case 11:s_fWheelSupport[2]=0;break;
   }
   Controls(drive,brake,turn);assert(turn==s_actions.steer);
   s_cfg.motorcycle=s_cfg.actionWheelie=activeBody=true;s_cfg.hoverBike=false;
   s_aiDriving=session.passiveMotion=s_airborne=s_rollover=s_hkRollover.active=session.flightAuthority=false;
   s_mountPhase=0;s_fWheelSupport[2]=1;
  }
  s_dbDrawn=true;Controls(drive,brake,turn);assert(turn==s_actions.steer);s_dbDrawn=false;
  session={};s_actions={};
  puts("PASS wheelie handling bias, opposite correction, matching visible roll and 13 refusal gates");
 }
 contactNow=false;PublishContact();assert(wheelieSounds==0);
 contactNow=true;PublishContact();assert(wheelieSounds==1);
 contactNow=false;PublishContact();assert(wheelieSounds==1);
 contactNow=true;s_aiDriving=true;PublishContact();s_aiDriving=false;
 session.passiveMotion=true;PublishContact();session.passiveMotion=false;
 s_cfg.hoverBike=true;PublishContact();s_cfg.hoverBike=false;
 assert(wheelieSounds==1);contactNow=false;
 puts("PASS visual contact result immediately dispatches touchdown sound, with ownership gates");
 unsigned cases=0;
 for(float yaw:{0.f,.7f,2.f})for(float pitch:{-.2f,0.f,.2f})
 for(float physicalRoll:{-.1f,0.f,.1f})for(float lean:{-.65f,-.3f,0.f,.3f,.65f}){
  float z[]={cosf(yaw),-sinf(yaw),0,sinf(yaw),cosf(yaw),0,0,0,1};
  float y[]={cosf(pitch),0,sinf(pitch),0,1,0,-sinf(pitch),0,cosf(pitch)};
  float x[]={1,0,0,0,cosf(physicalRoll),-sinf(physicalRoll),0,sinf(physicalRoll),cosf(physicalRoll)};
  float bank[]={1,0,0,0,cosf(lean),-sinf(lean),0,sinf(lean),cosf(lean)};
  float zy[9],body[9],out[9],again[9];Multiply(z,y,zy);Multiply(zy,x,body);
  s_bicycleLean=lean;Present(body,identity,true,out);Near(out,bank);
  Present(body,identity,true,again);Near(again,out);
  float world[9],expected[9];Multiply(body,out,world);Multiply(body,bank,expected);Near(world,expected);
  //frame, grips and rider inherit the same bank in world space
  assert(fabsf(out[7]-sinf(lean))<.00001f);
  float bridge[]={0,1,0,-1,0,0,0,0,1},bridged[9];Multiply(body,bridge,bridged);
  Multiply(bridged,bank,expected);Present(body,identity,false,out);Near(out,expected);
  cases++;
 }
 for(int gate=0;gate<7;gate++){
  s_cfg={};session={};s_rollover=false;s_hkRollover.active=false;s_bicycleLean=.5f;
  if(gate==0)s_cfg.motorcycle=false;
  if(gate==1)s_cfg.hoverBike=true;
  if(gate==2)session.passiveMotion=true;
  if(gate==3)session.flightAuthority=true;
  if(gate==4)s_rollover=true;
  if(gate==5)s_hkRollover.active=true;
  if(gate==6)s_bicycleLean=NAN;
  float out[9];Present(identity,identity,true,out);Near(out,identity);
 }
 s_cfg={};session={};s_rollover=false;s_hkRollover.active=false;
 s_cfg.motorcycle=false;s_cfg.deckPropulsion=s_cfg.balanceSteering=true;
 {
  float deck[9];
  for(float lean:{-.7f,-.1f,0.f,.1f,.7f}){
   s_bicycleLean=lean;Present(identity,identity,true,deck);
   float bank=atan2f(deck[7],deck[4]);
   assert(fabsf(bank-std::clamp(lean*.25f,-.08f,.08f))<.00001f);
   assert(fabsf(deck[7]*6.26f)<.51f);
  }
  session.passiveMotion=true;Present(identity,identity,true,deck);Near(deck,identity);
  session.passiveMotion=false;s_cfg.balanceSteering=false;Present(identity,identity,true,deck);Near(deck,identity);
  s_cfg.balanceSteering=true;s_bicycleLean=NAN;Present(identity,identity,true,deck);Near(deck,identity);
  puts("PASS deck and wheel bank into the carve, limit tread displacement, and clear when the rider leaves");
 }
 s_cfg={};s_bicycleLean=0;
 DrivingDynamics::Parameters p;p.motorcycle=true;DrivingDynamics::State state;
 auto preset=DrivingDynamics::ResolveMotorcycleControlPreset(DrivingDynamics::kHandlingBalanced,true);
 state.contactAccelerationLat=9.81f*.5f;
 for(int i=0;i<600;i++)DrivingDynamics::AdvanceMotorcycleLean(state,p,true,preset,1/120.f);
 s_bicycleLean=state.leanAngle;float out[9];Present(identity,identity,true,out);
 assert(out[7]<-.44f && out[7]>-.46f);
 state.contactAccelerationLat=0;
 for(int i=0;i<600;i++)DrivingDynamics::AdvanceMotorcycleLean(state,p,true,preset,1/120.f);
 s_bicycleLean=state.leanAngle;Present(identity,identity,true,out);Near(out,identity);
 for(float lift:{.1f,.5f,1.f})for(float bank:{-.65f,0.f,.65f}){
  session.motorcyclePitch.angle=lift*.5f;s_bicycleLean=bank;
  Present(identity,identity,true,out);
  float rear=-s_cfg.dynamicsRearDistance;
  assert(fabsf(out[0]*rear+lastShift.x-rear)<.00001f);
  assert(fabsf(out[3]*rear+lastShift.y)<.00001f);
  assert(fabsf(out[6]*rear+lastShift.z)<.00001f);
  assert(out[6]>0);
  assert(fabsf(atan2f(out[7],out[8]))<=fabsf(bank)+.00001f);
 }
 for(int gate=0;gate<17;gate++){
  session={};s_cfg={};s_rollover=s_hkRollover.active=false;
  activeBody=true;s_aiDriving=s_airborne=s_dbDrawn=boostHeld=false;actionHeld=true;
  s_mountPhase=0;s_fWheelSupport[0]=s_fWheelSupport[2]=1;s_dynamics.forward=10;s_actions={};
  s_actions.throttle=1;s_dynamics.patch[2].forceLong=.65f*300*9.81f;s_dynamics.patch[0].forceLong=0;
  if(gate==0)s_cfg.motorcycle=false;
  if(gate==1)s_cfg.hoverBike=true;
  if(gate==2)s_cfg.actionWheelie=false;
  if(gate==3)activeBody=false;
  if(gate==4)s_aiDriving=true;
  if(gate==5)session.passiveMotion=true;
  if(gate==6)s_mountPhase=1;
  if(gate==7)s_rollover=true;
  if(gate==8)s_hkRollover.active=true;
  if(gate==9)session.flightAuthority=true;
  if(gate==10)s_airborne=true;
  if(gate==11)s_fWheelSupport[2]=0;
  if(gate==12)s_dynamics.forward=-10;
  if(gate==13)s_actions.brake=1;
  if(gate==14)s_actions.handbrake=1;
  if(gate==15)s_actions.reverse=1;
  if(gate==16)s_dbDrawn=true;
  for(int i=0;i<10;i++)Advance(.1f);
  assert(session.motorcyclePitch.angle==0 && !session.motorcyclePitch.raised);
 }
 s_dbDrawn=false;s_actions.throttle=0;s_dynamics.patch[2].forceLong=0;
 for(int i=0;i<10;i++)Advance(.1f);
 assert(session.motorcyclePitch.angle==0 && session.motorcyclePitch.leanBack>.99f);
 s_actions.throttle=1;s_dynamics.patch[2].forceLong=.65f*300*9.81f;
 for(int i=0;i<10;i++)Advance(.1f);
 assert(session.motorcyclePitch.raised && session.motorcyclePitch.angle>.3f);
 float previous=session.motorcyclePitch.angle;s_actions.brake=1;s_actions.throttle=0;s_dynamics.patch[2].forceLong=0;
 for(int i=0;i<6;i++)Advance(.05f);
 assert(session.motorcyclePitch.angle<previous);
 for(int i=0;i<40;i++)Advance(.05f);
 assert(session.motorcyclePitch.angle==0 && !session.motorcyclePitch.raised);

 session={};s_actions={};s_bicycleLean=0;
 for(float lift:{.1f,.5f,1.f})for(float bank:{-.65f,0.f,.65f}){
  session.motorcyclePitch.angle=-lift*.4f;s_bicycleLean=bank;
  Present(identity,identity,true,out);
  float front=s_cfg.dynamicsFrontDistance;
  assert(fabsf(out[0]*front+lastShift.x-front)<.00001f);
  assert(fabsf(out[3]*front+lastShift.y)<.00001f);
  //the front contact stays put in plan and settles by the fork dive
  assert(fabsf(out[6]*front+lastShift.z+MotorcyclePitch::ForkDive(session.motorcyclePitch))<.00001f);
  assert(out[6]<0 && lastShift.z>0);
  assert(fabsf(atan2f(out[7],out[8]))<=fabsf(bank)+.00001f);
 }
 for(int gate=0;gate<18;gate++){
  session={};s_cfg={};s_rollover=s_hkRollover.active=false;
  activeBody=true;s_aiDriving=s_airborne=s_dbDrawn=boostHeld=actionHeld=false;
  s_mountPhase=0;s_fWheelSupport[0]=s_fWheelSupport[2]=1;s_dynamics.forward=20;s_actions={};
  s_dynamics.patch[0].forceLong=-300*9.81f;s_dynamics.patch[2].forceLong=0;
  if(gate==0)s_cfg.motorcycle=false;
  if(gate==1)s_cfg.hoverBike=true;
  if(gate==2)activeBody=false;
  if(gate==3)s_aiDriving=true;
  if(gate==4)session.passiveMotion=true;
  if(gate==5)s_mountPhase=1;
  if(gate==6)s_rollover=true;
  if(gate==7)s_hkRollover.active=true;
  if(gate==8)session.flightAuthority=true;
  if(gate==9)s_airborne=true;
  if(gate==10)s_fWheelSupport[0]=0;
  if(gate==11)s_dynamics.forward=-10;
  if(gate==12)s_dynamics.forward=5;
  if(gate==13)s_actions.throttle=1;
  if(gate==14)s_actions.handbrake=1;
  if(gate==15)s_dbDrawn=true;
  if(gate==16)boostHeld=true;
  if(gate==17)session.motorcyclePitch.angle=.5f;
  backHeld=true;s_actions.reverse=1;Advance(.05f);
  backHeld=false;s_actions.reverse=0;Advance(.05f);
  backHeld=true;s_actions.reverse=1;for(int i=0;i<20;i++)Advance(.05f);
  assert(!session.motorcyclePitch.stoppie && !session.motorcyclePitch.gestureArmed && session.motorcyclePitch.angle>=0);
 }
 assert(stoppieSounds==0);
 session={};s_cfg={};s_actions={};backHeld=false;actionHeld=false;
 s_fWheelSupport[0]=s_fWheelSupport[2]=1;s_dynamics.forward=20;
 s_dynamics.patch[0].forceLong=-300*9.81f;s_dynamics.patch[2].forceLong=0;
 backHeld=true;s_actions.reverse=1;Advance(.05f);
 assert(session.motorcyclePitch.angle==0 && stoppieSounds==0);
 backHeld=false;s_actions.reverse=0;Advance(.05f);
 backHeld=true;s_actions.reverse=1;Advance(.05f);
 assert(session.motorcyclePitch.gestureArmed && stoppieSounds==0);
 for(int i=0;i<30;i++)Advance(.05f);
 assert(session.motorcyclePitch.stoppie && stoppieSounds==1);
 assert(session.motorcyclePitch.angle<=-MotorcyclePitch::kStoppieCap*.8f);
 s_actions.steer=1;float drive,brake,turn;Controls(drive,brake,turn);
 assert(drive==0 && brake==1 && fabsf(turn-.5f)<.00001f);
 s_actions.handbrake=1;Controls(drive,brake,turn);
 assert(drive==-1 && brake==0 && turn==1);
 s_actions.handbrake=0;s_actions.reverse=0;backHeld=false;actionHeld=true;
 s_dynamics.patch[0].forceLong=0;
 Advance(.05f);assert(!session.motorcyclePitch.gestureArmed && session.motorcyclePitch.angle<0);
 for(int i=0;i<40;i++)Advance(.05f);
 assert(session.motorcyclePitch.angle==0 && !session.motorcyclePitch.stoppie);
 s_actions.throttle=1;s_dynamics.patch[2].forceLong=.65f*300*9.81f;
 for(int i=0;i<40;i++)Advance(.05f);
 assert(session.motorcyclePitch.raised);
 assert(stoppieSounds==1);
 unsigned landedBefore=wheelieSounds;actionHeld=false;
 for(int i=0;i<60;i++)Advance(.05f);
 assert(wheelieSounds==landedBefore);
 actionHeld=true;for(int i=0;i<30;i++)Advance(.05f);
 actionHeld=false;s_fWheelSupport[0]=0;
 for(int i=0;i<60;i++)Advance(.05f);
 assert(wheelieSounds==landedBefore);
 puts("PASS scalar animation completion no longer fires the wheelie cue");
 puts("PASS stoppie cue: exactly one on lift, none for ordinary braking, refusal gates, held frames, release or touchdown");
 puts("PASS stoppie front pivot, pitch sign, double-press integration, 18 refusal gates, brake-only hold, reduced steering, Alt preservation and wheelie exclusion");
 printf("PASS %u cornering poses, native matrix convention, both root modes, repeated publication, gates and solver-to-render direction/settling\n",cases);
}
'''

with tempfile.TemporaryDirectory() as work:
    source = Path(work) / 'cornering.cpp'
    binary = Path(work) / 'cornering'
    source.write_text(stub)
    subprocess.run(['g++', '-std=c++20', '-O1', '-g', '-fsanitize=address,undefined',
        '-fno-omit-frame-pointer', '-no-pie', '-I', str(root), str(source), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
