#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/nvse/SafeWrite.h"
#include "RiderMelee.h"
#include "RiderMeleeAccess.h"
#include "SessionLimits.h"
#include "SceneApi.h"
#include "SceneQueries.h"
#include "ProjectileImpactAccess.h"
#include "VehicleFlameAccess.h"
#include "VehicleCombat.h"
#include "OneBody.h"
#include "Bumpers.h"
#include "Boots.h"
#include "RearLights.h"
#include "BodyDeformation.h"
#include "ParkedKickFx.h"
#include "Log.h"
#include <cmath>

namespace Drivables::RiderMelee
{
	typedef Actor* (__cdecl* FacingTargetFn)(Actor*, float);
	typedef Actor* (__thiscall* MeleeTargetFn)(Actor*);
	static FacingTargetFn s_originalFacingTarget = nullptr;
	static MeleeTargetFn s_originalMeleeTarget = nullptr;
	static CallDetour s_facingTargetDetour;
	static CallDetour s_meleeTargetDetour;
	static UInt32 s_logs = 0;
	static UInt32 s_hullRangeLogs = 0;

	static bool AttackOrigin(PlayerCharacter* pc, NiVector3& out)
	{
		if (!pc) return false;
		NiNode* node = nullptr;
		if (pc->baseProcess)
			node = pc->baseProcess->GetWeaponNode(pc->GetBipedAnim());
		if (!node) node = pc->GetProjectileNode();
		if (node) {
			const NiVector3& world = node->m_transformWorld.translate;
			float dx = world.x - pc->position.x, dy = world.y - pc->position.y,
				dz = world.z - pc->position.z;
			if (std::isfinite(world.x) && std::isfinite(world.y) && std::isfinite(world.z)
				&& dx * dx + dy * dy + dz * dz < 512.0f * 512.0f) {
				out = pc->position;
				out.z = world.z;
				return true;
			}
		}
		float height = pc->cvOwner.GetHeight();
		if (!std::isfinite(height) || height < 20.0f || height > 300.0f) height = 120.0f;
		out = pc->position;
		out.z += height * 0.6f;
		return true;
	}

	static TESObjectREFR* HullAtAim(PlayerCharacter* pc, float reach,
		NiVector3& contact, Bumpers::Shot& bumper, Boots::Shot& boot, RearLights::Shot* rearLamp = nullptr,
		BodyDeformation::MeleeHit* body = nullptr)
	{
		if (body) *body={};
		if (!pc || !std::isfinite(reach) || reach <= 0 || reach > 4096.0f)
			return nullptr;
		NiVector3 rayOrigin, rayDirection;
		if (!CameraAimRay(rayOrigin, rayDirection)) return nullptr;
		float length = sqrtf(rayDirection.x * rayDirection.x
			+ rayDirection.y * rayDirection.y + rayDirection.z * rayDirection.z);
		if (!(length > 0.001f) || !std::isfinite(length)) return nullptr;
		rayDirection.x /= length;
		rayDirection.y /= length;
		rayDirection.z /= length;
		NiVector3 rayEnd = { rayOrigin.x + rayDirection.x * 4096.0f,
			rayOrigin.y + rayDirection.y * 4096.0f,
			rayOrigin.z + rayDirection.z * 4096.0f };
		UInt32 filterInfo = 37;
		((UInt32*(__thiscall*)(Actor*, UInt32*))kAddr_GetActorFilterInfo)(pc,
			&filterInfo);
		filterInfo = (filterInfo & 0xFFFF0000) | 37;
		float fraction = 1.0f;
		TESObjectREFR* owner = nullptr;
		bool hit = SceneQueries::ProbeRay({},
			{ rayOrigin, rayEnd, filterInfo, false }, { &fraction, nullptr, &owner });
		if (!hit) { fraction = 1; owner = nullptr; }
		if (!std::isfinite(fraction) || fraction < 0 || fraction > 1) return nullptr;
		contact = { rayOrigin.x + (rayEnd.x - rayOrigin.x) * fraction,
			rayOrigin.y + (rayEnd.y - rayOrigin.y) * fraction,
			rayOrigin.z + (rayEnd.z - rayOrigin.z) * fraction };
		NiVector3 attackOrigin;
		if (!AttackOrigin(pc, attackOrigin)) return nullptr;
		float dx = contact.x - attackOrigin.x, dy = contact.y - attackOrigin.y,
			dz = contact.z - attackOrigin.z;
		//the contact is already on the hull surface, so only attacker radius remains
		float radius = pc->cvOwner.GetRadius();
		if (!std::isfinite(radius) || radius < 0 || radius > 64.0f) radius = 24.0f;
		float limit = reach + radius;
		NiVector3 nativeEnd = contact, bumperContact = contact, bootContact = contact;
		bumper = Bumpers::CaptureMelee(owner, rayOrigin, nativeEnd, attackOrigin, limit, bumperContact);
		boot = Boots::CaptureMelee(owner, rayOrigin, nativeEnd, attackOrigin, limit, bootContact);
		NiVector3 lampContact = contact;
		auto lamp = RearLights::CaptureMelee(owner, rayOrigin, nativeEnd, attackOrigin, limit, lampContact);
		if (rearLamp) *rearLamp = {};
		if (rearLamp && lamp.refID && (!bumper.refID || lamp.distance < bumper.distance)
			&& (!boot.refID || lamp.distance < boot.distance)) {
			*rearLamp = lamp; bumper = {}; boot = {}; contact = lampContact;
			TESForm* form = LookupForm(lamp.refID);
			return form && form->typeID == kFormType_TESObjectREFR ? (TESObjectREFR*)form : nullptr;
		}
		if (boot.refID && (!bumper.refID || boot.distance < bumper.distance)) {
			bumper = {}; contact = bootContact;
			TESForm* form = LookupForm(boot.refID);
			return form && form->typeID == kFormType_TESObjectREFR ? (TESObjectREFR*)form : nullptr;
		}
		boot = {};
		if (bumper.refID) {
			contact = bumperContact;
			TESForm* form = LookupForm(bumper.refID);
			return form && form->typeID == kFormType_TESObjectREFR ? (TESObjectREFR*)form : nullptr;
		}
		if (!owner || !OneBody::IsHull(owner->refID)) return nullptr;
		float distanceSq = dx * dx + dy * dy + dz * dz;
		if (!std::isfinite(distanceSq) || distanceSq > limit * limit) {
			s_hullRangeLogs++;
			if (s_hullRangeLogs <= 20)
				Log("melee: hull %08X out of reach %.0f > %.0f",
					owner->refID, sqrtf(distanceSq), limit);
			return nullptr;
		}
		if (body) *body=BodyDeformation::CaptureMelee(owner,rayOrigin,nativeEnd,attackOrigin,limit);
		return owner;
	}

