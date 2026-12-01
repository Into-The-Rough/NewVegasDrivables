from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/MotorcycleTumbleTrace.cpp').read_text()
physics = (root / 'drivables/HavokPhysics.cpp').read_text()
rollover = physics[physics.index('\tvoid UpdateHkRollover('):]
assert rollover.index('AdvancePhysicalRollover(') < rollover.index('MotorcycleTumbleTrace::Observe(') < rollover.index('if (event == HavokBody::kPhysicalRolloverBegan)')
stunts = (root / 'drivables/StuntDiagnostics.cpp').read_text()
assert 'MotorcycleTumbleTrace::Update(dt);' in stunts[stunts.index('\tvoid Update(float dt)'):]
fixture = r'''
#include "dynamics/MotorcycleTumbleCapture.h"
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>
struct Vector {float x=0,y=0,z=0;};
struct NiVector3 {float x=0,y=0,z=1;};
struct hkpRigidBody {
 struct {struct {struct {struct {float cr[3][4]={{1,0,0,0},{0,1,0,0},{0,0,1,0}};} rotation;} transform;} motionState;Vector angVelocity,linVelocity;} motion;
};
std::vector<std::string> lines;
void Log(const char* format,...) {char buffer[2048];va_list args;va_start(args,format);vsnprintf(buffer,sizeof(buffer),format,args);va_end(args);lines.emplace_back(buffer);}
namespace Drivables {
struct Session {bool passiveMotion=false;float motorcycleAirPitchInput=.7f,motorcycleAirPitchDelta=.04f;struct {float fWheelSupport[4]={1,1,1,1};} springs;};
Session s_playerSession,other;auto s_cur=&s_playerSession;
bool s_driving=true,s_aiDriving=false,s_mountPhase=false,s_airborne=false,s_impactBailoutPending=false,s_balanceBailoutPending=false,active=true,touch=false;
struct {bool motorcycle=true,bicycle=true,hoverBike=false;} s_cfg;
hkpRigidBody body;auto s_hkBody=&body;
uint32_t s_vehRefID=42,frame=1;
float s_fPitchApply=3,s_hkLastTouchAge=.2f,s_hkSuspN[4]={100,100,200,200};
struct {float upDot=1;} s_hkFrame;
struct {float tippedTime=.1f;bool active=false;} s_hkRollover;
struct {float forward=10;} s_dynamics;
struct {float throttle=.7f,brake=.1f,reverse=.2f;} s_actions;
struct HkBodyTouch {};
bool HkActive(){return active;}
uint32_t DrivablesFrame(){return frame;}
bool HkRecentBodyTouch(float age,HkBodyTouch&){assert(age==.05f);return touch;}
namespace SupportRide {
 bool engaged=true;NiVector3 normal;
 bool Engaged(){return engaged;}
 void QueryUp(NiVector3& out){out=normal;}
 float Up(float up){return up;}
}
}
'''
fixture += source[source.index('namespace Drivables::MotorcycleTumbleTrace'):]
fixture += r'''
void CaptureTests() {
 using namespace MotorcycleTumbleCapture;
 for(float hz:{30.f,60.f,144.f}) {
  Capture c;Sample s;s.vehicle=1;s.body=2;s.flags=kNearGround|kSupport;
  for(int i=0;i<int(hz*5);i++){s.frame=i;c.Offer(s);c.Advance(1/hz);}
  assert(!c.triggered && !c.ready && c.count==Capture::kHistory);
  for(unsigned i=1;i<c.count;i++)assert(c.At(i).time>c.At(i-1).time);
  s.roadPitch=-60;s.pitchRate=-90;s.flags=kAirborne|kClearAir;
  c.Offer(s);assert(c.triggered && c.reason==kForwardTip);
  assert(c.At(0).time<c.triggerTime && c.At(c.count-1).time==c.triggerTime);
  auto trigger=c.At(c.count-1);s.roadPitch=0;s.pitchRate=0;
  for(int i=0;i<int(hz*3);i++){s.frame++;c.Offer(s);c.Advance(1/hz);}
  assert(c.ready && c.count<=Capture::kCapacity && c.At(0).time<c.triggerTime);
  assert(trigger.roadPitch==-60 && trigger.pitchRate==-90);
  auto count=c.count;c.Offer(s);assert(c.count==count);
  c.Finish();assert(!c.ready && !c.triggered && c.count==0);
  s.flags=kRelease;c.Offer(s);assert(!c.triggered);
  for(int i=0;i<int(hz*6);i++){c.Advance(1/hz);c.Offer(s);}
  assert(c.triggered);
 }
 Capture c;Sample s;s.vehicle=5;s.body=6;s.frame=1;c.Offer(s);c.Offer(s);assert(c.count==1);
 s.flags=kRelease;c.Offer(s);assert(c.count==2 && c.triggered);
 for(unsigned i=0;i<1000;i++){s.flags^=kSupport;c.Offer(s);}
 assert(c.ready && c.count==Capture::kCapacity && c.At(0).frame==1);
 c.Finish();for(int i=0;i<6;i++)c.Advance(1);s.flags=0;c.Offer(s);c.Advance(.3f);s.frame=2;c.Offer(s);assert(c.count==1 && c.At(0).frame==2);
 s.flags=kRelease;c.Offer(s);assert(c.triggered);s.vehicle=7;c.Offer(s);assert(c.ready && c.vehicle==5);
 c.Finish();for(int i=0;i<6;i++)c.Advance(1);c.Offer(s);assert(c.vehicle==7 && c.triggered);c.Advance(.3f);assert(c.ready);
 Capture rewind;s.flags=0;s.frame=50;rewind.Offer(s);s.frame=1;rewind.Offer(s);assert(rewind.count==1 && rewind.At(0).frame==1);
 Capture balance;s.flags=kBalanceRelease;balance.Offer(s);assert(balance.reason==kRiderRelease);
 Capture silence;s.flags=0;silence.Offer(s);silence.Advance(1);assert(!silence.ready);
 auto clock=silence.clock;silence.Advance(std::numeric_limits<float>::quiet_NaN());assert(silence.clock==clock);
}
void AdapterTests() {
 using namespace Drivables;using namespace MotorcycleTumbleCapture;namespace Trace=MotorcycleTumbleTrace;
 auto observe=[](){Trace::Observe(1.f/60,true,false,0);};
 for(bool* blocked:{&s_aiDriving,&s_mountPhase,&s_playerSession.passiveMotion,&s_cfg.hoverBike}){
  *blocked=true;observe();assert(!Trace::s_capture.count);*blocked=false;
 }
 for(bool* required:{&s_driving,&s_cfg.motorcycle,&s_cfg.bicycle,&active}){
  *required=false;observe();assert(!Trace::s_capture.count);*required=true;
 }
 s_cur=&other;observe();assert(!Trace::s_capture.count);s_cur=&s_playerSession;
 s_hkBody=nullptr;observe();assert(!Trace::s_capture.count);s_hkBody=&body;
 for(int i=0;i<120;i++){frame++;observe();Trace::Update(1.f/60);}
 assert(lines.empty() && Trace::s_capture.count>0);
 float pitch=-1.1f;auto& r=body.motion.motionState.transform.rotation.cr;
 r[0][0]=std::cos(pitch);r[0][2]=std::sin(pitch);r[2][0]=-std::sin(pitch);r[2][2]=std::cos(pitch);
 body.motion.angVelocity.y=2;body.motion.linVelocity={1,2,-3};s_hkFrame.upDot=std::cos(pitch);s_airborne=true;SupportRide::engaged=false;
 Trace::Observe(1.f/60,true,true,0);assert(Trace::s_capture.triggered);
 auto sample=Trace::s_capture.At(Trace::s_capture.count-1);
 assert(sample.pitch<-60 && sample.pitchRate<-110 && sample.roadPitch==sample.pitch);
 assert(sample.flags==(kAirborne|kClearAir|kNearGround) && sample.linear[2]==-3 && sample.angular[1]==2);
 assert(sample.support[0]==1 && sample.spring[1]==200 && sample.airInput==.7f && sample.airDelta==.04f);
 assert(sample.throttle==.7f && sample.brake==.1f && sample.reverse==.2f && sample.dt==1.f/60);
 s_driving=false;s_hkBody=nullptr;
 for(int i=0;i<150;i++){
  auto before=lines.size();Trace::Update(1.f/60);assert(lines.size()-before<=6);
 }
 assert(!lines.empty() && lines.front().find("begin ref 0000002A")!=std::string::npos && lines.back().find(": end")!=std::string::npos);
 bool found=false;for(auto& line:lines)if(line.find("pitch -63.0")!=std::string::npos && line.find("flags 7")!=std::string::npos)found=true;assert(found);
 assert(!Trace::s_capture.triggered && !Trace::s_capture.ready);
}
int main(){CaptureTests();AdapterTests();puts("motorcycle tumble trace: bounded pre/post capture, contact loss, native pitch sign, lifetime, eligibility, cooldown and paced output passed");}
'''
with tempfile.TemporaryDirectory(prefix='moto-tumble-trace-') as folder:
    cpp = Path(folder) / 'test.cpp'
    cpp.write_text(fixture)
    for name, flags in [('release', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        binary = Path(folder) / name
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root), str(cpp), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
