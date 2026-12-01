#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "FlameProjectileHooks.h"
#include "VehicleProjectileAccess.h"
#include "VehicleFlames.h"
#include "VehicleFlameAccess.h"
#include "VehicleDamageFrame.h"
#include "BonnetShotGate.h"
#include "ShipWeapons.h"
#include "SceneApi.h"
#include "Log.h"
#include <cmath>

namespace Drivables::FlameProjectileHooks
{
	//target pick takes six stack arguments; its caller removes 0x18 bytes
	typedef int(__cdecl* TargetPickFn)(void*, Projectile*, UInt32, float*, UInt32, float);
	//the factory returns the created projectile in eax; its caller removes 0x40 bytes
	typedef Projectile* (__cdecl* SpawnProjectileFn)(BGSProjectile*, TESObjectREFR*,
		UInt32, TESObjectWEAP*, float, float, float, float, float, UInt32, UInt32,
		UInt32, UInt32, float, float, UInt32);
	static UInt32 s_mainThreadId = 0;
	static TargetPickFn s_originalTargetPick = nullptr;
	static SpawnProjectileFn s_originalSpawnProjectile = nullptr;
	static CallDetour s_targetPickDetour;
	static CallDetour s_spawnProjectileDetour;
	static UInt32 s_probeCount = 0;
	static UInt32 s_playerSpawnCount = 0;
	static UInt32 s_flameSpawnCount = 0;

	template <typename Visitor>
	static void VisitKnown(Visitor&& visit)
	{
		VehicleFlameAccess::VisitKnown([](UInt32 refID, void* context) {
			(*static_cast<Visitor*>(context))(refID);
		}, &visit);
	}

	static TESObjectREFR* FindHit(Projectile* projectile,
		NiVector3& contact, VehicleFlames::Ray& ray, UInt32& ownerID)
	{
		NiVector3* projectilePos = projectile->GetPos();
		if (!projectilePos) return nullptr;
		NiVector3 origin = *projectilePos;
		float pitch = projectile->rotation.x;
		float yaw = projectile->AdjustRot(0);
		float& range = ray.range;
		range = projectile->flt0D4 - projectile->distTravelled;
		if (!(range > 0) && projectile->baseForm
			&& projectile->baseForm->typeID == kFormType_BGSProjectile)
			range = ((BGSProjectile*)projectile->baseForm)->range
				- projectile->distTravelled;
		if (!std::isfinite(origin.x) || !std::isfinite(origin.y)
			|| !std::isfinite(origin.z) || !std::isfinite(pitch)
			|| !std::isfinite(yaw) || !std::isfinite(range) || range <= 0)
			return nullptr;
		if (range > 4000.0f) range = 4000.0f;
		float cp = cosf(pitch);
		NiVector3 direction = { sinf(yaw) * cp, cosf(yaw) * cp, -sinf(pitch) };
		ray.origin = origin;
		ray.direction = direction;
		NiVector3 end = { origin.x + direction.x * range,
			origin.y + direction.y * range, origin.z + direction.z * range };
		UInt32 filterInfo = 6;
		//native getter writes the filter to the output pointer and returns that pointer
		if (projectile->sourceRef && projectile->sourceRef->IsActor())
			((UInt32*(__thiscall*)(Actor*, UInt32*))kAddr_GetActorFilterInfo)(
				(Actor*)projectile->sourceRef, &filterInfo);
		filterInfo = (filterInfo & 0xFFFF0000) | 6;
		float fraction = 1.0f;
		TESObjectREFR* owner = nullptr;
		if (VehicleProjectileAccess::ProbeFlameRay(origin, end,
			filterInfo, fraction, owner)) {
			if (fraction < 0) fraction = 0;
			else if (fraction > 1) fraction = 1;
			float hitDistance = range * fraction;
			contact = { origin.x + direction.x * hitDistance,
				origin.y + direction.y * hitDistance,
				origin.z + direction.z * hitDistance };
			ownerID = owner ? owner->refID : 0;
			range = hitDistance;
			if (TESObjectREFR* direct = VehicleFlames::Eligible(owner)) {
				if (!VehicleFlameAccess::IsSource(direct, projectile)) return direct;
			}
		}

		//the flame is a hitscan ray, only a vehicle whose body box the ray crosses
		//before the probe stopped it is being flamed, the nearest entry wins
		TESObjectREFR* best = nullptr;
		float bestEntry = range + 1.0f;
		VisitKnown([&](UInt32 refID) {
			if (!refID) return;
			TESForm* form = LookupForm(refID);
			TESObjectREFR* veh = form && form->typeID == kFormType_TESObjectREFR
				? VehicleFlames::Eligible((TESObjectREFR*)form) : nullptr;
			if (!veh || !veh->parentCell || VehicleFlameAccess::IsSource(veh, projectile)) return;
			DamageFrame frame;
			if (!BuildDamageFrame(veh, frame)) return;
			NiVector3 localOrigin = DamageFrameLocal(frame, origin, true);
			NiVector3 localDirection = DamageFrameLocal(frame, direction, false);
			float entry = 0;
			if (!VehicleDamageFx::FlameRayHitsBox(frame.box, localOrigin.x,
				localOrigin.y, localOrigin.z, localDirection.x, localDirection.y,
				localDirection.z, range, &entry))
				return;
			if (entry >= bestEntry) return;
			bestEntry = entry;
			best = veh;
			contact = { origin.x + direction.x * entry,
				origin.y + direction.y * entry,
				origin.z + direction.z * entry };
		});
		return best;
	}

