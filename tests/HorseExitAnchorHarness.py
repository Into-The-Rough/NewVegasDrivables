"""Replay the four 2026-12-08 dismounts against the production horse exit anchor."""
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]

fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>
using UInt32 = unsigned;
struct NiVector3 {float x = 0, y = 0, z = 0; const NiVector3& PS() const {return *this;} };
struct RecordedExit {
    NiVector3 lastMounted, firstOnFoot, rider;
    float heading;
    unsigned oldCell, newCell;
    bool controllerAfter;
};
constexpr unsigned ridge = 0xE19B5, road = 0xE19BD, distant = 0xE1ABE;
//last valid horse animation frame and first on-foot visibility / fov samples, 15:38–15:39
constexpr RecordedExit exits[] = {
    {{-63970.898438f,-4255.231445f,7954.072754f}, {-63970.1f,-4258.7f,7954.1f}, {-63941.9f,-4214.7f,7957.7f}, 2.448718f, ridge,ridge,true},
    {{-63829.933594f,-6532.495605f,7897.618652f}, {-63830.0f,-6533.7f,7897.5f}, {-63782.5f,-6519.9f,7899.7f}, 3.182026f, ridge,ridge,true},
    {{-63885.296875f,-9121.612305f,7679.949219f}, {-63888.6f,-9120.2f,7679.9f}, {-63848.2f,-9124.8f,7683.7f}, 3.201604f, road,road,true},
    {{-63056.031250f,-11165.963867f,7205.287598f}, {-66302.8f,-12618.6f,7447.9f}, {-63022.2f,-11130.7f,7206.8f}, 2.633011f, road,distant,false},
};
bool samePoint(NiVector3 a, NiVector3 b) {
    return a.x == b.x && a.y == b.y && a.z == b.z;
}
'''
fixture += r'''
struct TESForm { unsigned refID=0; };
struct TESObjectCELL;
struct TESWorldSpace : TESForm { TESObjectCELL* GetCellAtPos(const NiVector3&) const; };
struct TESObjectCELL : TESForm {
    TESWorldSpace* worldSpace=nullptr;
    bool IsInterior() const { return !worldSpace; }
};
struct NiNode {};
struct bhkCharacterController {};
struct TESObjectREFR : TESForm {
    TESObjectCELL* parentCell=nullptr;
    TESForm* baseForm=nullptr;
    NiNode* root=nullptr;
    NiVector3 position{},rotation{};
    bool deleted=false, disabled=false;
    bool IsDeleted() const {return deleted;}
    bool GetDisabled() const {return disabled;}
    NiNode* GetRefNiNode() const {return root;}
    virtual bool IsActor() const {return false;}
};
struct Actor : TESObjectREFR {
    enum { kLifeState_Alive=0, kLifeState_Restrained=5 };
    NiVector3 startingPos{};float startingZRot=0;
    TESForm* startingWorldOrCell=nullptr;
    bool dead=false,knocked=false;
    bool IsActor() const override {return true;}
    bool GetDead() const {return dead;}
    bool GetHasKnockedState() const {return knocked;}
    unsigned lifeState=0;
};
struct PlayerCharacter : Actor {
    void* posRequest=nullptr;
    static PlayerCharacter* GetSingleton();
};
static constexpr unsigned horseID=0xFF00219E;
static PlayerCharacter player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
static Actor mount;
static TESWorldSpace mojave, otherWorld;
static TESObjectCELL originalCell, farCell, adjacentCell, otherCell, interior;
static NiVector3 referenceCoordinates;
static TESForm horseBase;
static NiNode horseRoot;
static bhkCharacterController controller;
static bool controllerPresent = true;
static unsigned moves;
static std::function<void()> onMove;
'''
fixture += r'''
using DWORD=std::uint32_t;
static DWORD timer=4000;
static unsigned frame=400;
DWORD GetTickCount(){return timer;}
static bool unloaded=false, gridUnavailable=false;
TESObjectCELL* TESWorldSpace::GetCellAtPos(const NiVector3& point) const {
    if (gridUnavailable) return nullptr;
    if (this!=&mojave) return &otherCell;
    int x=int(std::floor(point.x/4096.f)),y=int(std::floor(point.y/4096.f));
    int originX=int(std::floor(referenceCoordinates.x/4096.f)),originY=int(std::floor(referenceCoordinates.y/4096.f));
    if (x==originX && y==originY) return &originalCell;
    if (y==originY) return &adjacentCell;
    return &farCell;
}
namespace Drivables {
unsigned riding=0; bool aiRiding=false;
unsigned DrivablesFrame(){return frame;}
bhkCharacterController* GetCharCtrl(Actor*){return controllerPresent ? &controller : nullptr;}
unsigned GetPlayerVehicle(){return riding;}
bool AnySessionDriving(unsigned id){return (riding==id||aiRiding);}
TESObjectREFR* ResolveVehicleRef(unsigned id){return id==horseID && !unloaded ? &mount : nullptr;}
namespace VehicleProfiles {
    std::uint64_t epoch=2;
    std::uint64_t LifetimeGeneration(){return epoch;}
}
namespace HorseTethers {
    bool pending=false, hitched=false;
    bool Contains(unsigned id){return id==horseID&&hitched;}
    bool HasPending(){return pending;}
}
namespace HorseGateTransit {bool active=false; bool Active(){return active;}}
namespace HorseLead {bool active=false;bool Active(unsigned){return active;}}
namespace SeatNodeEpoch {unsigned count=0;void Begin(){++count;}}
unsigned turns=0;
void SetAngleZ(TESObjectREFR* ref,float x,float y,float z){assert(ref==&mount);ref->rotation={x,y,z};++turns;}
void Log(const char*,...){}
void MoveToRefRaw(TESObjectREFR* horse,TESObjectREFR* target,float dx,float dy,float dz){
    assert(horse==&mount&&target==&player);
    ++moves;
    horse->rotation=target->rotation;
    assert(!horse->IsDeleted() && !horse->GetDisabled());
    horse->position={target->position.x+dx,target->position.y+dy,target->position.z+dz};
    auto* world=target->parentCell->worldSpace;
    horse->parentCell=world ? world->GetCellAtPos(horse->position) : target->parentCell;
    if (onMove){auto invoke=onMove;onMove={};invoke();}
}
}
'''
driver = r'''
using namespace Drivables;
namespace Anchor=HorseExitAnchor;
void setup(const RecordedExit& point){
    Anchor::Cancel();
    moves=turns=0;onMove={};unloaded=gridUnavailable=false;
    riding=horseID;aiRiding=false;HorseLead::active=HorseTethers::pending=HorseTethers::hitched=HorseGateTransit::active=false;
    referenceCoordinates=point.lastMounted;
    mojave.refID=0xDA3C;otherWorld.refID=0x84567;
    originalCell.refID=point.oldCell;originalCell.worldSpace=&mojave;
    farCell.refID=distant;farCell.worldSpace=&mojave;
    adjacentCell.refID=0xE1ABD;adjacentCell.worldSpace=&mojave;
    otherCell.refID=0x31107;otherCell.worldSpace=&otherWorld;
    interior.refID=0x11199;interior.worldSpace=nullptr;
    horseBase.refID=0x2A000883;
    mount=Actor{};mount.refID=horseID;mount.baseForm=&horseBase;mount.parentCell=&originalCell;
    mount.position=point.lastMounted;mount.rotation.z=point.heading;mount.startingZRot=point.heading;
    mount.startingPos=mount.position;mount.startingWorldOrCell=&mojave;mount.root=&horseRoot;
    mount.lifeState=Actor::kLifeState_Restrained;
    player=PlayerCharacter{};player.refID=0x14;player.parentCell=&originalCell;player.position=point.rider;player.rotation={.12f,.07f,-1.f};
    controllerPresent=true;timer=4000;frame=400;
}
void release(const RecordedExit& point){
    riding=0;mount.lifeState=Actor::kLifeState_Alive;
    mount.position=point.firstOnFoot;
    mount.parentCell=mojave.GetCellAtPos(mount.position);
    controllerPresent=point.controllerAfter;
}
void advance(unsigned ms=16){timer+=ms;++frame;Anchor::Check();}
void closePoint(NiVector3 a,NiVector3 b){
    assert(std::hypot(a.x-b.x,a.y-b.y)<.02f && std::fabs(a.z-b.z)<.01f);
}
void replay(){
    for(const auto& point:exits) {
        setup(point);Anchor::Begin(&mount,&player);release(point);Anchor::Check();
        bool bad=!point.controllerAfter;
        assert(moves==unsigned(bad));
        if(bad){closePoint(mount.position,point.lastMounted);assert(mount.parentCell==&originalCell);assert(mount.rotation.z==point.heading);}
        else {assert(!turns && samePoint(mount.position,point.firstOnFoot));}
        for(int i=0;i<50;++i)advance();
        assert(moves==unsigned(bad));
    }
}
void policies(){
    const auto& bad=exits[3];
    for(int veto=0;veto<13;++veto){
        setup(bad);Anchor::Begin(&mount,&player);release(bad);
        switch(veto){
            case 0: ++VehicleProfiles::epoch; break;
            case 1: riding=horseID+1; break;
            case 2: HorseTethers::hitched=true; break;
            case 3: HorseTethers::pending=true; break;
            case 4: HorseGateTransit::active=true; break;
            case 5: HorseLead::active=true; break;
            case 6: player.posRequest=&player; break;
            case 7: mount.parentCell=&otherCell; break;
            case 8: player.parentCell=&interior; break;
            case 9: mount.startingPos=mount.position; break;
            case 10: player.position=mount.position; break;
            case 11: aiRiding=true; break;
            case 12: Anchor::Cancel(); break;
        }
        for(int i=0;i<40;++i)advance();
        assert(!moves && samePoint(mount.position,bad.firstOnFoot));
    }
    setup(bad);Anchor::Begin(&mount,&player);release(bad);
    mount.position=bad.lastMounted;mount.parentCell=&originalCell;
    for(int i=0;i<46;++i)advance();
    mount.position=bad.firstOnFoot;mount.parentCell=&farCell;
    advance();assert(!moves && samePoint(mount.position,bad.firstOnFoot));
    setup(bad);Anchor::Begin(&mount,&player);release(bad);
    onMove=[](){Anchor::Check();};
    advance();assert(moves==1);
    mount.position=bad.firstOnFoot;
    advance();assert(moves==1 && samePoint(mount.position,bad.firstOnFoot));
    setup(bad);Anchor::Begin(&mount,&player);release(bad);
    onMove=[](){++VehicleProfiles::epoch;};
    advance();assert(moves==1 && !turns);

}
void lateMove(){
    const auto& point=exits[3];
    for(unsigned mode=0;mode<3;++mode){
        setup(point);Anchor::Begin(&mount,&player);release(point);
        mount.position=point.lastMounted;mount.parentCell=&originalCell;
        Anchor::Check();
        if(mode==0) frame+=7;
        if(mode==1) timer+=351;
        if(mode==2){riding=horseID;advance();riding=0;}
        mount.position=point.firstOnFoot;mount.parentCell=&farCell;
        Anchor::Check();
        assert(!moves && !turns && samePoint(mount.position,point.firstOnFoot));
    }
}
void displacedDuringRelease(){
    const auto& point=exits[3];
    setup(point);
    mount.position=point.firstOnFoot;mount.parentCell=&farCell;
    Anchor::Begin(&mount,&player);
    release(point);advance();
    assert(moves==1 && mount.parentCell==&originalCell);
    closePoint(mount.position,point.lastMounted);
    setup(point);Anchor::Begin(&mount,&player);release(point);
    mount.position=point.lastMounted;mount.parentCell=&originalCell;
    Anchor::Check();assert(!moves);
    mount.position=point.firstOnFoot;mount.parentCell=&farCell;
    advance();assert(moves==1);
}
void seam(){
    auto point=exits[3];
    point.lastMounted.x=-65520.f;
    point.rider.x=-65550.f;
    setup(point);player.parentCell=mojave.GetCellAtPos(player.position);
    assert(player.parentCell==&adjacentCell);
    Anchor::Begin(&mount,&player);release(point);advance();
    assert(moves==1 && mount.parentCell==&originalCell);
    closePoint(mount.position,point.lastMounted);
}
int main(){replay();policies();seam();displacedDuringRelease();lateMove();}
'''

def run():
    source = (root / 'drivables/HorseExitAnchor.cpp').read_text()
    source = re.sub(r'^#include "[^"]+"', '', source, flags=re.MULTILINE)
    with TemporaryDirectory() as temp:
        path = Path(temp) / 'anchor.cpp'
        path.write_text(fixture + '\n#include "drivables/HorseExitAnchor.h"\n#include "drivables/HorseGateTransitPolicy.h"\n' + source + driver)
        exe = path.with_suffix('')
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Werror', '-I', str(root), str(path),
                        '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == '__main__':
    run()
    print('Horse exit anchor: 4 recorded dismounts, exterior boundary, ownership, expiry and reentry passed')
