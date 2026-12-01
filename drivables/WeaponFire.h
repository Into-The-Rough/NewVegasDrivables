#pragma once

class Actor;
class TESForm;
class TESObjectWEAP;
struct NiVector3;

//one round through the engine's own FireWeaponMain on behalf of an actor whose gun the engine is not firing: the fire
//node or the actor's angles aimed for the call, the report and the combat ai gunshot record the call leaves out
namespace Drivables::WeaponFire {
	struct Options {
		//the process weapon and ammo entries are nulled across the call, no round is spent and nothing reloads
		bool spare = false;
		bool silenced = false, suppressed = false;
		//runs right after the round is queued for the gunfire hooks, before the aim is restored
		void (*fired)(unsigned weaponID) = nullptr;
		unsigned firedWeaponID = 0;
	};

	//guns only, thrown types 10..13 take the magic node path inside 0x523150
	bool GunUsable(TESForm* form);
	//a null muzzle or direction fires along the gun's own node or angles, false when the race withholds the shot
	bool Fire(Actor* shooter, TESObjectWEAP* weapon, const NiVector3* muzzle, const NiVector3* direction,
		const Options& options);
}
