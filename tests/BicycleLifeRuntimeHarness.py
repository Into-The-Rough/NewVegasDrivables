"""Exercise the production life adapter with separate player and NPC banks."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/RiderAnim.cpp').read_text()
start = source.index('void UpdateBicycleLife(float dt, float throttle)')
end = source.index('if (s_aiDriving) return;', start) + len('if (s_aiDriving) return;')
adapter = source[start:end] + '\n}'
fixture = r'''
#define Step ProductionStep
#include "dynamics/BicycleLife.h"
#undef Step
#include <cassert>
#include <cstdio>
using UInt32=unsigned;
namespace BicycleLife {
 Input captured;State* owner=nullptr;unsigned calls=0;
 void Step(State& state,const Input& input){captured=input;owner=&state;++calls;ProductionStep(state,input);}
}
namespace CycleAnim {
 struct Rider {bool active=true,free=false;int kick=0;struct {bool pedal=true;float rpm=85;}clock;};
 Rider player;
 bool Active(){return player.active;}bool Active(const Rider& r){return r.active;}
 bool FreeBody(){return player.free;}bool FreeBody(const Rider& r){return r.free;}
 int KickSide(){return player.kick;}int KickSide(const Rider& r){return r.kick;}
 float Cadence(){return player.clock.pedal?player.clock.rpm:0;}
}
struct BicycleRider {BicycleLife::State life;CycleAnim::Rider* cyclePack=nullptr;float roll=0,dabWeight=0;};
struct PlayerCharacter {unsigned refID=20;static PlayerCharacter* GetSingleton();} player;
bool havePlayer=true;PlayerCharacter* PlayerCharacter::GetSingleton(){return havePlayer?&player:nullptr;}
namespace HorseGunPose {bool armed=false;bool OwnsRightArm(){return armed;}}
namespace Dynamite {unsigned busy=0;bool Busy(unsigned id){return id&&id==busy;}}
namespace RideControls {enum class Action {MoveRight,MoveLeft};unsigned reads=0;bool Held(Action a){++reads;return a==Action::MoveLeft;}}
struct Bank {
 struct {unsigned id=0;unsigned RefID(){return id;}}npc;
 struct {float rpm=70;}drivetrain;
 struct {float steer=.2f,brake=0,handbrake=0;}actions;
 struct {float wheelieTime=0;}cyclePresentation;
 struct {float fWheelSupport[4]={1,1,1,1};}springs;
 float crank=.4f,vertical=0;
};
Bank playerBank, s_aiSessions[16];Bank* s_cur=&playerBank;
#define s_aiNpc (s_cur->npc)
#define s_actions (s_cur->actions)
#define s_crankAng (s_cur->crank)
#define s_fVertVel (s_cur->vertical)
bool hkActive=true,s_rollover=false;bool HkActive(){return hkActive;}
unsigned s_mountPhase=0;float s_jumpGrace=0;struct {bool active=false;}s_hkRollover;
bool IsAiBank(Bank* p){for(auto& bank:s_aiSessions)if(&bank==p)return true;return false;}
bool s_aiDriving=false,s_boostActive=false,s_airborne=false;
struct {bool bicycle=true,motorcycle=false,deckPropulsion=false;}s_cfg;
struct {float forward=5;}s_dynamics;
BicycleRider s_player, ai[16];bool active[16]={};
bool AiRiderActive(unsigned bank){return bank<16&&active[bank];}BicycleRider& AiRider(unsigned bank){assert(bank<16);return ai[bank];}
bool CyclePackActive(const BicycleRider& r){return r.cyclePack?CycleAnim::Active(*r.cyclePack):CycleAnim::Active();}
''' + adapter + r'''
int main(){
 UpdateBicycleLife(1.f/60,1);
 assert(BicycleLife::owner==&s_player.life&&BicycleLife::captured.identity==20&&BicycleLife::captured.ownsPose);
 assert(RideControls::reads==2&&BicycleLife::captured.steer==-1);
 assert(BicycleLife::captured.roadContact&&BicycleLife::captured.brake==0&&BicycleLife::captured.vertical==0);
 float playerBreath=s_player.life.breath;
 CycleAnim::Rider pack;ai[3].cyclePack=&pack;ai[3].roll=.12f;active[3]=true;
 s_aiDriving=true;s_cur=&s_aiSessions[3];s_cur->npc.id=123;s_cur->actions.steer=.7f;
 s_cur->actions.brake=.2f;s_cur->actions.handbrake=.8f;s_cur->vertical=.75f;
 HorseGunPose::armed=true;RideControls::reads=0;
 UpdateBicycleLife(1.f/60,.4f);
 assert(BicycleLife::owner==&ai[3].life&&BicycleLife::captured.identity==123&&BicycleLife::captured.ownsPose);
 assert(BicycleLife::captured.steer==.7f&&BicycleLife::captured.throttle==.4f&&BicycleLife::captured.cadence==85);
 assert(BicycleLife::captured.brake==.8f&&BicycleLife::captured.vertical==.75f&&BicycleLife::captured.roadContact);
 assert(RideControls::reads==0&&s_player.life.breath==playerBreath&&ai[2].life.random==0);
 pack.clock.pedal=false;UpdateBicycleLife(1.f/60,0);assert(BicycleLife::captured.cadence==0);
 for(unsigned gate=0;gate<7;++gate){
  hkActive=gate!=0;s_mountPhase=gate==1;s_rollover=gate==2;s_hkRollover.active=gate==3;
  s_jumpGrace=gate==4?1:0;s_cur->cyclePresentation.wheelieTime=gate==5?1:0;
  s_cur->springs.fWheelSupport[2]=gate==6?0:1;
  UpdateBicycleLife(1.f/60,0);assert(!BicycleLife::captured.roadContact);
 }
 hkActive=true;s_mountPhase=0;s_rollover=s_hkRollover.active=false;s_jumpGrace=0;
 s_cur->cyclePresentation.wheelieTime=0;s_cur->springs.fWheelSupport[2]=1;
 for(int mode=0;mode<3;++mode){
  pack.free=mode==0;pack.kick=mode==1;Dynamite::busy=mode==2?123:0;
  UpdateBicycleLife(1.f/60,1);assert(!BicycleLife::captured.ownsPose&&ai[3].life.look==0&&ai[3].life.elbowL==0);
 }
 unsigned calls=BicycleLife::calls;
 active[3]=false;UpdateBicycleLife(.01f,1);assert(BicycleLife::calls==calls);
 active[3]=true;s_cur->npc.id=0;UpdateBicycleLife(.01f,1);assert(BicycleLife::calls==calls);
 s_cur=&playerBank;UpdateBicycleLife(.01f,1);assert(BicycleLife::calls==calls);
 s_aiDriving=false;UpdateBicycleLife(.01f,1);assert(!BicycleLife::captured.ownsPose);
 calls=BicycleLife::calls;s_cfg.motorcycle=true;UpdateBicycleLife(.01f,1);assert(BicycleLife::calls==calls);
 s_cfg.motorcycle=false;s_cfg.deckPropulsion=true;UpdateBicycleLife(.01f,1);assert(BicycleLife::calls==calls);
 puts("PASS player/NPC life inputs and isolation, inactive/ghost/bank guards, coasting and weapon/kick/foreign ownership");
}
'''
with tempfile.TemporaryDirectory(prefix='bicycle-life-runtime-') as directory:
    cpp, exe = Path(directory) / 'test.cpp', Path(directory) / 'test'
    cpp.write_text(fixture)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', '-no-pie',
                    '-I', str(root), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
