#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "ExplosionDamage.h"
#include "ExplosionDamageAccess.h"
#include "Config.h"
#include "OneBody.h"
#include "VehicleFlameAccess.h"
#include "VehicleFlames.h"
#include "RaceDynamite.h"
#include "HavokBodyApi.h"
#include "SceneApi.h"
#include "dynamics/HavokBody.h"
#include "VehicleDamageFx.h"
#include "ShipWeapons.h"
#include "RideApi.h"
#include "Log.h"
#include <cmath>

namespace Drivables::ExplosionDamage
{
	constexpr UInt32 kIncineratorFireBurst = 0x001519F0;
	static UInt32 s_mainThreadId = 0;
	typedef void(__thiscall* ApplyDamageFn)(Explosion*);
	static ApplyDamageFn s_originalApplyDamage = nullptr;
	static CallDetour s_applyDamageDetour;
	static UInt32 s_logs = 0;

	template<class Visitor>
	static void VisitKnownVehicleIDs(Visitor visit)
	{
		VehicleFlameAccess::VisitKnown([](UInt32 id, void* context) {
			(*static_cast<Visitor*>(context))(id);
		}, &visit);
	}

	//a blast that would kill a motorised car leaves it at a point of health,
	//alight, with a staggered cook-off so a car park ripples instead of going up
	//in one frame. detonating profiles and non motorised hulls die outright
	static void Damage(TESObjectREFR* veh, float damage, UInt32 now)
	{
		UInt32 refID = veh->refID;
		float before = OneBody::Health(refID);
		if (!(before > 0) || !(damage > 0)) return;
		Config* profile = ProfileForVehicle(veh);
		bool detonate = profile && profile->detonatesOnShot;
		bool burnable = profile && profile->damageFx && IsMotorized(*profile);
		if (detonate) damage = before;
		if (damage >= before && burnable && !detonate
			&& !VehicleFlames::UsesCriticalFire(*profile)) {
			OneBody::Damage(refID, before - 1.0f);
			VehicleFlames::IgniteBlast(refID, now);
			return;
		}
		OneBody::Damage(refID, damage);
	}

	//bump releases the keyframed hull to dynamic and its settle re-parks it, the
	//shove itself is a launch velocity in game units like the hood and door props
	static void Push(TESObjectREFR* veh, const NiVector3& origin, float launch)
	{
		UInt32 refID = veh->refID;
		if (AnySessionDriving(refID) || !OneBody::Bump(refID, launch)) return;
		UInt8* worldObj = nullptr;
		NiAVObject* root = nullptr;
		auto body = (hkpRigidBody*)HkResolveBody(veh, &worldObj, &root);
		if (!body || !worldObj) return;
		float massInv = body->motion.bodyMassInv;
		if (!(massInv > 0)) return;
		float mass = 1.0f / massInv;
		float direction[3];
		if (!VehicleDamageFx::BlastDirection(veh->position.x - origin.x,
			veh->position.y - origin.y, veh->position.z + 60.0f - origin.z,
			VehicleDamageFx::kBlastLift, direction))
			return;
		float scale = mass * HavokBody::kVelScale * s_hkImpScale;
		body->UpdateMotion();
		__declspec(align(16)) float impulse[4] = { direction[0] * launch * scale,
			direction[1] * launch * scale, direction[2] * launch * scale, 0 };
		ThisCall<void>(kFunc_ApplyLinearImpulse, worldObj, &impulse);
		//roll away from the blast about the horizontal axis square to the push
		float spin = mass * launch * HavokBody::kVelScale * VehicleDamageFx::kBlastSpinLever;
		__declspec(align(16)) float angular[4] = { -direction[1] * spin,
			direction[0] * spin, 0, 0 };
		ThisCall<void>(0x9B0CF0, worldObj, &angular);	//wrapper ret 4, activates body then calls motion vtbl+0x54
	}

