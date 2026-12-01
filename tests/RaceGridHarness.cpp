#define RACE_GRID_TEST
#include <cassert>
#include <cmath>
#include <functional>
#include <cstdio>
struct NiVector3 {float x=0,y=0,z=0;};
struct TESObjectREFR {unsigned id=7;NiVector3 position;};
struct PlayerCharacter:TESObjectREFR {static PlayerCharacter* GetSingleton();} player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
namespace Drivables {
struct Session {bool driveActive=true;unsigned vehicle=7;struct{unsigned phase=0;}transition;
 struct{float prevSpeedCmd=150;}planarMotion;float heading=1,alpha=1,prevZ=1,bodyZ=1;} s_playerSession,other;
Session* s_cur=&other;
#define s_heading s_cur->heading
#define s_fAlpha s_cur->alpha
#define s_prevVehZ s_cur->prevZ
#define s_fBodyZ s_cur->bodyZ
struct BankScope {Session* before;BankScope(Session* p):before(s_cur){s_cur=p;}~BankScope(){s_cur=before;}};
TESObjectREFR hull;bool available=true,placed=true;unsigned moves=0,resets=0,velocities=0,seeds=0,camera=0;
NiVector3 destination,seed;float yaw=0;std::function<void()> callback;
unsigned GetPlayerVehicle(){return s_playerSession.vehicle;}
TESObjectREFR* ResolveVehicleRef(){return available?&hull:nullptr;}
void MoveToRef(TESObjectREFR* ref,TESObjectREFR* target,float x,float y,float z){assert(target==&player);ref->position={target->position.x+x,target->position.y+y,target->position.z+z};}
namespace OneBody {bool Relocate(TESObjectREFR*,const NiVector3& p,float h){++moves;destination=p;yaw=h;
 if(callback){auto work=callback;callback=nullptr;work();}return placed;}}
void ResetDriveCommonState(TESObjectREFR* r){assert(r==&hull&&s_cur==&s_playerSession);++resets;}
void ResetDriveVelocity(){assert(resets);++velocities;}
void SeedDriveTracking(const NiVector3& p){assert(velocities);seed=p;++seeds;}
namespace DrivingCameraMotion {
 void SetTrajectory(float h,bool t){assert(h==yaw&&!t);++camera;}
 void ResetDirector(){++camera;}void ResetInitialization(){++camera;}
}
template<class...T>void Log(const char*,T...){}
}
#include "drivables/RaceGrid.cpp"
using namespace Drivables;
void reset(){s_playerSession={};available=placed=true;moves=resets=velocities=seeds=camera=0;callback=nullptr;s_cur=&other;}
int main(){
 reset();assert(RaceGrid::PlacePlayer(7,{100,200,300},2.5f));
 assert(moves==1&&resets==1&&velocities==1&&seeds==1&&camera==3&&s_cur==&other);
 assert(destination.x==100&&seed.z==300&&s_playerSession.heading==2.5f&&s_playerSession.alpha==2.5f);
 assert(s_playerSession.prevZ==300&&s_playerSession.bodyZ==300&&!s_playerSession.planarMotion.prevSpeedCmd);
 reset();placed=false;assert(!RaceGrid::PlacePlayer(7,{},0)&&!resets&&s_cur==&other);
 reset();s_playerSession.transition.phase=1;assert(!RaceGrid::PlacePlayer(7,{},0)&&!moves);
 reset();s_playerSession.driveActive=false;assert(!RaceGrid::PlacePlayer(7,{},0)&&!moves);
 reset();s_playerSession.vehicle=8;assert(!RaceGrid::PlacePlayer(7,{},0)&&!moves);
 reset();available=false;assert(!RaceGrid::PlacePlayer(7,{},0)&&!moves);
 reset();callback=[]{available=false;};assert(!RaceGrid::PlacePlayer(7,{},0)&&!resets&&s_cur==&other);
 reset();callback=[]{s_playerSession.vehicle=8;};assert(!RaceGrid::PlacePlayer(7,{},0)&&!resets);
 puts("PASS live grid relocation: heading, velocity, tracking, camera, readiness, native failure and callback invalidation");
}
