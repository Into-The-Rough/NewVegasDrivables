#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "drivables/HorseGunfire.h"
#include "drivables/RaceWeapons.h"
#include "drivables/WeaponFire.h"
#include <cmath>

namespace Drivables::WeaponFire {
	bool GunUsable(TESForm* form)
	{
		if (!form || form->typeID != kFormType_TESObjectWEAP) return false;
		TESObjectWEAP* weap = (TESObjectWEAP*)form;
		if (weap->eWeaponType < TESObjectWEAP::kWeapType_OneHandPistol
			|| weap->eWeaponType > TESObjectWEAP::kWeapType_TwoHandLauncher) return false;
		return weap->projectile != nullptr;
	}

	bool Fire(Actor* shooter, TESObjectWEAP* weap, const NiVector3* muzzle, const NiVector3* direction,
		const Options& options)
	{
		if (!shooter || !weap || RaceWeapons::Blocked(shooter)) return false;
		bool aimed = muzzle && direction;
		NiNode* fireNode = shooter->GetProjectileNode();
		//jip FireWeaponEx recipe: process fields 0x114/0x118, only middle high processes carry them
		MiddleHighProcess* proc = (MiddleHighProcess*)shooter->baseProcess;
		ContChangesEntry* savedWeapInfo = nullptr;
		ContChangesEntry* savedAmmoInfo = nullptr;
		if (options.spare) {
			savedWeapInfo = proc->weaponInfo;
			savedAmmoInfo = proc->ammoInfo;
			proc->weaponInfo = nullptr;
			proc->ammoInfo = nullptr;
		}
		NiVector3 savedPos = shooter->position;
		float savedRotX = shooter->rotation.x, savedRotZ = shooter->rotation.z;
		NiVector3 savedNodePos;
		NiMatrix33 savedNodeRot;
		if (aimed && fireNode) {
			const NiVector3& dir = *direction;
			savedNodePos = fireNode->m_transformWorld.translate;
			savedNodeRot = fireNode->m_transformWorld.rotate;
			//orthonormal basis with column 1 = dir, the 0xA59400 extraction reads it back
			NiVector3 r = {dir.y, -dir.x, 0};
			float rl = sqrtf(r.x * r.x + r.y * r.y);
			if (rl > 0.0001f) {
				r.x /= rl;
				r.y /= rl;
			} else {
				r = {1, 0, 0};
			}
			NiVector3 u = {r.y * dir.z, -r.x * dir.z, r.x * dir.y - r.y * dir.x};
			NiMatrix33& mat = fireNode->m_transformWorld.rotate;
			mat.cr[0][0] = r.x;
			mat.cr[0][1] = dir.x;
			mat.cr[0][2] = u.x;
			mat.cr[1][0] = r.y;
			mat.cr[1][1] = dir.y;
			mat.cr[1][2] = u.y;
			mat.cr[2][0] = r.z;
			mat.cr[2][1] = dir.z;
			mat.cr[2][2] = u.z;
			fireNode->m_transformWorld.translate = *muzzle;
		} else if (aimed) {
			//the no-node path in 0x523150 spawns at actor position + 96z along actor angles
			shooter->rotation.x = -asinf(direction->z);
			shooter->rotation.z = atan2f(direction->x, direction->y);
			shooter->position = {muzzle->x, muzzle->y, muzzle->z - 96.0f};
		}
		UInt32 gunfireActorID = shooter->refID, gunfireWeaponID = weap->refID;
		UInt32 gunfireGeneration = HorseGunfire::Generation();
		((void(__thiscall*)(TESForm*, TESObjectREFR*))0x523150)(weap, shooter); //FireWeaponMain
		HorseGunfire::Queue(gunfireActorID, gunfireWeaponID, gunfireGeneration);
		if (options.fired) options.fired(options.firedWeaponID);
		if (aimed && fireNode) {
			fireNode->m_transformWorld.translate = savedNodePos;
			fireNode->m_transformWorld.rotate = savedNodeRot;
		} else if (aimed) {
			shooter->position = savedPos;
			shooter->rotation.x = savedRotX;
			shooter->rotation.z = savedRotZ;
		}
		//a fire event handler may have re-equipped mid-call, only restore untouched slots
		if (options.spare) {
			if (!proc->weaponInfo) proc->weaponInfo = savedWeapInfo;
			if (!proc->ammoInfo) proc->ammoInfo = savedAmmoInfo;
		}
		//0x523150 only plays the gun report when it has a fire node
		if (!fireNode)
			((void(__cdecl*)(TESObjectWEAP*, TESObjectREFR*, void*, bool))0x83AC30)(weap, shooter, nullptr, true);
		//gunshot record for nearby combat ai, 0x525620 weapon sound level, 0x8BC240 stores it
		UInt32 level = ((UInt32(__thiscall*)(TESObjectWEAP*, UInt8, UInt8))0x525620)(weap, options.silenced,
			options.suppressed);
		((void(__thiscall*)(Actor*, UInt32))0x8BC240)(shooter, level);
		return true;
	}
}
