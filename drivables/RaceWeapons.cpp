#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameForms.h"
#include "nvse/nvse/SafeWrite.h"
#include "drivables/RaceWeapons.h"
#include "drivables/Log.h"
#include "dynamics/RaceCore.h"
#include <atomic>

namespace Drivables::RaceWeapons
{
	static std::atomic<UInt32> s_world{0};
	static std::atomic<UInt32> s_drivers[RaceCore::kRacers-1]{};
	static CallDetour s_fire[3], s_melee[10];
	static bool s_installed=false;
	static bool s_attempted=false;
	using Fire=void(__thiscall*)(TESForm*,TESObjectREFR*);
	using Melee=UInt32(__thiscall*)(Actor*,UInt8,UInt8);

	void Set(UInt32 world, const UInt32* driverBases, unsigned count)
	{
		s_world.store(0);
		for (unsigned i=0;i<RaceCore::kRacers-1;++i)
			s_drivers[i].store(driverBases && i<count ? driverBases[i] : 0);
		s_world.store(world);
	}

	bool Blocked(TESObjectREFR* ref)
	{
		UInt32 world=s_world.load();
		if (!world || !ref || !ref->IsActor()) return false;
		TESObjectCELL* cell=ref->parentCell;
		if (!cell || !cell->worldSpace || cell->worldSpace->refID!=world) return false;
		Actor* actor=(Actor*)ref;
		if (actor==PlayerCharacter::GetSingleton() || actor->isTeammate) return true;
		UInt32 base=actor->baseForm ? actor->baseForm->refID : 0;
		if (base) for (const auto& driver:s_drivers) if (driver.load()==base) return true;
		return false;
	}

	template<unsigned Site> static void __fastcall FireHook(TESForm* weapon, void*, TESObjectREFR* actor)
	{
		if (!Blocked(actor)) ((Fire)s_fire[Site].GetOverwrittenAddr())(weapon,actor);
	}
	template<unsigned Site> static UInt32 __fastcall MeleeHook(Actor* actor, void*, UInt8 power, UInt8 apply)
	{
		return Blocked(actor) ? 0 : ((Melee)s_melee[Site].GetOverwrittenAddr())(actor,power,apply);
	}

	bool InitHooks()
	{
		if (s_installed) return true;
		if (s_attempted) return false;
		s_attempted=true;
		const UInt32 fireSites[]={0x5DA5F8,0x87BA71,0x8BADE9};
		const UInt32 meleeSites[]={0x87C3EB,0x895C74,0x895C85,0x895C96,0x895DEC,
			0x895DFD,0x895E0E,0x8BAEDC,0x8BAEED,0x8BAEFE};
		const UInt32 fireHooks[]={(UInt32)FireHook<0>,(UInt32)FireHook<1>,(UInt32)FireHook<2>};
		const UInt32 meleeHooks[]={(UInt32)MeleeHook<0>,(UInt32)MeleeHook<1>,(UInt32)MeleeHook<2>,
			(UInt32)MeleeHook<3>,(UInt32)MeleeHook<4>,(UInt32)MeleeHook<5>,(UInt32)MeleeHook<6>,
			(UInt32)MeleeHook<7>,(UInt32)MeleeHook<8>,(UInt32)MeleeHook<9>};
		//preflight the entire set before changing any call; each site chains its own target.
		for (UInt32 site:fireSites) if (*(UInt8*)site!=0xE8) {
			Log("race rules: fire site %08X is not a call; racing unavailable",site); return false;
		}
		for (UInt32 site:meleeSites) if (*(UInt8*)site!=0xE8) {
			Log("race rules: melee site %08X is not a call; racing unavailable",site); return false;
		}
		unsigned fireCount=0, meleeCount=0;
		while (fireCount<3 && s_fire[fireCount].ReplaceCall(fireSites[fireCount],fireHooks[fireCount])) ++fireCount;
		if (fireCount==3)
			while (meleeCount<10 && s_melee[meleeCount].ReplaceCall(meleeSites[meleeCount],meleeHooks[meleeCount])) ++meleeCount;
		if (fireCount!=3 || meleeCount!=10) {
			for (unsigned i=0;i<fireCount;++i) WriteRelCall(fireSites[i],s_fire[i].GetOverwrittenAddr());
			for (unsigned i=0;i<meleeCount;++i) WriteRelCall(meleeSites[i],s_melee[i].GetOverwrittenAddr());
			Log("race rules: attack hook install failed and rolled back"); return false;
		}
		s_installed=true;
		Log("race rules: 3 fire and 10 melee call sites installed");
		return true;
	}
}
