"""Run the wingsuit deployment and contact paths with native calls stubbed."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/WingsuitRuntime.cpp').read_text()
begin = source[source.index('static void BeginFlight('):source.index('void CaptureInput(')]
contact = source[source.index('hkVector4 measured ='):source.index('float heightAGL = ProbeHeightAGL(pc);')]
units = source[source.index('constexpr float kHavokUnitsPerMS'):].splitlines()[0]
fixture = r'''
#include <cassert>
#include "dynamics/WingsuitDynamics.h"
using namespace Drivables;
using UInt32 = unsigned;
using UInt8 = unsigned char;
struct NiVector3 {float x,y,z;};
using hkVector4 = NiVector3;
struct bhkCharacterController {
	struct {unsigned supportedState;} surfaceInfo;
	hkVector4 velocity;
	float startingHeight, fallTimeElapsed;
} controller, replacement, *current;
struct PlayerCharacter;
unsigned world, resets, writes, pushes, hits;
float damage;
bool replace, wall, reload;
struct Process {
	void PushActorAway(PlayerCharacter*,float,float,float,float) { ++pushes; }
} process;
struct PlayerCharacter {
	NiVector3 position, rotation;
	Process* baseProcess = &process;
	static PlayerCharacter* GetSingleton();
	bool GetDead() {return false;}
	bool IsThirdPerson() {return false;}
	float AdjustPushForce(float f) {return f;}
	void DamageHealthAndFatigue(float d, int, void*) { ++hits; damage=d; }
} player;
PlayerCharacter* PlayerCharacter::GetSingleton() {return &player;}
UInt32 SpawnedActorWorld() {return world;}
bool SaveLoadWindowOpen() {return false;}
UInt8* GetCharCtrl(PlayerCharacter*) {return (UInt8*)current;}
void ResetFallTime(PlayerCharacter* pc, UInt8* raw) {
	auto* cc=(bhkCharacterController*)raw;
	assert(cc==current);
	cc->startingHeight=pc->position.z;
	cc->fallTimeElapsed=0;
	++resets;
}
void SetWalkerVelocity(PlayerCharacter*,float x,float y,float z) {
	current->velocity={x,y,z};
	++writes;
}
void ClearChuteFall(const char*) {if(replace) current=&replacement;}
namespace ParachuteHUD {void Hide() {}}
struct {void Reset() {}} s_hudCache;
NiVector3 s_launchPosition;
WingsuitDynamics::State s_state;
WingsuitDynamics::Params s_params;
WingsuitDynamics::DeployInput s_deploy;
struct {bool captured=true;} s_controls;
float s_fpLookYaw,s_lastMeasuredSpeed;
bool s_lastYawValid;
hkVector4 ChuteVelocity(bhkCharacterController* cc) {return cc->velocity;}
void PinWingsuitCamera() {}
void SetGlideAnimOverride(bool on,bool) {assert(on && writes && resets);}
void SpliceWings(PlayerCharacter*) {}
void ApplyBodyAttitude(PlayerCharacter*) {}
void PlayOneShotVol(const char*,float,void*) {}
void Log(const char*,...) {}
unsigned warnings;
void CornerMessage(const char*) {++warnings;}
bool WallAhead(PlayerCharacter*,float,float) {return wall;}
void Release(const char*,bool) {s_state={}; if(reload) ++world;}
''' + units + begin + r'''
void Contact(bool unsupported) {
	auto* pc=&player;
	auto* bcc=current;
	auto* cc=(UInt8*)bcc;
	bool jumpHeld=false;
	float dt=1.0f/60;
''' + contact + r'''
}
void Fly(float sink) {
	current=&controller;
	warnings=resets=writes=pushes=hits=0;
	damage=0;
	controller={};
	controller.velocity.z=-sink*kHavokUnitsPerMS;
	controller.fallTimeElapsed=4;
	controller.startingHeight=150*70;
	player.position={500,400,105};
	BeginFlight(&player,&controller);
}
int main() {
	replace=true;
	Fly(54);
	assert(!writes && !resets && !s_state.active);
	replace=false;
	Fly(54);
	assert(writes==1 && resets==1 && s_state.active);
	assert(controller.startingHeight==105 && controller.fallTimeElapsed==0);
	assert(controller.velocity.y>0 && std::fabs(controller.velocity.z/kHavokUnitsPerMS+54)<0.001f);
	Contact(false);
	assert(!s_state.active && pushes==1 && hits==1 && damage>130);
	Fly(4);
	Contact(false);
	assert(!pushes && !hits && !s_state.active);
	Fly(4);
	s_state.vy=s_params.safeLandSpeed+0.05f;
	Contact(false);
	assert(!pushes && hits==1 && damage>0 && damage<1 && !warnings);
	Fly(4);
	s_state.vy=50;
	s_state.vz=-15;
	for(int i=0;i<15 && s_state.active;++i) {
		Contact(true);
		s_state.vy=18;
		s_state.vz=-2;
	}
	assert(!s_state.active && hits==1 && pushes==1);
	assert(std::fabs(damage-WingsuitDynamics::LandingDamage(s_params,50,15,false))<0.001f);
	Fly(4);
	wall=true;
	controller.velocity={};
	s_state.flightTime=1;
	s_lastMeasuredSpeed=26;
	Contact(true);
	assert(!s_state.active && hits==1 && damage>12);
	Fly(54);
	reload=true;
	Contact(false);
	assert(!hits && !pushes);
}
'''
with tempfile.TemporaryDirectory() as tmp:
    cpp = Path(tmp) / 'contact.cpp'
    cpp.write_text(fixture)
    exe = cpp.with_suffix('')
    subprocess.run(['g++', '-std=c++17', '-O1', '-I', str(root), '-fsanitize=address,undefined',
                    '-no-pie', str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print("PASS first-frame launch, controller replacement, landing, stall, wall and reload")
