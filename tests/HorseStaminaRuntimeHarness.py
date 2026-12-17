"""Preserve accepted stamina/HUD/audio while adding cosmetic exertion facts."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
before = subprocess.check_output(['git', 'show', 'e625d833:drivables/HorseStaminaRuntime.cpp'], cwd=root, text=True)
after = (root / 'drivables/HorseStaminaRuntime.cpp').read_text()
header = (root / 'drivables/HorseStaminaRuntime.h').read_text()


def body(source, signature):
    start = source.index(signature)
    brace = source.index('{', start)
    depth, end = 1, brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


fixture = r'''
#include "drivables/HorseStamina.h"
#include "drivables/HorseExperiencePolicy.h"
#include "drivables/LivingMount.h"
#include "drivables/HorseSweatEffort.h"
#include "drivables/MountSwimPolicy.h"
#include "drivables/MountNoun.h"
namespace MountNoun=Drivables::MountNoun;
#include <cstdint>
#include <map>
#include <string>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <limits>
using UInt32=uint32_t;using UInt8=uint8_t;
namespace Drivables{struct Config{
 char mountNoun[24]="horse";
 bool mountStamina=true,horseGaitLadder=true,horseRecoverySounds=true;
 bool mountSwimSprint=false;
 float mountSwimSpeed=120,mountSwimSprintMult=1.5f,mountSwimStaminaDrain=.03f;
 float mountStaminaDrainLow=.03f,mountStaminaDrainHigh=.08f,mountStaminaRegenIdle=.06f,mountStaminaRegenMoving=.03f,mountStaminaRegenDelay=1.5f,mountStaminaResume=.25f;
 float mountRunAnimSpeed=200,mountRunThreshold=140,topSpeed=700,animSpeedBase=90;
 float mountCanterAnimSpeed=330,mountGallopAnimSpeed=500,mountCanterThreshold=260,mountGallopThreshold=430,mountSprintThreshold=620;
};}
using Drivables::Config;
namespace MountSwimPolicy=Drivables::MountSwimPolicy;
struct NiVector3{float x=0,y=0,z=0;};
struct Cell{bool interior=false;void*worldSpace=nullptr;bool IsInterior(){return interior;}};
struct TESForm{UInt32 refID=0;bool actor=true;bool IsActor(){return actor;}};
struct Actor:TESForm{
 bool present=true,dead=false,deleted=false,disabled=false,scene=true,combat=false,inWater=false,isSwimming=false;
 NiVector3 position;Cell*parentCell=nullptr;
 bool GetDead(){return dead;}bool IsDeleted(){return deleted;}bool GetDisabled(){return disabled;}
 void*GetRefNiNode(){return scene?this:nullptr;}bool IsInCombat(bool){return combat;}
};
struct PlayerCharacter:Actor{bool pcInCombat=false;static PlayerCharacter*GetSingleton();};
static PlayerCharacter player;static bool playerPresent=true;static Actor horses[4];static Cell cells[3];
PlayerCharacter*PlayerCharacter::GetSingleton(){return playerPresent?&player:nullptr;}
static UInt32 ticks=0,petting=0,busy=0,crap=0;
static UInt32 GetTickCount(){return ticks;}
static TESForm*LookupForm(UInt32 id){for(auto&h:horses)if(h.refID==id&&h.present)return &h;return nullptr;}
static bool HorsePettingActive(UInt32 id){return id==petting;}
static bool VehicleBusy(UInt32 id){return id==busy;}
namespace HorseCrap{bool Busy(UInt32 id){return id==crap;}}
namespace HorseOwnership{HorseExperiencePolicy::State Experience(UInt32 id){return HorseExperiencePolicy::Generate(id);}}
static uint64_t digest=1469598103934665603ull;static UInt32 attached=0,spatial=0;
static void Hash(UInt32 value){digest=(digest^value)*1099511628211ull;}
static void Hash(float value){UInt32 n;memcpy(&n,&value,4);Hash(n);}
static void Event(UInt32 kind){Hash(kind);}
static void Sound(const char*file,float gain){for(;*file;++file)Hash((UInt32)(unsigned char)*file);Hash(gain);}
static void PlayAttachedVehicleSound(const char*file,float gain){++attached;Event(1);Sound(file,gain);}
static void PlayOneShotVol(const char*file,float gain,const NiVector3*at){++spatial;Event(2);Sound(file,gain);Hash(at->x);Hash(at->y);Hash(at->z);}
namespace HorseVoice {
enum Priority { Recovery };
bool Play(unsigned id,const char* file,float gain,Priority,float duration){Event(8);Hash(id);Sound(file,gain);Hash(duration);return true;}
}
namespace HorseCoat {
unsigned calls=0,id=0;float effort=0,dt=0;
void Exertion(unsigned who,float value,float elapsed){++calls;id=who;effort=value;dt=elapsed;}
}
static void CornerMessage(const char*){Event(3);}static void Log(const char*,...){}
constexpr UInt32 kTileValue_alpha=1,kAddr_TileGetFloat=0xA011B0;
struct Tile{
 float alpha=0,visible=0,width=0,user1=0,user2=0;bool fading=false;
 void EndGradualSetFloat(UInt32 id){assert(id==kTileValue_alpha);Event(4);fading=false;}
 void StartGradualSetFloat(UInt32 id,float from,float to,float seconds){assert(id==kTileValue_alpha&&!fading);Event(5);Hash(from);Hash(to);Hash(seconds);fading=from!=to&&seconds>0;}
};
static Tile roots[2],panel,fill;static int hudRoot=0;static bool havePanel=true;
static UInt8*HudRootTile(){return hudRoot<0?nullptr:(UInt8*)&roots[hudRoot];}
static UInt8*HudTileChild(UInt8*root,const char*name){if(!root)return nullptr;if(!strcmp(name,"vehHorseStamina"))return havePanel?(UInt8*)&panel:nullptr;if(!strcmp(name,"vehHorseStaminaFill"))return (UInt8*)&fill;assert(false);return nullptr;}
static void TileFloat(UInt8*raw,const char*name,float value){if(!raw)return;Event(6);for(auto*p=name;*p;++p)Hash((UInt32)(unsigned char)*p);Hash(value);auto&t=*(Tile*)raw;if(!strcmp(name,"alpha"))t.alpha=value;else if(!strcmp(name,"visible"))t.visible=value;else if(!strcmp(name,"width"))t.width=value;else if(!strcmp(name,"user1"))t.user1=value;else if(!strcmp(name,"user2"))t.user2=value;else assert(false);}
template<class T>T ThisCall(UInt32 address,Tile*tile,UInt32 trait){assert(address==kAddr_TileGetFloat&&trait==kTileValue_alpha);Event(7);return tile->alpha;}
static Config s_cfg,s_cfgGlobal;static HorseStamina::State s_livingMountStamina;
static UInt32 s_vehRefID=1;static float s_speed=0;static bool s_aiDriving=false;static UInt8 s_livingMountGait=2;
constexpr unsigned kRide_Race=3;struct Bank{unsigned rideSource=0;};static Bank bank;static Bank*s_cur=&bank;
'''

gait = (root / 'drivables/HorseGaitPolicy.h').read_text()
gait = '\n'.join(line for line in gait.splitlines() if not line.startswith('#'))
frame = body(header, '\tstruct Frame') + ';\n'
baseline = body(before, 'namespace Drivables::HorseStaminaRuntime')
baseline = 'constexpr float kHorseStaminaCapacity=100;\nfloat Resting(Actor*,const Config&,float* = nullptr);\n' + baseline[baseline.index('{') + 1:-1]
current = body(after, 'namespace Drivables::HorseStaminaRuntime')
current = 'constexpr float kHorseStaminaCapacity=100;\nfloat Resting(Actor*,const Config&,float* = nullptr);\n' + current[current.index('{') + 1:-1]
new_adapters = r'''
void RunBegin(Actor*h,bool p){Begin(s_livingMountStamina,h,s_cfg,p,s_vehRefID);}
void RunRemember(Actor*h){Remember(h,s_cfg,s_livingMountStamina,!s_aiDriving);}
float RunRest(Actor*h,float*credit=nullptr){return Resting(h,s_cfg,credit);}
float RunFeed(Actor*h,float amount){return Feed(h,amount,s_cfg);}
HorseStamina::Output RunUpdate(LivingMount::Input&command,const Frame&f){return Update(s_livingMountStamina,command,s_livingMountGait,s_cfg,f);}
void RunRestUpdate(float dt,bool gameplay){UpdateResting(dt,gameplay,s_cfg,s_cfgGlobal.horseRecoverySounds);}
void RunHide(){HideHUD();}
void RunReset(){Reset();}
'''
driver = r'''
void HashState(const HorseStamina::State&s){Hash(s.current);Hash(s.restSeconds);Hash(s.breathCueCooldown);Hash(s.refusalCueCooldown);Hash(s.effortSeconds);Hash(s.cueCycle);Hash((UInt32)s.exhausted);Hash((UInt32)s.initialized);Hash((UInt32)s.fatigueCues);Hash((UInt32)s.recoveryCues);Hash((UInt32)s.settlingSnort);}
void Observe(){HashState(s_livingMountStamina);Hash((UInt32)s_livingMountGait);Hash((UInt32)s_restingHorseStamina.size());for(auto&e:s_restingHorseStamina){Hash(e.first);Hash(e.second.tick);Hash(e.second.current);Hash(e.second.restSeconds);HashState(e.second.cues);}Hash(s_restingRecoveryHorse);Hash(s_restingRecoveryTimer);Hash((UInt32)s_horseStaminaHudShown);Hash((UInt32)s_horseStaminaHudMissingLogged);Hash((UInt32)(s_horseStaminaHudRoot!=nullptr));Hash((UInt32)s_horseStaminaHudPixels);Hash((UInt32)s_horseStaminaHudMode);Hash((UInt32)s_horseStaminaHudGait);Hash((UInt32)s_horseStaminaHudAlpha);Hash(panel.alpha);Hash(panel.visible);Hash(panel.user1);Hash(panel.user2);Hash(fill.width);Hash(attached);Hash(spatial);}
Frame MakeFrame(float dt,bool playerRide=true){return {s_vehRefID,s_speed,dt,true,false,false,false,playerRide,bank.rideSource==kRide_Race,s_cfgGlobal.horseGaitLadder,s_cfgGlobal.horseRecoverySounds,PlayAttachedVehicleSound};}
int main(){
    cells[0].worldSpace=cells[1].worldSpace=&cells[0];cells[2].interior=true;
    player.refID=20;player.parentCell=&cells[0];for(unsigned i=0;i<4;++i){horses[i].refID=i+1;horses[i].parentCell=&cells[0];}
    RunBegin(&horses[0],true);assert(s_livingMountStamina.initialized&&s_livingMountStamina.current==100&&panel.visible==1&&panel.alpha==0);
    LivingMount::Input command;command.forward=1;command.sprint=true;command.cap=800;s_speed=800;s_livingMountGait=3;
    bool exhausted=false;for(int i=0;i<300;++i){auto out=RunUpdate(command,MakeFrame(.1f));exhausted|=out.becameExhausted;Observe();}
    assert(exhausted&&s_livingMountGait==2&&!command.sprint&&command.cap<700);
    s_livingMountStamina.current=10;s_livingMountStamina.restSeconds=.5f;s_livingMountStamina.breathCueCooldown=8;s_livingMountStamina.effortSeconds=20;s_livingMountStamina.recoveryCues=true;
    ticks=0xFFFFFF00u;RunRemember(&horses[0]);auto saved=s_restingHorseStamina[1];ticks+=2000;float credit=0,current=RunRest(&horses[0],&credit);assert(current>10&&credit==2.5f);RunBegin(&horses[0],true);assert(s_livingMountStamina.current==current&&s_livingMountStamina.breathCueCooldown==8&&!s_restingRecoveryHorse);
    RunRemember(&horses[0]);RunRestUpdate(.05f,true);assert(s_restingRecoveryTimer==.05f);RunRestUpdate(.05f,false);assert(s_restingRecoveryTimer==.05f);RunRestUpdate(.05f,true);assert(s_restingRecoveryTimer==0);Observe();
    float fed=RunFeed(&horses[0],15);assert(fed>current);assert(RunFeed(&horses[0],100)==100&&!s_restingHorseStamina.count(1));
    RunBegin(nullptr,true);assert(!s_livingMountStamina.initialized&&panel.visible==0);s_cfg.mountStamina=false;RunBegin(&horses[0],true);assert(!s_livingMountStamina.initialized);s_cfg.mountStamina=true;
    UInt32 recoveryOwner=s_restingRecoveryHorse;RunBegin(&horses[1],false);s_livingMountStamina.current=20;s_aiDriving=true;RunRemember(&horses[1]);assert(s_restingRecoveryHorse==recoveryOwner);s_aiDriving=false;
    RunReset();RunBegin(&horses[0],true);s_livingMountStamina.current=10;RunRemember(&horses[0]);horses[0].parentCell=&cells[2];RunRestUpdate(.1f,true);assert(!s_restingRecoveryHorse&&s_restingHorseStamina.count(1));horses[0].parentCell=&cells[0];
    UInt32 seed=0xED876;
    for(unsigned step=0;step<24000;++step){
        seed=seed*1664525u+1013904223u;unsigned i=(seed>>12)&3,op=(seed>>20)%17;s_vehRefID=i+1;s_speed=(float)((seed>>4)%950);s_aiDriving=(seed&4)!=0;bank.rideSource=(seed&8)?kRide_Race:0;ticks+=33;
        auto&h=horses[i];
        switch(op){
        case 0:RunBegin(&h,!s_aiDriving);break;
        case 1:RunRemember(&h);break;
        case 2:Hash(RunFeed(&h,7));break;
        case 3:Hash(RunRest(&h));break;
        case 4:h.scene=!h.scene;break;
        case 5:h.combat=!h.combat;break;
        case 6:h.inWater=!h.inWater;break;
        case 7:h.position.x=(float)((seed>>6)%1100);break;
        case 8:s_cfgGlobal.horseRecoverySounds=!s_cfgGlobal.horseRecoverySounds;break;
        case 9:s_cfgGlobal.horseGaitLadder=!s_cfgGlobal.horseGaitLadder;break;
        case 10:hudRoot=(int)((seed>>4)%3)-1;break;
        case 11:havePanel=!havePanel;break;
        case 12:RunHide();break;
        case 13:s_cfg.mountStamina=!s_cfg.mountStamina;break;
        case 14:petting=(seed&1)?h.refID:0;crap=(seed&2)?h.refID:0;break;
        case 15:busy=(seed&1)?h.refID:0;break;
        case 16:if(step%41==0)RunReset();break;
        }
        command={};command.forward=(seed&1)?1:0;command.sprint=(seed&2)!=0;command.cap=(seed&4)?800:0;
        auto frame=MakeFrame(.033f,!s_aiDriving);frame.swimming=false;frame.panic=h.combat;frame.actionLocked=petting==h.refID;frame.grounded=h.scene;
        auto out=RunUpdate(command,frame);Hash(out.current);Hash(out.delta);Hash(out.fraction);Hash((UInt32)out.sprintAllowed);Hash((UInt32)out.valid);Hash((UInt32)out.becameExhausted);Hash((UInt32)out.recovered);Hash(command.cap);Hash(command.forward);Hash((UInt32)command.sprint);
        RunRestUpdate(.033f,step%9!=0);Observe();
    }
    printf("horse stamina runtime: 24000 steps, state/HUD/audio digest %016llx\n",(unsigned long long)digest);
#if COAT_EXERTION
    s_cfg={};s_cfgGlobal={};s_vehRefID=1;s_aiDriving=false;bank.rideSource=0;
    auto test=[&](Frame frame,LivingMount::Input input){unsigned count=HorseCoat::calls;RunUpdate(input,frame);assert(HorseCoat::calls==count+1&&HorseCoat::id==frame.refID&&HorseCoat::dt==frame.dt);return HorseCoat::effort;};
    command={};command.forward=1;command.cap=900;command.sprint=true;
    s_speed=s_cfg.topSpeed;auto frame=MakeFrame(.1f);assert(test(frame,command)==1);
    s_cfg.mountStamina=false;assert(test(frame,command)==1);
    float caps[HorseGaitPolicy::kRungs];HorseGaitPolicy::Caps(s_cfg,caps);
    frame.speed=caps[2];assert(fabs(test(frame,command)-.35f)<.00001f);
    frame.speed=caps[1];assert(test(frame,command)==0);
    frame.speed=caps[0];assert(test(frame,command)==0);
    frame.speed=s_cfg.topSpeed;
    frame.swimming=true;assert(test(frame,command)==0);frame.swimming=false;
    frame.grounded=false;assert(test(frame,command)==0);frame.grounded=true;
    frame.actionLocked=true;assert(test(frame,command)==0);frame.actionLocked=false;
    command.forward=0;assert(test(frame,command)==0);command.forward=-1;assert(test(frame,command)==0);
    command.forward=1;frame.speed=-700;assert(test(frame,command)==0);
    frame.speed=std::numeric_limits<float>::quiet_NaN();assert(test(frame,command)==0);
    assert(HorseSweatEffort::FromSpeed(800,240,396,700)==1);
    assert(HorseSweatEffort::FromSpeed(300,240,200,700)>0);
    assert(HorseSweatEffort::FromSpeed(300,240,396,200)==0);
    assert(HorseSweatEffort::FromSpeed(300,0,396,700)==0);
    assert(HorseSweatEffort::FromSpeed(300,240,396,std::numeric_limits<float>::infinity())==0);
    s_cfg={};s_cfg.mountSwimSprint=true;s_cfgGlobal={};s_vehRefID=1;s_speed=180;s_livingMountGait=3;
    HorseStamina::Begin(s_livingMountStamina,100,100);
    auto water=MakeFrame(.1f);water.swimming=true;water.grounded=false;
    command={};command.forward=1;command.sprint=true;command.cap=180;
    float expected=100*.03f*HorseExperiencePolicy::Drain(HorseOwnership::Experience(1))*.1f;
    auto boost=RunUpdate(command,water);
    assert(boost.valid&&boost.sprintAllowed&&fabs(s_livingMountStamina.current-(100-expected))<.0001f&&s_livingMountGait==3);
    float savedWater=s_livingMountStamina.current;water.speed=120;
    RunUpdate(command,water);assert(s_livingMountStamina.current==savedWater);
    water.speed=-60;command.forward=0;command.reverse=1;command.sprint=false;
    RunUpdate(command,water);assert(s_livingMountStamina.current==savedWater);
    water.speed=180;command={};command.forward=1;command.sprint=true;command.cap=180;
    HorseStamina::Begin(s_livingMountStamina,100,100);s_livingMountStamina.current=.01f;
    boost=RunUpdate(command,water);
    assert(boost.becameExhausted&&!command.sprint&&command.cap==120&&command.forward==1&&s_livingMountGait==3);
    float empty=s_livingMountStamina.current;
    for(unsigned i=0;i<100;++i){command.sprint=false;command.cap=120;water.speed=0;RunUpdate(command,water);}
    assert(s_livingMountStamina.current==empty&&s_livingMountStamina.exhausted);
    s_cfg.mountStamina=false;command.sprint=true;command.cap=180;
    boost=RunUpdate(command,water);assert(boost.sprintAllowed&&command.sprint&&!s_livingMountStamina.initialized);
    s_cfg.mountStamina=true;s_cfg.mountSwimSprint=false;
    HorseStamina::Begin(s_livingMountStamina,50,100);water.speed=180;command.sprint=true;
    RunUpdate(command,water);assert(s_livingMountStamina.current==50);
#endif
}
'''

with TemporaryDirectory(prefix='horse-stamina-runtime-') as temp:
    temp = Path(temp)
    for flags in [['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']]:
        results = []
        for name, source, adapters in [('before', baseline, new_adapters), ('after', current, new_adapters)]:
            path, exe = temp / (name + '.cpp'), temp / name
            path.write_text(fixture + gait + frame + source + adapters + driver)
            subprocess.run(['g++', '-std=c++17', *flags, '-DCOAT_EXERTION='+str(int(name=='after')), '-I', str(root), str(path), '-o', str(exe)], check=True)
            results.append(subprocess.check_output([str(exe)], text=True))
        assert results[0] == results[1], results
        print(flags[0], results[1].strip())