	//0x9afaa5 passes ecx only; captured original is thiscall with a plain ret
	static void __fastcall ApplyDamageHook(Explosion* explosion, void*)
	{
		UInt32 explosionID=explosion ? explosion->refID : 0;
		Dynamite::ApplyExplosion(explosion,s_originalApplyDamage);
		if (!explosionID || GetCurrentThreadId() != s_mainThreadId) return;
		TESForm* live=LookupForm(explosionID);
		if (!live || !live->GetIsReference() || !((TESObjectREFR*)live)->IsExplosion()) return;
		explosion=(Explosion*)live;
		TESForm* baseForm = explosion->baseForm;
		if (!baseForm || baseForm->typeID != kFormType_BGSExplosion
			|| baseForm->refID == kIncineratorFireBurst)
			return;
		BGSExplosion* base = (BGSExplosion*)baseForm;
		float radius = explosion->radius;
		if (!std::isfinite(radius) || !(radius > 0)) return;
		float damage = explosion->unk100;
		if (damage < 0) damage = ThisCall<float>(0x9B0F80, explosion);	//thiscall, st0 result cached at +0x100, plain ret
		NiVector3 origin = explosion->position;
		UInt32 now = GetTickCount();
		struct Hit { UInt32 refID; float distance; float falloff; };
		Hit hits[32];
		UInt32 count = 0;
		VisitKnownVehicleIDs([&](UInt32 refID) {
			if (!refID || count == 32) return;
			for (UInt32 i = 0; i < count; i++)
				if (hits[i].refID == refID) return;
			TESForm* form = LookupForm(refID);
			TESObjectREFR* veh = form && form->typeID == kFormType_TESObjectREFR
				? (TESObjectREFR*)form : nullptr;
			if (!veh || !veh->parentCell || veh->GetDisabled() || veh->IsActor()
				|| !OneBody::IsHull(refID))
				return;
			if (ShipWeapons::FlareAbsorbs(origin, refID)) {
				Log("blast: %08X spared, the flare took it", refID);
				return;
			}
			float dx = veh->position.x - origin.x, dy = veh->position.y - origin.y,
				dz = veh->position.z + 60.0f - origin.z;
			float distance = sqrtf(dx * dx + dy * dy + dz * dz);
			float falloff = VehicleDamageFx::BlastFalloff(distance, radius);
			if (!(falloff > 0)) return;
			hits[count++] = { refID, distance, falloff };
		});
		for (UInt32 i = 0; i < count; i++) {
			TESForm* form = LookupForm(hits[i].refID);
			TESObjectREFR* veh = form && form->typeID == kFormType_TESObjectREFR
				? (TESObjectREFR*)form : nullptr;
			if (!veh) continue;
			if (Dynamite::BlastBlocked(explosion,hits[i].refID)) continue;
			float dmg = ExplosionDamageAccess::DamageEnabled()
				? VehicleDamageFx::BlastDamage(damage, hits[i].falloff,
					ExplosionDamageAccess::DamageMultiplier())
				: 0;
			float launch = VehicleDamageFx::BlastLaunch(base->force, hits[i].falloff);
			s_logs++;
			if (s_logs <= 60 || (s_logs % 50) == 0)
				Log("blast: %08X by %08X d %.0f/%.0f falloff %.2f dmg %.1f launch %.0f hp %.0f",
					hits[i].refID, baseForm->refID, hits[i].distance, radius,
					hits[i].falloff, dmg, launch, OneBody::Health(hits[i].refID));
			if (dmg > 0) Damage(veh, dmg, now);
			if (launch > 0) Push(veh, origin, launch);
		}
		ExplosionDamageAccess::FrightenRiddenMounts(origin, radius);
	}

	void InitHooks(UInt32 mainThread)
	{
		s_mainThreadId = mainThread;
		if (s_applyDamageDetour.ReplaceCall(0x9AFAA5, (UInt32)ApplyDamageHook)) {
			s_originalApplyDamage =
				(ApplyDamageFn)s_applyDamageDetour.GetOverwrittenAddr();
			Log("explosion damage hook installed (chained %08X)",
				(UInt32)s_originalApplyDamage);
		}
		else Log("explosion damage site invalid, skipped");
	}
}