	static void HitHull(PlayerCharacter* pc, TESObjectREFR* hull,
		const NiVector3& contact, Bumpers::Shot bumper, Boots::Shot boot, RearLights::Shot rearLamp = {},
		BodyDeformation::MeleeHit body = {})
	{
		static bool busy = false;
		if (busy) return;
		struct Guard { bool& busy; Guard(bool& b) : busy(b) { busy = true; } ~Guard() { busy = false; } } guard(busy);
		UInt32 hullID = hull->refID;
		UInt32 baseID = hull->baseForm ? hull->baseForm->refID : 0;
		float damage = CombatHullMeleeDamage(hull, pc, &bumper.damage);
		BodyDeformation::QueueMelee(body,bumper.damage);
		boot.damage = bumper.damage;
		rearLamp.damage = bumper.damage;
		if (rearLamp.refID && rearLamp.damage > 0) RearLights::ApplyShot(rearLamp,"melee");
		if (boot.refID && boot.damage > 0) Boots::ApplyShot(boot,true);
		if (bumper.refID && bumper.damage > 0) Bumpers::ApplyMelee(bumper);
		TESForm* form = LookupForm(hullID);
		if (!form || form->typeID != kFormType_TESObjectREFR) return;
		hull = (TESObjectREFR*)form;
		if (hull->IsDeleted() || hull->GetDisabled() || !hull->baseForm
			|| hull->baseForm->refID != baseID || !OneBody::IsHull(hullID)) return;
		if (!(damage > 0)) return;
		float strength = ParkedKickFx::Strength(damage);
		ParkedKickFx::Hit(hull, contact, strength);
		ExposedEngineFx::Impact(hull, contact, strength);
	}

