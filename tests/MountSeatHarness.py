"""Exercise seat/home placement with native teleport and cell migration doubles."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/MountSeat.cpp').read_text()
source = '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
#include "camera/CameraMotionPolicy.h"
#include "drivables/Config.h"
struct NiVector3 {float x=0,y=0,z=0;};
struct TESForm {unsigned refID=1;};
class TESObjectCELL:public TESForm {
public:unsigned cellFlags=0;struct Coords{int x=0,y=0;}*exteriorCoords=nullptr;
 TESForm* worldSpace=nullptr;bool IsInterior(){return cellFlags&1;}
};
class TESObjectREFR:public TESForm {public:NiVector3 position,rotation;TESObjectCELL* parentCell=nullptr;bool has3d=true;void* GetRefNiNode(){return has3d?this:nullptr;}};
class Actor:public TESObjectREFR {public:NiVector3 startingPos;float startingZRot=0;TESForm* startingWorldOrCell=nullptr;};
class PlayerCharacter:public Actor{};
#include "drivables/MountSeat.h"
namespace HorseMount {float saddle=100; float SaddleHeight(){return saddle;}}
namespace Drivables {
 std::vector<int> events;Actor* horse=nullptr;
 namespace MountProxyPair {void Bind(Actor*,Actor*){events.push_back(0);}}
 void Log(const char*,...){}
 void TeleportActor(Actor* a,const NiVector3& p){events.push_back(a==horse?1:2);a->position=p;}
 void MoveToRef(TESObjectREFR* a,TESObjectREFR* b,float x,float y,float z){events.push_back(3);a->parentCell=b->parentCell;a->position={b->position.x+x,b->position.y+y,b->position.z+z};}
}
'''
tests = r'''
int main(){
 using namespace Drivables;using namespace MountSeat;
 Actor mount;PlayerCharacter rider;horse=&mount;State state;Config cfg;
 cfg.mountLowSeat=true;cfg.seatFwdOffset=10;cfg.seatZOffset=200;cfg.seat1stFwd=20;cfg.seat1stZ=90;
 TESForm world;TESObjectCELL a,b;TESObjectCELL::Coords ac,bc{2,0};
 a.worldSpace=b.worldSpace=&world;a.exteriorCoords=&ac;b.exteriorCoords=&bc;
 mount.parentCell=rider.parentCell=&a;mount.position={10,20,30};mount.rotation.z=0.7f;mount.rotation.y=0.3f;
 SyncHome(state,&mount);assert(state.livingMountCellSeen==&a&&mount.startingWorldOrCell==&world&&mount.startingZRot==0.7f);
 mount.position.x=11;SyncHome(state,&mount);assert(mount.startingPos.x==11);
 a.cellFlags=1;SyncHome(state,&mount);assert(mount.startingWorldOrCell==&a);a.cellFlags=0;
 assert(Height(cfg,false,100)==70&&Height(cfg,true,100)==70&&Height(cfg,false,0)==200);
 assert(Height(cfg,true,0)==90);
 cfg.mountLowSeat=false;
 assert(Height(cfg,false,100)==200&&Height(cfg,true,100)==90);
 cfg.mountLowSeat=true;
 rider.position={11,30,111};Resume(state,&mount,&rider,cfg);HorseMount::saddle=0;
 assert(Place(state,&mount,&rider,cfg,0,false,.016f)==81 && rider.position.z==111);
 assert(Place(state,&mount,&rider,cfg,0,true,.016f)==81 && rider.position.z==111);
 assert(state.firstPersonLift==9);
 HorseMount::saddle=100;
 events.clear();auto height=Place(state,&mount,&rider,cfg,0,false,0.016f);
 assert(height==70&&rider.position.x==11&&rider.position.y==30&&rider.position.z==100);
 assert((events==std::vector<int>{0,2}));
 assert(Place(state,&mount,&rider,cfg,0,true,.016f)==70&&rider.position.y==40&&rider.position.z==100);
 assert(state.firstPersonLift==20&&state.resumeHeight==0);
 //a same-cell reference jump must bring the horse under the existing rider.
 mount.position.x=5000;events.clear();Place(state,&mount,&rider,cfg,0,false,0.016f);
 assert((events==std::vector<int>{0,1,2})&&mount.position.x==11&&rider.position.x==11);
 //a two-cell gap goes through engine cell migration, not coordinate writes alone.
 rider.parentCell=&b;events.clear();Place(state,&mount,&rider,cfg,0,false,0.016f);
 assert((events==std::vector<int>{0,3,2})&&mount.parentCell==&b);
 mount.has3d=false;state.livingMountRehomeCooldown=0;events.clear();
 Place(state,&mount,&rider,cfg,0,false,0.016f);assert((events==std::vector<int>{0,3,2}));
 events.clear();Place(state,&mount,&rider,cfg,0,false,0.016f);assert((events==std::vector<int>{0,2}));
 auto saved=state;state={};assert(!state.livingMountCellSeen&&state.livingMountRehomeCooldown==0);state=saved;
 cfg.seat1stZ=cfg.seatZOffset=260;cfg.seatFwdOffset=cfg.seat1stFwd=0;
 mount.position={0,0,4};mount.has3d=true;HorseMount::saddle=107.5f;
 for(bool first:{false,true,false}){
  Place(state,&mount,&rider,cfg,0,first,.016f);
  assert(rider.position.z==81.5f&&state.firstPersonLift==182.5f);
 }
 cfg.mountLowSeat=false;Place(state,&mount,&rider,cfg,0,true,.016f);
 assert(rider.position.z==264&&state.firstPersonLift==0);
 puts("mount seat: seat heights, home tracking, same-cell teleport, grid migration, missing 3d cooldown, call order and bank reset PASS");
}
'''
with TemporaryDirectory() as folder:
    cpp = Path(folder) / 'seat.cpp'
    cpp.write_text(fixture + source + tests)
    for flags in [['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']]:
        exe = Path(folder) / 'seat'
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
