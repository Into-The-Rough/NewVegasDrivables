"""Exercise production rack and firing control through inventory/projectile callbacks."""
import ast
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'tests/FighterJetWeaponsHarness.py').read_text()
setup = source[:source.index("code='#include")]
context = {'__file__': str(ROOT / 'tests/FighterJetWeaponsHarness.py')}
exec(compile(setup, str(ROOT / 'tests/FighterJetWeaponsHarness.py'), 'exec'), context)
fixture = context['fixture']
start = fixture.index('namespace Drivables::NuclearRack {')
end = fixture.index('\n', start)
fixture = fixture[:start] + fixture[end:]
fixture = fixture.replace('struct Config{', 'struct Config{unsigned nukeCapacity=12;')
fixture = fixture.replace('struct VehPersist{unsigned tier=1;}', 'struct VehPersist{unsigned tier=1;UInt8 nuclearRounds=255;}')
fixture = fixture.replace('static PlayerCharacter* GetSingleton();', 'static PlayerCharacter* GetSingleton();void AddItem(TESForm*,void*,unsigned);')
assert fixture.count('namespace Drivables::Plane {') == 1 and fixture.count('PlaneHUD::Telemetry ReadHUD(UInt32){return {};}') == 1
fixture = fixture.replace('namespace Drivables::Plane {', 'PlaneHUD::Telemetry telemetry;\nnamespace Drivables::Plane {')
fixture = fixture.replace('PlaneHUD::Telemetry ReadHUD(UInt32){return {};}', 'PlaneHUD::Telemetry ReadHUD(UInt32){return telemetry;}')
fixture = fixture.replace('++missiles;if(onMissile)', 'assert(loadedBomb);++missiles;if(onMissile)')
fixture += r'''
std::function<void()> onRemove,onAdd;unsigned world=1;int removeLimit=99;
namespace Drivables {
UInt32 SpawnedActorWorld(){return world;}
void RefRemoveItem(TESObjectREFR*,TESForm*,int count){ammunition-=std::min(count,removeLimit);if(onRemove)onRemove();}
}
void PlayerCharacter::AddItem(TESForm*,void*,unsigned count){Drivables::ammunition+=count;if(onAdd)onAdd();}
'''
rack = '\n'.join(line for line in (ROOT / 'drivables/NuclearRack.cpp').read_text().splitlines() if not line.startswith('#include'))
code = '#include "dynamics/PlaneAim.h"\n#include <strings.h>\n#define _stricmp strcasecmp\n#include "drivables/WeaponCadence.h"\n#include "drivables/RideControlsPolicy.h"\n'
code += fixture + context['common'] + rack + context['owner'] + r'''
using namespace Drivables;
TESObjectREFR hull,replacement;TESObjectWEAP gun,bomb;TESForm ammo;
bool Tick(float dt=.02f){TESObjectREFR* v=&hull;PlayerCharacter* p=currentPC;DrivingWeapons::Input input{dt,77,s_heading,s_mountPhase,s_aiDriving,telemetry.height};return DrivingWeapons::Update(v,p,s_cfg,input,s_cur->gunLoop,s_cur->recoil);}
bool Press(){keys[16]=false;if(!Tick(13))return false;keys[16]=true;return Tick();}
unsigned Count(){return NuclearRack::Count(77,s_cfg);}
void Reset(){
 s_cur=&s_playerSession;s_playerSession={};otherBank={};s_cfg={};s_cfg.fixedWing=true;s_cfg.rotor=false;s_cfg.missileLow=0;s_cfg.weaponTier=0;s_cfg.nukeBay=1;
 currentPC=&firstPC;firstPC.refID=0x14;++s_cycleAPGeneration;++world;s_mountPhase=0;s_aiDriving=false;hull.refID=replacement.refID=77;gun.refID=1;bomb.refID=VertibirdHardpoints::kNukeWeapon;ammo.refID=VertibirdHardpoints::kNukeAmmo;
 forms={{77,&hull},{1,&gun},{bomb.refID,&bomb},{ammo.refID,&ammo},{firstPC.refID,&firstPC}};shots=missiles=queues=0;mouse=false;console=armed=false;
 ConfigMenu::open=false;RaceWeapons::blocked=false;MissileCamera::active=false;haveRoot=haveNode=true;onGun=onMissile=onRemove=onAdd=nullptr;gunFails=missileFails=false;removeLimit=99;ammunition=20;persist={};
 telemetry={};telemetry.valid=true;telemetry.grounded=false;telemetry.height=100;telemetry.speed=100;std::memset(keys,0,sizeof keys);
 DrivingWeapons::BeginPlayer();DrivingWeapons::s_missileTimer=0;DrivingWeapons::s_missileKeyPrev=false;
}
int main(){
 Reset();assert(Count()==12);
 for(unsigned i=0;i<12;++i){assert(Press());assert(Count()==11-i&&missiles==i+1&&ammunition==20);assert(Tick(30)&&missiles==i+1);}
 assert(Press()&&missiles==12&&Count()==0);DrivingWeapons::BeginPlayer();assert(Count()==0);
 Reset();missileFails=true;assert(Press()&&Count()==12);missileFails=false;assert(Press()&&Count()==11);
 for(unsigned blocked=0;blocked<8;++blocked){Reset();switch(blocked){case 0:console=true;break;case 1:ConfigMenu::open=true;break;case 2:RaceWeapons::blocked=true;break;case 3:MissileCamera::active=true;break;case 4:s_mountPhase=1;break;case 5:DrivingWeapons::s_gunStowed=true;break;case 6:telemetry.height=5;break;case 7:telemetry.valid=false;break;}assert(Press()&&Count()==12&&missiles==0);}
 Reset();onMissile=[](){assert(Count()==11);assert(Tick());};assert(Press()&&missiles==1&&Count()==11);
 for(unsigned changed=0;changed<5;++changed){Reset();onMissile=[&](){switch(changed){case 0:s_playerSession.driveActive=false;break;case 1:++s_cycleAPGeneration;break;case 2:s_cur=&otherBank;break;case 3:forms[77]=&replacement;break;case 4:currentPC=nullptr;break;}};assert(!Press()&&missiles==1&&persist.nuclearRounds==11);}
 Reset();persist.nuclearRounds=0;telemetry.grounded=true;telemetry.speed=0;assert(Press()&&Count()==12&&ammunition==8&&missiles==0);assert(Press()&&ammunition==8);
 Reset();persist.nuclearRounds=3;ammunition=4;telemetry.grounded=true;telemetry.speed=0;assert(Press()&&Count()==7&&ammunition==0);assert(Press()&&Count()==7);
 Reset();persist.nuclearRounds=0;telemetry.grounded=true;telemetry.speed=5;assert(Press()&&Count()==0&&ammunition==20&&missiles==0);
 Reset();persist.nuclearRounds=0;telemetry.grounded=true;telemetry.speed=0;removeLimit=2;assert(Press()&&Count()==2&&ammunition==18);
 Reset();persist.nuclearRounds=0;telemetry.grounded=true;telemetry.speed=0;removeLimit=0;assert(Press()&&Count()==0&&ammunition==20);
 Reset();persist.nuclearRounds=0;telemetry.grounded=true;telemetry.speed=0;onRemove=[](){assert(Tick());};assert(Press()&&Count()==12&&ammunition==8);
 Reset();persist.nuclearRounds=0;telemetry.grounded=true;telemetry.speed=0;onRemove=[](){s_playerSession.driveActive=false;};assert(!Press()&&persist.nuclearRounds==0&&ammunition==20);
 Reset();persist.nuclearRounds=0;telemetry.grounded=true;telemetry.speed=0;onRemove=[](){++world;++s_cycleAPGeneration;persist={};ammunition=9;};assert(!Press()&&persist.nuclearRounds==255&&ammunition==9);
 Reset();persist.nuclearRounds=0;telemetry.grounded=true;telemetry.speed=0;onRemove=[](){forms.erase(77);};onAdd=[](){++world;++s_cycleAPGeneration;currentPC=nullptr;};assert(!Press());
 Reset();s_cfg.nukeCapacity=99;assert(Count()==12);s_cfg.fixedWing=false;assert(NuclearRack::Capacity(s_cfg)==0);s_cfg.fixedWing=true;s_cfg.nukeBay=0;assert(NuclearRack::Capacity(s_cfg)==0);
 AircraftHUD::Stores stores;stores.fitted=true;stores.payload=VertibirdHardpoints::kNuke;stores.capacity=12;stores.count=12;char out[80];AircraftHUD::PayloadReadout(out,stores);assert(std::string(out)=="NUKE 12/12 READY");stores.count=0;AircraftHUD::PayloadReadout(out,stores);assert(std::string(out)=="NUKE 0/12 EMPTY");stores.refusal="RELOAD";AircraftHUD::PayloadReadout(out,stores);assert(std::string(out)=="NUKE 0/12 RELOAD");
 puts("PASS nuclear rack: 12-round limit, single press, cooldown, reload limits, partial removal, reentry, failed launch refund, world/ride/identity invalidation, ground/menu/arming gates and HUD");
}
'''
with tempfile.TemporaryDirectory(prefix='nuclear-rack-') as folder:
    cpp = Path(folder) / 'rack.cpp'; exe = Path(folder) / 'rack'
    cpp.write_text('#include <string>\n' + code)
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie','-I'+str(ROOT),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
