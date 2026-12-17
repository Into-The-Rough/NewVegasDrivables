#define HORSE_PRESENCE_TEST
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <cstdint>
#include <cmath>
#include "../drivables/HorseExperiencePolicy.h"

using UInt32 = unsigned int;
using UInt8 = unsigned char;
struct NiVector3 { float x=0, y=0, z=0; };
struct TESForm {
	UInt32 refID = 0;
	bool actor = true;
	bool IsActor() { return actor; }
};
struct TESObjectCELL {
	void* worldSpace = nullptr;
	bool interior = false;
	bool IsInterior() { return interior; }
};
struct TESObjectREFR : TESForm {
	TESForm* baseForm = nullptr;
	TESObjectCELL* parentCell = nullptr;
	NiVector3 position;
	bool deleted = false, disabled = false, persistent = false, loaded = true;
	bool IsDeleted() { return deleted; }
	bool GetDisabled() { return disabled; }
	bool IsPersistent() { return persistent; }
	void* GetRefNiNode() { return loaded ? this : nullptr; }
};
struct Actor : TESObjectREFR {
	bool dead = false, combat = false, inWater = false, isSwimming = false;
	bool GetDead() { return dead; }
	bool IsInCombat(bool) { return combat; }
};
struct PlayerCharacter : Actor {
 bool pcInCombat=false;
	static PlayerCharacter* GetSingleton();
};
static PlayerCharacter player;
PlayerCharacter* PlayerCharacter::GetSingleton() { return &player; }
namespace Drivables {
	struct Config { bool horseMapMarker=true, horseGreetings=true, horseRecoverySounds=true; };
	Config s_cfgGlobal;
	static std::map<UInt32, TESForm*> forms;
	TESForm* LookupForm(UInt32 id) { auto f=forms.find(id); return f==forms.end()?nullptr:f->second; }
	UInt32 active=0, ridden=0, sounds=0;
	UInt32 GetPlayerVehicle() { return ridden; }
	bool VehicleBusy(UInt32) { return false; }
	bool HorsePettingActive(UInt32) { return false; }
	void PlayOneShotVol(const char*, float, const NiVector3*) { ++sounds; }
	namespace HorseAppearance { bool IsBase(UInt32 id) { return id==42; } }
	bool IsLivingMountActor(TESObjectREFR* ref) { return ref && ((Actor*)ref)->baseForm && HorseAppearance::IsBase(((Actor*)ref)->baseForm->refID); }
	namespace HorseSocial { unsigned updates=0, resets=0; void Update(float,bool){++updates;} void Reset(){++resets;} }
	namespace HorseCamp {void Reset(){}}
	namespace HorseStandingGround {void Reset(){}}
	namespace HorseLantern {
		void Reset() {}
	}
	namespace HorseJourney {void Pause(){}}
	namespace HorseMovementTrace { void Update(float, bool) {} void Reset() {} }
	namespace HorseCrap { bool Busy(UInt32) { return false; } }
	namespace MapIcons {
		UInt32 horse = 0, sets = 0;
		void SetHorse(UInt32 refID)
		{
			horse = refID;
			++sets;
		}
	}
	namespace HorseOwnership {
		UInt32 ActiveHorseRefID() { return active; }
		bool IsOwned(TESObjectREFR*) { return true; }
		HorseExperiencePolicy::State Experience(UInt32) { auto s=HorseExperiencePolicy::Generate(1); s.bond=5000; return s; }
	}
}
void Log(const char*, ...) {}
#include "../drivables/HorsePresence.cpp"
static void Tick(float seconds=0.3f) {
	for (int i=0; i<static_cast<int>(seconds*10+0.5f); ++i) Drivables::HorsePresence::Update(0.1f,true);
}
int main() {
	using namespace Drivables;
	TESForm base; base.refID=42;
	TESObjectCELL cell; player.parentCell=&cell;
	Actor first, second; first.refID=101; second.refID=102;
	first.baseForm=second.baseForm=&base;
	first.parentCell=second.parentCell=&cell;
	forms[101]=&first; forms[102]=&second;
	active = 101;
	Tick();
	assert(MapIcons::horse == 101 && !first.persistent);
	active = 102;
	Tick();
	assert(MapIcons::horse == 102);
	s_cfgGlobal.horseMapMarker = false;
	Tick();
	assert(MapIcons::horse == 0);
	s_cfgGlobal.horseMapMarker = true;
	active = 101;
	Tick();
	assert(MapIcons::horse == 101);
	first.loaded = false;
	Tick();
	assert(MapIcons::horse == 101);
	first.dead = true;
	Tick();
	assert(MapIcons::horse == 0);
	first.dead = false;
	first.loaded = true;
	Tick();
	assert(MapIcons::horse == 101);
	first.disabled = true;
	Tick();
	assert(MapIcons::horse == 0);
	first.disabled = false;
	ridden = 101;
	Tick();
	assert(MapIcons::horse == 0);
	ridden = 0;
	Tick();
	assert(MapIcons::horse == 101);
	HorsePresence::Reset();
	assert(MapIcons::horse == 0);
	Tick();
	assert(MapIcons::horse == 101);
	unsigned before = MapIcons::sets;
	for (int i=0;i<100;++i) HorsePresence::Update(0.1f,false);
	assert(MapIcons::sets == before);
	TESForm notHorse;
	notHorse.refID = 7;
	first.baseForm = &notHorse;
	Tick();
	assert(MapIcons::horse == 0);
	first.baseForm = &base;
	Actor* temporary=new Actor; temporary->refID=103; temporary->baseForm=&base; temporary->parentCell=&cell;
	forms[103] = temporary;
	active = 103;
	Tick();
	assert(MapIcons::horse == 103);
	forms.erase(103);
	delete temporary;
	Tick();
	assert(MapIcons::horse == 0);
	unsigned social=HorseSocial::updates;
	HorsePresence::Update(.1f,false); assert(HorseSocial::updates==social);
	HorsePresence::Update(.1f,true); assert(HorseSocial::updates==social+1);
	unsigned resets=HorseSocial::resets; HorsePresence::Reset(); assert(HorseSocial::resets==resets+1);
	puts("horse presence: map icon visibility, deletion, reset and social lifecycle passed");
}
