"""Exercise the actual plain-world travel entry with and without a personal ride."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root=Path(__file__).resolve().parents[1]
source=(root/'drivables/RaceTravel.cpp').read_text()
source=source[source.index('\tbool Go('):source.index('\n\tbool Restart()')]
fixture=r'''
#include <cassert>
#include <cstdio>
using UInt32=unsigned;
struct PlayerCharacter {void* parentCell=(void*)1;static PlayerCharacter* GetSingleton(){static PlayerCharacter p;return &p;}};
namespace Drivables {
 unsigned ridden=0,left=0;bool allow=true,marked=false,valid=true;
 unsigned GetPlayerVehicle(){return ridden;}
 void CornerMessage(const char*){} void Log(const char*,...){}
 namespace ConfigMenu {unsigned GetRiddenProfile(){return 77;}}
 namespace ArenaVehicleAccess {bool MayTravel(unsigned ref,unsigned base,unsigned world){assert(ref==ridden&&base==77&&world==22);return allow;}}
 namespace Racing {unsigned CourseCount(){return 7;}}
 namespace RaceTravel {
 enum class OriginMode {KeepHome,Departure};
 OriginMode markedMode=OriginMode::KeepHome;bool s_marking=false;
 struct Arrival {unsigned ref=1;};
 enum {Idle};unsigned s_phase=Idle,s_hull=0,s_course=0,s_request=0,s_timer=0;bool s_restart=false;
 struct Plain {unsigned world=0,home=0;}s_plain;
 struct Origin {unsigned marker=0,hull=0,world=0,cell=0;float x=0,y=0,z=0;}s_origin;
 Arrival s_arrival;
 bool Ref(unsigned){return valid;}
 unsigned playerWorld=11;unsigned PlayerWorld(PlayerCharacter*){return playerWorld;}
 bool MarkOrigin(PlayerCharacter*,OriginMode mode){marked=true;markedMode=mode;return true;}
 unsigned order=0,holdOrder=0,leaveOrder=0,holds=0;
 void Leave(unsigned veh){left=veh;leaveOrder=++order;}
 void HoldCompanions(PlayerCharacter*,const char*){++holds;holdOrder=++order;}
 bool Go(UInt32 world,const Arrival& arrival,UInt32 home,bool bringRide=true,OriginMode mode=OriginMode::KeepHome);
'''
tests=r'''
}}
using namespace Drivables;
using namespace Drivables::RaceTravel;
int main(){
 Arrival a;
 assert(Go(22,a,33,false)&&marked&&s_hull==0&&s_origin.hull==0&&left==0);
 assert(holds==1&&holdOrder<leaveOrder);
 ridden=123;assert(Go(22,a,33,false)&&s_hull==0&&s_origin.hull==0&&left==123);
 assert(s_plain.world==22&&s_plain.home==33);
 assert(Go(22,a,33,false,OriginMode::Departure)&&markedMode==OriginMode::Departure);
 assert(Go(22,a,33)&&s_hull==123&&s_origin.hull==123&&left==123);
 allow=false;assert(Go(22,a,33)&&s_hull==0&&s_origin.hull==0&&left==123);
 valid=false;marked=false;holds=0;assert(!Go(22,a,33,false)&&!marked&&!holds);
 valid=true;s_origin={44,55,66,77,1,2,3};playerWorld=22;marked=false;
 assert(Reposition(22,a,33)&&!marked&&!holds&&left==123&&s_hull==0&&s_restart);
 assert(s_origin.marker==44&&s_origin.hull==55&&s_origin.world==66&&s_origin.cell==77&&s_origin.x==1&&s_origin.y==2&&s_origin.z==3);
 assert(s_plain.world==22&&s_plain.home==33&&s_arrival.ref==a.ref);
 valid=false;assert(!Reposition(22,a,33));valid=true;playerWorld=11;assert(!Reposition(22,a,33));playerWorld=22;s_phase=1;assert(!Reposition(22,a,33));
 puts("horde travel: on-foot entry, personal ride left behind, existing default travel and missing marker passed");
}
'''
with TemporaryDirectory(prefix='horde-travel-') as tmp:
    path=Path(tmp)/'travel.cpp';path.write_text(fixture+source+tests)
    exe=Path(tmp)/'travel'
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-omit-frame-pointer',str(path),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
