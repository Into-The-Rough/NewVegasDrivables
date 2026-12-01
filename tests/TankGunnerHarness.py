"""Exercise the production cannon update with crew and weapon boundaries stubbed."""
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/TankTurret.cpp').read_text()
start = source.index('\tbool Update(')
end = source.index('\n\tvoid BeginPlayer()', start)
update = source[start:end]
preamble = r'''
#include <cassert>
#include <cstdio>
struct TESObjectREFR {};
struct PlayerCharacter {};
struct Config {unsigned weaponLow=1,weaponTier=0,flamerLow=0,missileLow=1;bool requireCompanionGunner=false;char sndTurretReload[1]={};};
namespace DrivingWeapons {struct Input {bool aiDriving=false;float dt=.016f;unsigned vehicleID=10,mountPhase=0;};}
namespace RideControls {enum class Action{Fire,Payload};bool fire=true,payload=false;bool Held(Action a){return a==Action::Fire?fire:payload;}}
namespace ConfigMenu {bool IsOpen(){return false;}}
namespace MissileCamera {bool Active(){return false;}}
namespace RaceWeapons {bool Blocked(PlayerCharacter*){return false;}}
namespace TankFlamer {unsigned calls=0;bool Update(TESObjectREFR*&,PlayerCharacter*&,const Config&,float,bool,bool armed){assert(armed);++calls;return true;}}
bool ConsoleIsOpen(){return false;}bool DriveByArmed(PlayerCharacter*){return false;}
struct Persistent {unsigned tier=0;} persistent;
Persistent& Persist(unsigned,const Config&){return persistent;}
float s_reload=0,s_missileTimer=0,s_reloadCue=0;bool s_barrelValid=true,s_gunnerDenied=false,s_payloadPrev=false;
unsigned shots=0,salvos=0,messages=0,crewQueries=0;bool crew=false;
bool HasCompanionGunner(unsigned id){assert(id==10);++crewQueries;return crew;}
void CornerMessage(const char*){++messages;}
void PlayAttachedVehicleSound(const char*,float){}
bool Fire(TESObjectREFR*&,PlayerCharacter*&,const Config&,float&){++shots;return true;}
bool Salvo(TESObjectREFR*&,PlayerCharacter*&,const Config&){++salvos;return true;}
'''
tests = r'''
int main(){
 TESObjectREFR vehicle,*v=&vehicle;PlayerCharacter player,*p=&player;Config c;DrivingWeapons::Input input;float recoil=0;
 assert(Update(v,p,c,input,recoil)&&shots==1&&crewQueries==0);
 c.requireCompanionGunner=true;RideControls::payload=true;
 assert(Update(v,p,c,input,recoil)&&shots==1&&messages==1&&salvos==1);
 for(int i=0;i<20;++i)Update(v,p,c,input,recoil);
 assert(shots==1&&messages==1);
 RideControls::fire=false;Update(v,p,c,input,recoil);RideControls::fire=true;
 Update(v,p,c,input,recoil);assert(messages==2&&shots==1);
 c.flamerLow=1;Update(v,p,c,input,recoil);assert(TankFlamer::calls==1&&shots==1);
 crew=true;Update(v,p,c,input,recoil);assert(shots==2&&TankFlamer::calls==2);
 crew=false;Update(v,p,c,input,recoil);assert(shots==2&&messages==3&&TankFlamer::calls==3);
 c.requireCompanionGunner=false;unsigned queries=crewQueries;
 Update(v,p,c,input,recoil);assert(shots==3&&crewQueries==queries);
 input.mountPhase=1;c.flamerLow=0;Update(v,p,c,input,recoil);assert(shots==3);
 puts("tank gunner: off/on, live toggle, loss, held-trigger feedback and independent Q weapons passed");
}
'''
work = ROOT / 'build/tank-gunner'
work.mkdir(parents=True, exist_ok=True)
cpp = work / 'gate.cpp'
cpp.write_text(preamble + update + tests)
exe = work / 'gate'
subprocess.run(['g++', '-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror', str(cpp), '-o', str(exe)], check=True)
subprocess.run([str(exe)], check=True)
