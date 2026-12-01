"""Actual challenge adapter against travel/director fakes; no game process required."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/HordeChallenge.cpp').read_text()
source = '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))
fixture = r'''
#include <cassert>
#include <cstdio>
#include <cstddef>
#include <limits>
#include <vector>
#include <functional>
#include "drivables/HordeChallenge.h"
#include "drivables/HordeHudTrace.h"
using UInt32=unsigned;
template<size_t N,class... A> int sprintf_s(char(&s)[N],const char* f,A... a){return snprintf(s,N,f,a...);}
constexpr unsigned kFormType_TESObjectREFR=1;
struct Vec {float x=0,y=0,z=0;};
struct TESForm {unsigned refID=0,typeID=1;};
struct TESWorldSpace:TESForm {};
struct TESObjectREFR:TESForm {Vec position,rotation;};
struct PlayerCharacter {void* parentCell=(void*)1;bool dead=false;static PlayerCharacter* GetSingleton();bool GetDead(){return dead;}} pc;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &pc;}
struct InterfaceManager {unsigned currentMode=1,pipBoyMode=0;static InterfaceManager* GetSingleton();} ui;
InterfaceManager* InterfaceManager::GetSingleton(){return &ui;}
TESWorldSpace world;
TESObjectREFR arrival;
bool console=false,menu=false,installed=true;
bool ConsoleIsOpen(){return console;}
template<class T> T ThisCall(unsigned address,PlayerCharacter*){assert(address==0x575D70);return &world;}
namespace Drivables {

 namespace HordeImpostors {unsigned calls=0;bool prepared=true;std::function<void()> callback;bool Prepare(){++calls;if(callback)callback();return prepared;}}

 unsigned GetPlayerVehicle(){return 123;}
 namespace HordeBoundary {unsigned vehicle=0;bool enabled=false;void Begin(unsigned id){vehicle=id;}void Reset(){vehicle=0;enabled=false;}void Update(bool playing){enabled=playing&&vehicle;}}
 namespace HordePickups {void Begin(unsigned){}void Reset(){}void Update(float,bool){}}
 TESForm* LookupForm(unsigned id){return id==0x1300804 && installed ? &arrival : nullptr;}
 void Log(const char*,...){}
 struct LogScope{LogScope(){}};
 void CornerMessage(const char*){}
 namespace HordeExperience {void Trace(const char*){}}
 namespace Racing {bool active=false;bool Active(){return active;} unsigned ResolveForm(const char*,unsigned low){return installed?0x1000000|low:0;}}
 namespace ConfigMenu {unsigned requests=0;bool IsOpen(){return menu;}void RequestOpen(){++requests;}}
 namespace HordeRecords {Board board;std::vector<Run> written;const Board& Current(){return board;}bool Record(const Run& run){written.push_back(run);++board.runs;board.last=run;return true;}}
 namespace RaceTravel {
 enum class OriginMode {KeepHome,Departure};
 struct Arrival {unsigned ref=0;float x=0,y=0,z=0,heading=0;};
 bool busy=false,canReturn=false,accept=true,repositionBusy=false;unsigned goes=0,homes=0,repositions=0;
 bool Busy(){return busy;} bool CanReturn(){return canReturn&&!busy;}
 bool Go(unsigned w,const Arrival& a,unsigned,bool bringRide,OriginMode mode){assert(mode==OriginMode::Departure);assert(!bringRide && w==0x1300800 && a.ref==0x1300804);++goes;if(accept)busy=true;return accept;}
 bool Reposition(unsigned w,const Arrival& a,unsigned home){assert(w==0x1300800&&a.ref==0x1300804&&home==0xCDF05);assert(a.x==arrival.position.x&&a.y==arrival.position.y&&a.z==arrival.position.z&&a.heading==arrival.rotation.z);++repositions;if(accept)busy=repositionBusy;return accept;}
 bool Return(){++homes;busy=true;return true;}
 }
 namespace HordeBuggy {
 bool available=true,ready=false,failed=false,wrecked=false;unsigned begins=0,updates=0;std::function<void()> callback;
 bool Destroyed(){return wrecked;} bool Available(){return available;} bool OwnsVehicle(){return ready;} bool Ready(){return ready;} bool Failed(){return failed;}
 void Begin(){++begins;ready=failed=wrecked=false;} void Cancel(){} void Reset(){ready=failed=wrecked=false;}
 void Update(float,bool,bool,bool){++updates;if(callback)callback();}
 }
 namespace Horde {
 unsigned starts=0,stops=0,kills=0;bool accept=true;std::function<void()> callback, startCallback;
 bool StartChallenge(){++starts;if(startCallback)startCallback();return accept;}
 void StopChallenge(){++stops;if(callback)callback();}
 void ChallengeScore(unsigned& k,unsigned& w,unsigned& a){k=kills;w=3;a=50;}
 }
}
'''
tests = r'''
using namespace Drivables;
using namespace Drivables::HordeChallenge;
static void Fresh(){Reset();world.refID=1;arrival.refID=0x1300804;pc.dead=false;ui.currentMode=1;ui.pipBoyMode=0;menu=console=false;installed=true;RaceTravel::busy=false;RaceTravel::canReturn=false;RaceTravel::accept=true;Racing::active=false;Horde::accept=true;HordeBuggy::available=true;Horde::kills=0;HordeRecords::board={};HordeRecords::written.clear();ConfigMenu::requests=0;}
static void Ready(){Fresh();Queue(Action::Start);assert(ProcessPending());assert(Active());world.refID=0x1300800;Update(50);assert(Current().phase==Phase::Travelling);RaceTravel::busy=false;RaceTravel::canReturn=true;Update(50);assert(Current().phase==Phase::Preparing);Update(10);assert(Current().phase==Phase::Preparing);HordeBuggy::ready=true;Update(1);assert(Current().phase==Phase::Countdown);Update(3);assert(Current().phase==Phase::Running);}
int main(){
 Fresh();world.refID=0x1300800;Queue(Action::Start);assert(ProcessPending());Update(1);
 HordeBuggy::ready=true;HordeImpostors::prepared=false;Update(1);assert(Current().phase==Phase::Countdown);
 Update(2);assert(Current().countdown==1);unsigned preStarts=Horde::starts;Update(1);Update(10);
 assert(Current().phase==Phase::Countdown&&Current().countdown==1&&Horde::starts==preStarts);
 unsigned preparedCalls=HordeImpostors::calls;menu=true;Update(10);menu=false;console=true;Update(10);console=false;
 Update(0);Update(-1);Update(std::numeric_limits<float>::quiet_NaN());Update(std::numeric_limits<float>::infinity());
 assert(HordeImpostors::calls==preparedCalls);
 HordeImpostors::prepared=true;Update(1);assert(Current().phase==Phase::Running&&Horde::starts==preStarts+1);
 preparedCalls=HordeImpostors::calls;Update(1);assert(HordeImpostors::calls==preparedCalls);
 Fresh();world.refID=0x1300800;Queue(Action::Start);assert(ProcessPending());Update(1);
 HordeImpostors::callback=[](){Reset();};Update(1);assert(Current().phase==Phase::Idle);HordeImpostors::callback={};
 Fresh();world.refID=0x1300800;Queue(Action::Start);assert(ProcessPending());Update(1);HordeBuggy::ready=true;
 HordeImpostors::prepared=false;Update(1);pc.dead=true;preparedCalls=HordeImpostors::calls;Update(3);
 assert(Current().result==Result::Died&&HordeImpostors::calls==preparedCalls);HordeImpostors::prepared=true;
 Fresh();world.refID=0x1300800;Queue(Action::Start);assert(ProcessPending());Update(1);HordeBuggy::ready=true;
 HordeImpostors::prepared=false;Update(1);HordeBuggy::ready=false;Update(3);
 assert(Current().result==Result::Abandoned);HordeImpostors::prepared=true;
 Fresh();Queue(Action::Start);Queue(Action::None);assert(ProcessPending());assert(RaceTravel::goes==1);assert(!ProcessPending());
 unsigned starts=Horde::starts;for(int i=0;i<10;++i)Update(10);assert(Horde::starts==starts);
 RaceTravel::busy=false;Update(1);assert(Current().phase==Phase::Failed && !Active());
 Ready();assert(HordeBoundary::vehicle==123);menu=true;Update(400);assert(Current().remaining==300&&!HordeBoundary::enabled);menu=false;Update(.01f);assert(HordeBoundary::enabled);s_state.elapsed=0;
 console=true;Update(400);console=false;ui.pipBoyMode=1;Update(400);ui.pipBoyMode=0;ui.currentMode=2;Update(400);ui.currentMode=1;
 Update(-1);Update(std::numeric_limits<float>::quiet_NaN());Update(std::numeric_limits<float>::infinity());assert(Current().remaining==300);
 Horde::kills=42;Update(299);assert(Current().phase==Phase::Running && Current().remaining==1);unsigned stops=Horde::stops;Update(1);
 assert(!HordeBoundary::vehicle);assert(Current().phase==Phase::Survived && Current().kills==42 && Current().remaining==0 && Horde::stops==stops+1);Update(10);assert(Horde::stops==stops+1);
 unsigned goes=RaceTravel::goes,repositions=RaceTravel::repositions;Queue(Action::Start);assert(ProcessPending());assert(RaceTravel::goes==goes && RaceTravel::repositions==repositions+1 && Current().kills==0);Update(1);HordeBuggy::ready=true;Update(1);Update(3);assert(Current().phase==Phase::Running);
 pc.dead=true;Update(1);assert(Current().phase==Phase::Failed);Queue(Action::Start);assert(!ProcessPending());
 Ready();world.refID=1;Update(1);assert(Current().phase==Phase::Retired && !Active());
 Ready();Queue(Action::Retire);assert(ProcessPending());assert(Current().phase==Phase::Retired);assert(!ProcessPending());
 Ready();Queue(Action::Home);assert(ProcessPending());assert(RaceTravel::homes==1 && !Active());
 Fresh();installed=false;Queue(Action::Start);assert(!ProcessPending()&&!Active());
 Fresh();Racing::active=true;Queue(Action::Start);assert(!ProcessPending()&&!Active());
 Fresh();RaceTravel::accept=false;Queue(Action::Start);assert(!ProcessPending()&&!Active());
 Fresh();world.refID=0x1300800;Queue(Action::Start);assert(ProcessPending());Update(1);HordeBuggy::ready=true;Update(1);Horde::accept=false;Update(3);assert(Current().phase==Phase::Failed);
 Ready();Horde::callback=[](){assert(!ProcessPending());Reset();};Queue(Action::Start);assert(!ProcessPending()&&!Active());Horde::callback={};
 Fresh();world.refID=0x1300800;Queue(Action::Start);assert(ProcessPending());Update(1);HordeBuggy::ready=true;Update(1);Horde::startCallback=[](){Reset();};Update(3);assert(Current().phase==Phase::Idle);Horde::startCallback={};
 Ready();Queue(Action::Start);Reset();assert(!Active()&&!ProcessPending()&&Current().phase==Phase::Idle);
 Fresh();HordeBuggy::available=false;Queue(Action::Start);assert(!ProcessPending()&&!Current().available);
 Fresh();world.refID=0x1300800;Queue(Action::Start);assert(ProcessPending());Update(1);HordeBuggy::failed=true;Update(1);assert(Current().phase==Phase::Failed);
 Ready();unsigned updates=HordeBuggy::updates;HordeBuggy::callback=[](){Reset();Update(1);};Update(1);assert(Current().phase==Phase::Idle && HordeBuggy::updates==updates+1);HordeBuggy::callback={};
 Ready();HordeBuggy::callback=[](){Queue(Action::Start);assert(!ProcessPending());};Update(1);assert(Current().phase==Phase::Running);HordeBuggy::callback={};assert(ProcessPending()&&Current().phase==Phase::Travelling);
 Fresh();world.refID=0x1300800;Horde::callback=[](){Update(10);assert(Current().phase==Phase::Travelling);};Queue(Action::Start);assert(ProcessPending());Horde::callback={};
 Ready();Horde::kills=123;Update(299);HordeBuggy::ready=false;HordeBuggy::wrecked=true;Update(2);assert(Current().result==Result::Wrecked&&Results()&&!Active());assert(HordeRecords::written.size()==1&&HordeRecords::written.back().kills==123&&HordeRecords::written.back().milliseconds==299000);
 Update(1);assert(ConfigMenu::requests==1);Update(1);assert(ConfigMenu::requests==1&&HordeRecords::written.size()==1);Queue(Action::Start);assert(ProcessPending()&&!Results());
 Ready();Horde::kills=222;Update(300);assert(Current().phase==Phase::Survived&&Results());assert(HordeRecords::written.size()==1&&HordeRecords::written.back().result==Result::Survived&&HordeRecords::written.back().milliseconds==300000);Update(1);assert(ConfigMenu::requests==1);Queue(Action::Home);assert(ProcessPending()&&!Results());
 Ready();Horde::kills=17;pc.dead=true;HordeBuggy::ready=false;HordeBuggy::wrecked=true;Update(1);assert(Current().result==Result::Died&&!Results());Update(1);assert(ConfigMenu::requests==0&&HordeRecords::written.size()==1);assert(HordeRecords::written.back().result==Result::Died);Reset();assert(HordeRecords::written.size()==1&&!Results());
 Fresh();world.refID=0x1300800;Queue(Action::Start);assert(ProcessPending());Update(1);HordeBuggy::failed=true;Update(1);assert(HordeRecords::written.empty());
 Ready();Update(12);Queue(Action::Start);assert(ProcessPending());assert(HordeRecords::written.size()==1&&HordeRecords::written.back().result==Result::Retired&&!Results());
 Ready();menu=true;HordeBuggy::wrecked=true;Update(1);assert(Results());Update(1);menu=false;Update(1);assert(ConfigMenu::requests==0);
 Ready();Horde::kills=37;Update(42);HordeBuggy::ready=false;Update(300);assert(Current().phase==Phase::Failed&&Current().result==Result::Abandoned&&Results());assert(HordeRecords::written.size()==1&&HordeRecords::written.back().result==Result::Abandoned&&HordeRecords::written.back().milliseconds==42000&&HordeRecords::written.back().kills==37);Update(1);Update(1);assert(ConfigMenu::requests==1&&HordeRecords::written.size()==1);Queue(Action::Start);assert(ProcessPending()&&!Results());Update(1);Update(1);assert(Current().phase==Phase::Preparing);HordeBuggy::ready=true;Update(1);Update(3);assert(Current().phase==Phase::Running);
 Fresh();world.refID=0x1300800;Queue(Action::Start);assert(ProcessPending());Update(1);HordeBuggy::ready=true;Update(1);assert(Current().phase==Phase::Countdown);HordeBuggy::ready=false;Update(3);assert(Current().result==Result::Abandoned&&Results()&&HordeRecords::written.empty());
 Ready();menu=true;HordeBuggy::ready=false;Update(1);assert(Current().result==Result::Abandoned);Queue(Action::Home);assert(ProcessPending()&&!Results());
 Ready();HordeBuggy::wrecked=true;Update(1);RaceTravel::repositionBusy=true;arrival.position={100,200,300};arrival.rotation.z=1.5f;Queue(Action::Start);assert(ProcessPending());Update(10);assert(Current().phase==Phase::Travelling);RaceTravel::busy=false;RaceTravel::repositionBusy=false;HordeBuggy::ready=false;Update(1);assert(Current().phase==Phase::Preparing);HordeBuggy::ready=true;HordeBuggy::wrecked=false;Update(1);Update(3);assert(Current().phase==Phase::Running);
 Ready();HordeBuggy::wrecked=true;Update(1);RaceTravel::accept=false;Queue(Action::Start);assert(!ProcessPending()&&Results());
 puts("horde challenge: travel, countdown, results, spawn-point restart, failed relocation and callback resets passed");
}
'''
with TemporaryDirectory(prefix='horde-test-') as tmp:
    path = Path(tmp) / 'horde.cpp'
    path.write_text(fixture + source + tests)
    exe = Path(tmp) / 'horde'
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-I', str(root), str(path), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