	static void Process(Projectile* projectile, const char* path)
	{
		NiVector3 contact = {};
		VehicleFlames::Ray ray = {};
		UInt32 ownerID = 0;
		TESObjectREFR* veh = FindHit(projectile, contact, ray, ownerID);
		s_probeCount++;
		if (s_probeCount <= 60 || (s_probeCount % 100) == 0)
			Log("flame: %s %u base %08X weap %08X range %.0f owner %08X veh %08X",
				path, s_probeCount, projectile->baseForm ? projectile->baseForm->refID : 0,
				projectile->sourceWeap ? projectile->sourceWeap->refID : 0,
				ray.range, ownerID, veh ? veh->refID : 0);
		if (veh) VehicleFlames::Contact(veh, projectile, contact, path, &ray);
	}

	static Projectile* __cdecl SpawnProjectileHook(BGSProjectile* projectileBase,
		TESObjectREFR* source, UInt32 combatController, TESObjectWEAP* weapon,
		float posX, float posY, float posZ, float rotZ, float rotX,
		UInt32 projectileNode, UInt32 liveGrenadeTarget, UInt32 alwaysHit,
		UInt32 ignoreGravity, float angularMomentumZ, float angularMomentumX,
		UInt32 cell)
	{
		BonnetDamage::SpawnScope bonnetSpawn(GetCurrentThreadId() == s_mainThreadId);
		void* capture = ShipWeapons::BeginSpawn(source, weapon, rotZ, rotX,
			angularMomentumZ, angularMomentumX, posX, posY, posZ, projectileNode);
		Projectile* projectile = s_originalSpawnProjectile(projectileBase, source,
			combatController, weapon, posX, posY, posZ, rotZ, rotX, projectileNode,
			liveGrenadeTarget, alwaysHit, ignoreGravity, angularMomentumZ,
			angularMomentumX, cell);
		ShipWeapons::EndSpawn(capture, projectile);
		UInt32 threadID = GetCurrentThreadId();
		if (threadID != s_mainThreadId) return projectile;
		UInt32 flameKind = VehicleFlames::DamageKind(projectile, projectileBase);
		bool playerSource = source == (TESObjectREFR*)PlayerCharacter::GetSingleton();
		if (playerSource) s_playerSpawnCount++;
		if (flameKind) s_flameSpawnCount++;
		if ((playerSource && s_playerSpawnCount <= 40)
			|| (flameKind && (s_flameSpawnCount <= 80
				|| (s_flameSpawnCount % 100) == 0)))
			Log("projectile: spawn player %u flame %u base %08X/%u weap %08X kind %u obj %08X/%u thread %u/%u",
				s_playerSpawnCount, s_flameSpawnCount,
				projectileBase ? projectileBase->refID : 0,
				projectileBase ? projectileBase->type : 0, weapon ? weapon->refID : 0,
				flameKind, projectile ? projectile->refID : 0,
				projectile ? projectile->typeID : 0, threadID, s_mainThreadId);
		if (flameKind && projectile)
			Process(projectile, "spawn");
		return projectile;
	}

	static int __cdecl TargetPickHook(void* pickData, Projectile* projectile,
		UInt32 baseForm, float* hitDistance, UInt32 includeLandscape, float maxDistance)
	{
		if (projectile && GetCurrentThreadId() == s_mainThreadId)
			Process(projectile, "stream");
		return s_originalTargetPick(pickData, projectile, baseForm, hitDistance,
			includeLandscape, maxDistance);
	}

	void InitHooks(UInt32 mainThread)
	{
		s_mainThreadId = mainThread;
		if (s_spawnProjectileDetour.ReplaceCall(0x5245BD,
			(UInt32)SpawnProjectileHook)) {
			s_originalSpawnProjectile = (SpawnProjectileFn)
				s_spawnProjectileDetour.GetOverwrittenAddr();
			ShipWeapons::SetSpawnAvailable(true);
			Log("weapon projectile spawn installed (chained %08X)",
				(UInt32)s_originalSpawnProjectile);
		}
		else Log("weapon projectile spawn site invalid, skipped");
		if (s_targetPickDetour.ReplaceCall(0x9B3B4A, (UInt32)TargetPickHook)) {
			s_originalTargetPick =
				(TargetPickFn)s_targetPickDetour.GetOverwrittenAddr();
			Log("flame projectile target-pick installed (chained %08X)",
				(UInt32)s_originalTargetPick);
		}
		else Log("flame projectile target-pick site invalid, skipped");
	}
}
