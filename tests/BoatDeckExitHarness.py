"""Exercise the production exit placement with engine-owned sockets stubbed."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source = (root / "Drivables.cpp").read_text()
start = source.index("\t\tTESObjectREFR* exitVehicle = placeAtVehicle ? vehicle : nullptr;")
end, depth = source.index("{", start) + 1, 1
while depth:
    depth += (source[end] == "{") - (source[end] == "}")
    end += 1
placement = source[start:end] + "\n"
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
using UInt32=unsigned;
struct NiVector3 { float x=0,y=0,z=0; };
struct NiFixedString { const char* value; static NiFixedString Intern(const char* s){return {s};} };
struct NiAVObject { struct { NiVector3 translate; } m_transformWorld; } socket;
unsigned lookups=0, waterQueries=0, warps=0;
bool haveSocket=true;
struct NiNode { NiAVObject* GetObjectByName(NiFixedString* n) {
    assert(n->value[0]=='B'); ++lookups; return haveSocket?&socket:nullptr;
} } node;
struct TESObjectREFR {
    NiVector3 position; void* parentCell=nullptr; bool loaded=true;
    NiNode* GetRefNiNode(){return loaded?&node:nullptr;}
} hull;
struct Player { NiVector3 position; float yaw=0; } player;
struct { bool boat=true; float exitSideOffset=210; } s_cfg;
bool s_aiDriving=false, playerSession=true;
float s_heading=0;
constexpr int LAYER_CAMERAPICK=35;
bool ProbeWaterHeight(NiVector3,void*,float& height){++waterQueries;height=68;return true;}
unsigned VehicleFilterInfo(TESObjectREFR*,int){return 0;}
bool ProbeGround(float,float,float,unsigned,float*,int*,void*,TESObjectREFR*,Player*){return false;}
void TeleportActor(Player* pc,NiVector3 position){++warps;pc->position=position;}
void SetAngleZ(Player* pc,float,float,float yaw){pc->yaw=yaw;}
template<class... T>void Log(const char*,T...){}
UInt32 s_hkProxyID=0x77;
unsigned chooses=0, watches=0;
bool moveSpot=false;
NiVector3 watched;
namespace ExitClearance {
    struct Ride { TESObjectREFR* ref; UInt32 proxyID; float heading; };
    NiVector3 Choose(const Ride& ride,const NiVector3& preferred){
        ++chooses; assert(ride.ref==&hull && ride.proxyID==s_hkProxyID && ride.heading==s_heading);
        return moveSpot?NiVector3{500,600,700}:preferred;
    }
    void Watch(const Ride& ride,const NiVector3& at){++watches; assert(ride.ref==&hull); watched=at;}
}
void Place(bool placeAtVehicle,const NiVector3* exitOverride=nullptr) {
    TESObjectREFR* vehicle=&hull;
    Player* pc=&player;
'''
tests = r'''
}
int main(){
    hull.position={70000,-90000,-2368};
    socket.m_transformWorld.translate={69950,-90080,-2253};
    s_heading=1.2f;
    Place(true);
    assert(warps==1 && lookups==1 && waterQueries==0);
    assert(player.position.x==69950 && player.position.y==-90080 && player.position.z==-2253);
    assert(player.yaw==s_heading);
    //the socket already contains the engine's rotated/scaled current world position
    socket.m_transformWorld.translate={120,340,510}; Place(true);
    assert(player.position.x==120 && player.position.z==510 && waterQueries==0);
    NiVector3 overridePoint={11,22,33}; Place(true,&overridePoint);
    assert(player.position.z==33 && lookups==2 && waterQueries==0);
    haveSocket=false; Place(true);
    assert(player.position.z==76 && waterQueries==1);
    haveSocket=true; hull.loaded=false; Place(true);
    assert(player.position.z==76 && waterQueries==2 && lookups==3 && chooses==0 && watches==0);
    hull.loaded=true; s_cfg.boat=false; Place(true);
    assert(player.position.z==-2348 && waterQueries==2 && lookups==3);
    assert(chooses==1 && watches==1 && watched.z==-2348);
    //the clearance pick is where the player lands and what the stuck watch keeps
    moveSpot=true; Place(true); moveSpot=false;
    assert(player.position.x==500 && player.position.z==700 && chooses==2 && watches==2 && watched.x==500);
    s_cfg.boat=true; playerSession=false; Place(true);
    assert(waterQueries==3 && lookups==3);
    s_cfg.boat=false; Place(true);
    assert(chooses==2 && watches==2);
    playerSession=true;
    unsigned before=warps; Place(false);
    assert(warps==before && chooses==2 && watches==2);
    puts("PASS: deck socket placement, current world transform, facing, explicit overrides, missing assets, car fallback and its clearance pick");
}
'''
with TemporaryDirectory(prefix="boat-deck-exit-") as tmp:
    cpp=Path(tmp)/"test.cpp"
    exe=Path(tmp)/"test"
    cpp.write_text(fixture+placement+tests)
    subprocess.run(["g++","-std=c++17","-O1","-fsanitize=undefined",str(cpp),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
