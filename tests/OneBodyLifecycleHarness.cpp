#include "../drivables/OneBodyPolicy.h"
#include <cassert>
#include <cstdio>
#include <map>
#include <set>
#include <cmath>

using UInt8 = unsigned char;
using UInt32 = unsigned;
struct NiVector3 { float x=0,y=0,z=0; };
struct TESForm { UInt32 refID=0x500; };
struct TESObjectREFR {
	UInt32 refID=7;
	TESForm base;
	TESForm* baseForm=&base;
	bool actor=false;
	bool disabled=false, deleted=false;
	NiVector3 position;
	bool IsActor() { return actor; }
	bool GetDisabled() { return disabled; }
	bool IsDeleted() { return deleted; }
};
struct GearState {};
namespace OneBodyPolicy = Drivables::OneBodyPolicy;
struct Config { bool road=true; float hullHealth=100; };
namespace RestingVehicle { static bool Eligible(const Config& c) { return c.road; } }
static Config profile;
static bool hasProfile=true;
static UInt32 s_baseProfile=1;
static UInt32 ProfileFormForRef(TESObjectREFR*) { return hasProfile ? s_baseProfile : 0; }
static Config* ProfileForForm(UInt32) { return &profile; }
static void Log(const char*, ...) {}
static constexpr float kMaxHealth=100;
#include <OneBodyHullState.inc>
static std::map<UInt32,HullState> s_hulls;
static std::set<UInt32> s_pendingCfg;
#include <OneBodyHealthImplementation.inc>
#include <OneBodyAdoptImplementation.inc>
static UInt32 ProfileFormForHullBase(UInt32) { return s_baseProfile; }
static unsigned s_forgotten=0;
static void ForgetHull(UInt32 id) { ++s_forgotten; s_hulls.erase(id); s_pendingCfg.erase(id); }
#include <OneBodyEnsureImplementation.inc>

int main()
{
	TESObjectREFR car;
	profile.hullHealth=16000;
	assert(AdoptHull(&car) && s_hulls.at(7).hp==16000);
	assert(s_hulls.at(7).groundOnConfigure && s_pendingCfg.count(7));
	//configuration must request grounding even if it runs before the periodic audit
	assert(s_hulls.at(7).configuredBody==nullptr && !s_hulls.at(7).datumPending);
	profile.road=false; car.refID=8;
	assert(AdoptHull(&car) && !s_hulls.at(8).groundOnConfigure);
	hasProfile=false; car.refID=9;
	assert(!AdoptHull(&car) && !s_hulls.count(9));
	hasProfile=true; car.actor=true;
	assert(!AdoptHull(&car));
	car.actor=false; car.disabled=true;
	assert(!AdoptHull(&car) && !s_hulls.count(9) && !s_pendingCfg.count(9));
	car.disabled=false; car.deleted=true;
	assert(!AdoptHull(&car) && !s_hulls.count(9));
	car.deleted=false;
	assert(AdoptHull(&car));
	assert(!AdoptHull(nullptr));
	TESObjectREFR recycled; recycled.refID=20;
	assert(EnsureHull(&recycled) && s_hulls.at(20).profileForm==1 && !s_forgotten);
	assert(EnsureHull(&recycled) && !s_forgotten);
	//a deleted hull's id handed to a different vehicle drops the old record and adopts the new base
	s_baseProfile=2;
	assert(EnsureHull(&recycled) && s_forgotten==1 && s_hulls.at(20).profileForm==2);
	s_baseProfile=0;
	assert(EnsureHull(&recycled) && s_forgotten==1 && s_hulls.at(20).profileForm==2);
	assert(!EnsureHull(nullptr));
	std::puts("fresh road adoption always grounds; non-road and invalid references retain their contracts; recycled hull ids re-adopt their new base");
}