	static Actor* RiderInReach(PlayerCharacter* pc, float reach)
	{
		Actor* best = nullptr;
		float bestD2 = 0;
		float yaw = pc->rotation.z;
		float fx = sinf(yaw), fy = cosf(yaw);
		for (UInt32 i = 0; i < kMaxAiSessions; i++) {
			RiderMeleeAccess::Occupant occupant;
			if (!RiderMeleeAccess::ReadOccupant(i, occupant)) continue;
			TESForm* form = LookupForm(occupant.vehicleID);
			TESObjectREFR* veh = form && form->typeID == kFormType_TESObjectREFR
				? (TESObjectREFR*)form : nullptr;
			if (!veh || !veh->parentCell) continue;
			TESForm* riderForm = LookupForm(occupant.riderID);
			if (!riderForm || !riderForm->IsActor()) continue;
			Actor* rider = (Actor*)riderForm;
			if (rider->GetDead() || !rider->baseProcess) continue;
			auto seat = RiderMeleeAccess::ReadSeat(i);
			float sx = veh->position.x + sinf(seat.heading) * seat.forwardOffset;
			float sy = veh->position.y + cosf(seat.heading) * seat.forwardOffset;
			float sz = veh->position.z + seat.heightOffset;
			float dx = sx - pc->position.x, dy = sy - pc->position.y,
				dz = sz - pc->position.z;
			float flat2 = dx * dx + dy * dy;
			float limit = reach + 40.0f;
			if (flat2 > limit * limit || dz > 220.0f || dz < -120.0f) continue;
			float flat = sqrtf(flat2);
			if (flat > 1.0f && (dx * fx + dy * fy) / flat < 0.5f) continue;
			if (!best || flat2 < bestD2) { best = rider; bestD2 = flat2; }
		}
		return best;
	}

	struct HitContext {
		Actor* attacker;
		float reach=0;
		bool captured=false,occupied=false;
	};
	static HitContext* s_hitContext = nullptr;

	static Actor* __cdecl FacingTargetHook(Actor* attacker, float reach)
	{
		Actor* target = s_originalFacingTarget(attacker, reach);
		if (!attacker || attacker != (Actor*)PlayerCharacter::GetSingleton()
			|| !RiderMeleeAccess::IsMainThread() || RiderMeleeAccess::PlayerDriving()
			|| !std::isfinite(reach))
			return target;
		Actor* rider = target ? nullptr : RiderInReach((PlayerCharacter*)attacker, reach);
		if (rider) {
			s_logs++;
			if (s_logs <= 40 || (s_logs % 50) == 0)
				Log("melee: rider %08X within reach %.0f", rider->refID, reach);
		}
		if (s_hitContext && s_hitContext->attacker == attacker && !s_hitContext->captured) {
			s_hitContext->reach=reach;
			s_hitContext->occupied=target || rider;
			s_hitContext->captured=true;
		}
		return target ? target : rider;
	}

	static Actor* __fastcall MeleeTargetHook(Actor* attacker, void*)
	{
		if (!attacker || attacker != (Actor*)PlayerCharacter::GetSingleton()
			|| !RiderMeleeAccess::IsMainThread() || RiderMeleeAccess::PlayerDriving() || s_hitContext)
			return s_originalMeleeTarget(attacker);
		//target prediction also calls GetMeleeHitTarget; only this animation-hit call may damage cars
		HitContext context{attacker};
		s_hitContext=&context;
		struct Reset { ~Reset() { s_hitContext=nullptr; } } reset;
		Actor* target=s_originalMeleeTarget(attacker);
		PlayerCharacter* pc=PlayerCharacter::GetSingleton();
		if (!target && context.captured && !context.occupied && pc == attacker
			&& !pc->IsDeleted() && !pc->GetDisabled() && !RiderMeleeAccess::PlayerDriving()) {
			NiVector3 contact;
			Bumpers::Shot bumper;
			Boots::Shot boot;
			RearLights::Shot rearLamp;
			BodyDeformation::MeleeHit body;
			TESObjectREFR* hull = HullAtAim(pc, context.reach, contact, bumper, boot, &rearLamp, &body);
			if (hull) HitHull(pc, hull, contact, bumper, boot, rearLamp, body);
		}
		return target;
	}

	void Install()
	{
		//0x8997bc is thiscall(actor); 0x8991e2 is cdecl(actor, reach), both complete e8 calls
		if (!s_meleeTargetDetour.ReplaceCall(0x8997BC, (UInt32)MeleeTargetHook)) {
			Log("melee hit event site invalid, vehicle melee disabled");
			return;
		}
		s_originalMeleeTarget=(MeleeTargetFn)s_meleeTargetDetour.GetOverwrittenAddr();
		if (s_facingTargetDetour.ReplaceCall(0x8991E2, (UInt32)FacingTargetHook)) {
			s_originalFacingTarget =
				(FacingTargetFn)s_facingTargetDetour.GetOverwrittenAddr();
			Log("rider melee target hook installed (chained %08X, hit event %08X)",
				(UInt32)s_originalFacingTarget,(UInt32)s_originalMeleeTarget);
		}
		//without the inner hook the outer call only chains; no hit context is captured
		else Log("rider melee target site invalid, skipped");
	}
}
