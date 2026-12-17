#include "nvse/GameAPI.h"
#include "drivables/TravellingShots.h"
#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "ProjectileImpactHooks.h"
#include "ProjectileImpactAccess.h"
#include "VehicleFlameAccess.h"
#include "TankFlameStream.h"
#include "VehicleFlames.h"
#include "HoodDamageApi.h"
#include "BonnetDamage.h"
#include "BonnetProfiles.h"
#include "VehicleAddonParts.h"
#include "BonnetShotGate.h"
#include "BodyDeformation.h"
#include "PlaneDamage.h"
#include "Bumpers.h"
#include "Boots.h"
#include "RearLights.h"
#include "VehicleGlass.h"
#include "DoorDamageRuntime.h"
#include "HeadlightRuntime.h"
#include "ParkedKickFx.h"
#include "VehicleCombat.h"
#include "Tyres.h"
#include "ShipWeapons.h"
#include "Config.h"
#include "OneBody.h"
#include "SceneApi.h"
#include "Log.h"
#include "RideApi.h"
#include "HavokBodyApi.h"
#include "RideAssault.h"
#include "SealedCab.h"
#include <cmath>

namespace Drivables::ProjectileImpactHooks
{
	static UInt32 s_mainThreadId = 0;
	static UInt32 s_impactLogs = 0;

	//read at impact like the engine's own hit data, the id outlives the pointer
	static UInt32 ShooterID(Projectile* projectile)
	{
		return projectile->sourceRef ? projectile->sourceRef->refID : 0;
	}
	typedef bool(__thiscall* AddImpactFn)(void*, TESObjectREFR*, NiVector3*, NiVector3*, void*, UInt32, UInt32);
	static AddImpactFn s_origAddImpact[5] = {};
	static CallDetour s_addImpactDetours[5];
	//missileprojectile hit mode, 0x9b8a20 derives it after the impact call the fifth site wraps
	constexpr UInt32 kMissileHitMode = 0x150;

	static bool s_bonnetImpactBusy = false;
	static UInt32 s_bonnetImpactGeneration = 0;
	static UInt32 s_bonnetShotLogs = 0;

	struct BonnetImpactScope
	{
		bool active;
		UInt32 generation;
		explicit BonnetImpactScope(bool mainThread)
			: active(mainThread && !s_bonnetImpactBusy),
			generation(mainThread ? s_bonnetImpactGeneration : 0)
		{
			if (active) s_bonnetImpactBusy = true;
		}
		~BonnetImpactScope() { if (active) s_bonnetImpactBusy = false; }
		bool Current() const { return active && generation == s_bonnetImpactGeneration; }
	};

	static UInt32 CaptureBonnetShot(Projectile* projectile,
		TESObjectREFR* veh, const NiVector3& contact)
	{
		if (!projectile || !veh || !veh->baseForm || !HoodDamageEnabled(veh)) return 0;
		const auto* bonnet = VehicleAddonParts::FindBonnetProfile(DoorProfileID(veh));
		if (!bonnet) return 0;
		//effect beams have neither a shooter nor a weapon; native impacts append at +0x88
		if (!projectile->sourceRef || !projectile->sourceWeap || projectile->hasImpacted
			|| !projectile->impactDataList.Empty()
			|| (projectile->projFlags & Projectile::kProjFlag_Bit0FUnk)) return 0;
		if (MissingHood(veh->refID)) return 0;
		auto root = (NiAVObject*)GetVehicleNode(veh);
		auto hood = (NiAVObject*)FindHoodBone(veh);
		if (!root || !hood) return 0;
		BonnetDamage::ShotRay ray;
		if (!BonnetDamage::MakeShotRay(&projectile->position.x, &contact.x,
			&projectile->vector104.x, ray)) return 0;
		NiVector3 delta(contact.x - root->WorldTranslate().x,
			contact.y - root->WorldTranslate().y, contact.z - root->WorldTranslate().z);
		NiVector3 local = WorldDeltaToLocal(root, delta);
		//don't trace through the cabin or boot to reach the bonnet
		if (!(local.x >= bonnet->contactMinimumX)) return 0;
		//native triangle picking follows the hinged panel, independent of the havok shell
		NiPick pick(hood);
		pick.pickType = NiPick::PICK_FIRST;
		pick.sortType = NiPick::SORT_YES;
		pick.intersectType = NiPick::INTERSECT_TRIANGLE;
		pick.coordType = NiPick::COORDS_WORLD;
		pick.bFrontOnly = false;
		pick.observeCull = true;
		NiVector3 start(ray.origin[0], ray.origin[1], ray.origin[2]);
		NiVector3 direction(ray.direction[0], ray.direction[1], ray.direction[2]);
		bool picked = pick.Pick(start, direction);
		NiPick::Result* hit = picked && pick.numResults && pick.results.Size()
			? pick.results[0] : nullptr;
		bool admitted = hit && hit->result && BonnetDamage::PanelInReach(hit->distance, ray);
		if (++s_bonnetShotLogs <= 40 || s_bonnetShotLogs % 50 == 0)
			Log("bonnet: shot %08X veh %08X local %.1f/%.1f/%.1f pick %u distance %.1f limit %.1f admitted %u",
				projectile->refID, veh->refID, local.x, local.y, local.z,
				picked ? 1 : 0, hit ? hit->distance : -1.0f, ray.limit, admitted ? 1 : 0);
		return admitted ? veh->refID : 0;
	}

	static UInt32 CaptureGlassShot(Projectile* projectile, TESObjectREFR* veh,
		const NiVector3& contact, UInt8& panel)
	{
		panel = 0;
		if (!projectile || !veh || !veh->baseForm
			|| !VehicleAddonParts::GlassUsesMeshPicking(DoorProfileID(veh))) return 0;
		Config* profile = ProfileForVehicle(veh);
		if (!profile || !profile->glassShatter || !projectile->sourceRef || !projectile->sourceWeap
			|| projectile->hasImpacted || !projectile->impactDataList.Empty()
			|| (projectile->projFlags & Projectile::kProjFlag_Bit0FUnk)) return 0;
		auto root = (NiAVObject*)GetVehicleNode(veh);
		BonnetDamage::ShotRay ray;
		if (!root || !BonnetDamage::MakeShotRay(&projectile->position.x, &contact.x,
			&projectile->vector104.x, ray)) return 0;
		NiBound* bound = root->m_kWorldBound;
		if (!bound || !std::isfinite(bound->radius) || bound->radius <= 0) return 0;
		//the broad chassis collider can be over a bonnet-length ahead of the windscreen
		ray.limit += bound->radius * 2.0f;
		if (!std::isfinite(ray.limit)) return 0;
		NiPick pick(root);
		pick.pickType = NiPick::PICK_ALL;
		pick.sortType = NiPick::SORT_NO;
		pick.intersectType = NiPick::INTERSECT_TRIANGLE;
		pick.coordType = NiPick::COORDS_WORLD;
		pick.bFrontOnly = false;
		pick.observeCull = true;
		NiVector3 origin(ray.origin[0], ray.origin[1], ray.origin[2]);
		NiVector3 direction(ray.direction[0], ray.direction[1], ray.direction[2]);
		if (!pick.Pick(origin, direction)) return 0;
		NiPick::Result* nearest = nullptr;
		//native all-results sorting is quadratic and cannot exclude the light beams
		for (UInt32 i = 0; i < pick.numResults && i < pick.results.Size(); i++) {
			NiPick::Result* hit = pick.results[i];
			if (!hit || !hit->result) continue;
			const char* name = hit->result->GetName();
			//light beams and tint films do not shield a pane
			if (name && (!strcmp(name, "HeadlightConeL") || !strcmp(name, "HeadlightConeR")
				|| !strncmp(name, VehicleGlass::kFilmPrefix, sizeof(VehicleGlass::kFilmPrefix) - 1))) continue;
			if (!BonnetDamage::PanelInReach(hit->distance, ray)) continue;
			if (!nearest || hit->distance < nearest->distance) nearest = hit;
		}
		if (nearest) panel = VehicleAddonParts::GlassBitForShape(DoorProfileID(veh), nearest->result->GetName());
		return panel ? veh->refID : 0;
	}

	static void ApplyFuelCapShot(const BodyDeformation::Shot& shot)
	{
		TESObjectREFR* vehicle = BodyDeformation::ResolveFuelCapShot(shot);
		Config* profile = vehicle ? ProfileForVehicle(vehicle) : nullptr;
		if (!profile || !profile->combatDamage || !VehicleFlames::UsesCriticalFire(*profile)) return;
		float health = OneBody::Health(vehicle->refID);
		if (!(health > 0)) return;
		OneBody::Damage(vehicle->refID, health);
		if (health > 1.0f)
			Log("fuel cap: %08X punctured, critical fire started", vehicle->refID);
	}

	constexpr UInt32 kDrivenHullProbeLogs = 40;
	static UInt32 s_probeHullID = 0;
	static UInt32 s_probeLogs = 0;

	//a driven hull carries the rider's group on layer 35, 0xC84740 then uses the layer matrix against other groups
	static void ProbeDrivenHull(UInt32 hitRefID, const NiVector3& pos, Projectile* projectile)
	{
		UInt32 hullID = GetPlayerVehicle();
		if (hullID != s_probeHullID) {
			s_probeHullID = hullID;
			s_probeLogs = 0;
			s_impactLogs = 0;
		}
		if (!hullID || s_probeLogs >= kDrivenHullProbeLogs || !OneBody::IsHull(hullID)) return;
		TESForm* form = LookupForm(hullID);
		if (!form || form->typeID != kFormType_TESObjectREFR) return;
		TESObjectREFR* hull = (TESObjectREFR*)form;
		NiNode* node = hull->GetRefNiNode();
		NiBound* bound = node ? node->m_kWorldBound : nullptr;
		if (!bound || !(bound->radius > 0)) return;
		float dx = pos.x - bound->center.x, dy = pos.y - bound->center.y, dz = pos.z - bound->center.z;
		float distance = sqrtf(dx * dx + dy * dy + dz * dz);
		if (!(distance <= bound->radius)) return;
		UInt8* worldObj = nullptr;
		NiAVObject* root = nullptr;
		UInt8* body = HkResolveBody(hull, &worldObj, &root);
		s_probeLogs++;
		Log("projectile: near driven hull %08X ref %08X hull-hit %u source %08X distance %.0f radius %.0f filter %08X",
			hullID, hitRefID, hitRefID == hullID, projectile->sourceRef ? projectile->sourceRef->refID : 0,
			distance, bound->radius, body ? *(UInt32*)(body + 0x2C) : 0);
	}

	template <int I>
	static bool __fastcall AddImpactHook(void* proj, void*, TESObjectREFR* ref, NiVector3* pos,
		NiVector3* normal, void* collidable, UInt32 unk, UInt32 mat)
	{
		if constexpr (I == 2)
			if (ref && TankFlameStream::IsSource(ref->refID, (Projectile*)proj)) return false;
		if constexpr (I == 0 || I == 4)
			if (pos && GetCurrentThreadId() == s_mainThreadId) SealedCab::ShotContact((Projectile*)proj, ref, *pos);
		BonnetImpactScope bonnetScope(GetCurrentThreadId() == s_mainThreadId);
		UInt32 bonnetVehicleID = 0;
		Bumpers::Shot bumperShot;
		BodyDeformation::Shot bodyShot;
		Boots::Shot bootShot;
		RearLights::Shot rearLampShot;
		if constexpr (I == 0 || I == 4)
			if (bonnetScope.Current() && pos) {
				if constexpr (I == 4)
					bodyShot = BodyDeformation::CaptureShot((Projectile*)proj, ref, *pos);
				bumperShot = Bumpers::CaptureShot((Projectile*)proj, ref, *pos);
				bootShot = Boots::CaptureShot((Projectile*)proj, ref, *pos);
				rearLampShot = RearLights::CaptureShot((Projectile*)proj, ref, *pos);
				if (bumperShot.refID && bootShot.refID) {
					if (bootShot.distance < bumperShot.distance) bumperShot = {};
					else bootShot = {};
				}
				if (rearLampShot.refID) {
					if ((!bumperShot.refID || rearLampShot.distance < bumperShot.distance)
						&& (!bootShot.refID || rearLampShot.distance < bootShot.distance)) {
						bumperShot = {}; bootShot = {};
					}
					else rearLampShot = {};
				}
			}
		if constexpr (I == 0 || I == 4)
			if (bonnetScope.Current() && pos)
				bonnetVehicleID = CaptureBonnetShot((Projectile*)proj, ref, *pos);
		UInt8 glassPanel = 0;
		UInt32 glassVehicleID = 0;
		if constexpr (I == 0 || I == 4)
			if (bonnetScope.Current() && pos)
				glassVehicleID = CaptureGlassShot((Projectile*)proj, ref, *pos, glassPanel);
		UInt32 hitRefID = ref ? ref->refID : 0;
		UInt32 missileSerial = ShipWeapons::ImpactSerial((Projectile*)proj);
		if constexpr (I == 4)
			if (ShipWeapons::IgnoreLaunchContact(missileSerial, (Projectile*)proj, ref)) return false;
		NiVector3 missileContact = pos ? *pos : NiVector3(0, 0, 0);
		UInt32 hitModeBefore = 0;
		if constexpr (I == 4) hitModeBefore = *(const UInt32*)((const UInt8*)proj + kMissileHitMode);
		bool r = s_origAddImpact[I](proj, ref, pos, normal, collidable, unk, mat);
		if constexpr (I == 4)
			if (r) TravellingShots::NoteImpact(proj, ref, pos, normal, collidable, unk, mat, hitModeBefore);
		if (missileSerial && pos) ShipWeapons::NoteImpact(missileSerial, hitRefID, missileContact, mat, r);
		if (pos && GetCurrentThreadId() == s_mainThreadId) {
			Projectile* projectile = (Projectile*)proj;
			TESForm* hitForm = hitRefID ? LookupForm(hitRefID) : nullptr;
			TESObjectREFR* hitRef = hitForm && hitForm->typeID == kFormType_TESObjectREFR
				? (TESObjectREFR*)hitForm : nullptr;
			ProbeDrivenHull(hitRefID, *pos, projectile);
			TESForm* projectileBase = projectile->baseForm;
			UInt32 flameKind = I == 2 ? 1 : VehicleFlames::DamageKind(projectile, projectileBase);
			if (flameKind) {
				NiVector3 contact = *pos;
				TESObjectREFR* flameVeh = VehicleFlames::ImpactVehicle(hitRef, contact, projectile);
				if (!flameVeh && flameKind != 3 && projectile->sourceRef
					== (TESObjectREFR*)PlayerCharacter::GetSingleton()) {
					NiVector3 aim;
					if (CameraAimPoint(aim)) {
						flameVeh = VehicleFlames::AtPoint(aim, projectile);
						if (flameVeh) contact = aim;
					}
				}
				static UInt32 flameImpacts = 0;
				flameImpacts++;
				if (flameImpacts <= 40 || (flameImpacts % 100) == 0)
					Log("flame: impact<%d> kind %u base %08X type %u weap %08X ref %08X veh %08X",
						I, flameKind, projectileBase ? projectileBase->refID : 0,
						projectileBase && projectileBase->typeID == kFormType_BGSProjectile
							? ((BGSProjectile*)projectileBase)->type : 0,
						projectile->sourceWeap ? projectile->sourceWeap->refID : 0,
						hitRefID, flameVeh ? flameVeh->refID : 0);
				if (flameVeh) {
					RideAssault::Queue(flameVeh->refID, ShooterID(projectile));
					VehicleFlames::Contact(flameVeh, projectile, contact, "impact", nullptr);
				}
				return r;
			}
			if (hitRef) CombatHullShotDamage(hitRef, projectile);
			const NiVector3& projPos = ((TESObjectREFR*)proj)->position;
			if (s_impactLogs < 60) {
				s_impactLogs++;
				BGSProjectile* weaponProjectile = projectile->sourceWeap
					? projectile->sourceWeap->projectile : nullptr;
				Log("projectile: impact<%d> base %08X/%u weap %08X proj %08X/%u ench %08X source %08X ref %08X ret %d pos %.0f/%.0f/%.0f at %.0f/%.0f/%.0f material %u",
					I, projectileBase ? projectileBase->refID : 0,
					projectileBase && projectileBase->typeID == kFormType_BGSProjectile
						? ((BGSProjectile*)projectileBase)->type
						: 0,
					projectile->sourceWeap ? projectile->sourceWeap->refID : 0,
					weaponProjectile ? weaponProjectile->refID : 0,
					weaponProjectile ? weaponProjectile->type : 0,
					projectile->sourceWeap && projectile->sourceWeap->enchantable.enchantItem
						? projectile->sourceWeap->enchantable.enchantItem->refID
						: 0,
					projectile->sourceRef ? projectile->sourceRef->refID : 0,
					hitRefID, r ? 1 : 0, pos->x, pos->y, pos->z,
					projPos.x, projPos.y, projPos.z, mat);
			}
			bool actorPath = hitRef && hitRef->IsActor() && IsRegisteredVehicleActor(hitRef)
				&& !((Actor*)hitRef)->GetDead();
			bool hullPath = hitRef && OneBody::ProfileFormForRef(hitRef) != 0;
			TESObjectREFR* directVeh = actorPath || hullPath ? hitRef : nullptr;
			if (directVeh) {
				RideAssault::Queue(directVeh->refID, ShooterID(projectile));
				ExposedEngineFx::Impact(directVeh, *pos, 0.65f);
			}
			if (hullPath)
				ParkedKickFx::Hit(directVeh, *pos,
					ParkedKickFx::Strength(projectile->hitDamage));
			NiVector3 aim;
			bool needAim = ProjectileImpactAccess::Enabled(ProjectileImpactAccess::Part::Glass) || ProjectileImpactAccess::Enabled(ProjectileImpactAccess::Part::Door)
				|| ProjectileImpactAccess::Enabled(ProjectileImpactAccess::Part::Hood) || HoodDamageEnabled(directVeh);
			bool haveAim = needAim && ((Projectile*)proj)->sourceRef
				== (TESObjectREFR*)PlayerCharacter::GetSingleton() && CameraAimPoint(aim);
			if (ProjectileImpactAccess::Enabled(ProjectileImpactAccess::Part::Tyres)) {
				bool playerShot = projectile->sourceRef
					== (TESObjectREFR*)PlayerCharacter::GetSingleton();
				bool tyre = directVeh && TyreHitCheck(directVeh, *pos, projectile->hitDamage);
				if (!tyre && playerShot) {
					NiVector3 rayOrigin, rayDirection;
					if (CameraAimRay(rayOrigin, rayDirection)) {
						TESObjectREFR* tyreVeh = directVeh ? directVeh
							: NearestKnownVehicle(*pos, 400.0f);
						if (tyreVeh && TyreRayHitCheck(tyreVeh, rayOrigin, rayDirection, 0,
								projectile->hitDamage))
							RideAssault::Queue(tyreVeh->refID, ShooterID(projectile));
					}
				}
			}
			//projectile pos trails a frame, the glass bound is big enough to skip that tier
			if (ProjectileImpactAccess::Enabled(ProjectileImpactAccess::Part::Glass)) {
				//lamps first, the tight lamp spheres sit inside the wide glass bound
				bool lampShooter = ((Projectile*)proj)->sourceRef
					== (TESObjectREFR*)PlayerCharacter::GetSingleton();
				bool lamp = directVeh && LampHitCheck(directVeh, *pos, lampShooter);
				if (!lamp && haveAim && directVeh)
					lamp = LampHitCheck(directVeh, aim, lampShooter);
				bool g = !lamp && (directVeh ? GlassHitCheck(directVeh, *pos)
					: GlassHitCheckNearby(*pos));
				if (!lamp && !g && haveAim) {
					if (directVeh) GlassHitCheck(directVeh, aim);
					else GlassHitCheckNearby(aim);
				}
			}
			if (ProjectileImpactAccess::Enabled(ProjectileImpactAccess::Part::Door) && directVeh) {
				bool door = DoorHitCheck(directVeh, *pos, (Projectile*)proj);
				if (!door && haveAim) DoorHitCheck(directVeh, aim, (Projectile*)proj);
			}
			{
				TESObjectREFR* hveh = directVeh;
				if (!hveh && ProjectileImpactAccess::Enabled(ProjectileImpactAccess::Part::Hood)) hveh = NearestKnownVehicle(*pos, 400.0f);
				if (hveh && HoodDamageEnabled(hveh)) {
					bool bonnet = HoodHitCheck(hveh, *pos);
					if (!bonnet && haveAim) HoodHitCheck(hveh, aim);
				}
			}
		}
		//callbacks may replace the vehicle; retain no scene/projectile pointers for this handoff
		if (r && bodyShot.surface.id && bonnetScope.Current()) {
			BodyDeformation::QueueShot(bodyShot);
			PlaneDamage::QueueShot(bodyShot);
			if (bodyShot.fuelCap) ApplyFuelCapShot(bodyShot);
		}
		if (r && rearLampShot.refID && bonnetScope.Current()
			&& BonnetDamage::SpawnScope::Admit(rearLampShot.refID)) RearLights::ApplyShot(rearLampShot);
		if (r && bootShot.refID && bonnetScope.Current()
			&& BonnetDamage::SpawnScope::Admit(bootShot.refID)) Boots::ApplyShot(bootShot);
		if (r && bumperShot.refID && bonnetScope.Current()
			&& BonnetDamage::SpawnScope::Admit(bumperShot.refID)) Bumpers::ApplyShot(bumperShot);
		if (r && glassVehicleID && bonnetScope.Current()) {
			TESForm* form = LookupForm(glassVehicleID);
			TESObjectREFR* veh = form && form->typeID == kFormType_TESObjectREFR
				? (TESObjectREFR*)form : nullptr;
			Config* profile = veh ? ProfileForVehicle(veh) : nullptr;
			if (profile && profile->glassShatter && VehicleGlass::UsesMeshPicking(DoorProfileID(veh))
				&& (!OneBody::IsHull(glassVehicleID) || OneBody::Health(glassVehicleID) > 0))
				ShatterGlassPanel(veh, glassPanel, "shot mesh");
		}
		if (r && bonnetVehicleID && bonnetScope.Current()) {
			TESForm* form = LookupForm(bonnetVehicleID);
			TESObjectREFR* veh = form && form->typeID == kFormType_TESObjectREFR
				? (TESObjectREFR*)form : nullptr;
			if (veh && HoodDamageEnabled(veh)
				&& VehicleAddonParts::FindBonnetProfile(DoorProfileID(veh))
				&& (!OneBody::IsHull(bonnetVehicleID) || OneBody::Health(bonnetVehicleID) > 0)
				&& FindHoodBone(veh) && BonnetDamage::SpawnScope::Admit(bonnetVehicleID))
				ApplyHoodShot(veh);
		}
		return r;
	}

	void InvalidateWorld()
	{
		++s_bonnetImpactGeneration;
		s_bonnetShotLogs = 0;
	}

	void ResetImpactLogs() { s_impactLogs = 0; }

	void InitHooks(UInt32 mainThread)
	{
		s_mainThreadId = mainThread;
		//each six-argument thiscall returns bool in al; every call site retains its own original
		static const UInt32 kAddImpactSites[5] = { 0x97956D, 0x9ABA21, 0x9B3D82, 0x9B45DD, 0x9B89F7 };
		typedef bool(__fastcall* AddImpactHookFn)(void*, void*, TESObjectREFR*, NiVector3*, NiVector3*, void*, UInt32, UInt32);
		static const AddImpactHookFn kAddImpactHooks[5] = {
			AddImpactHook<0>, AddImpactHook<1>, AddImpactHook<2>, AddImpactHook<3>, AddImpactHook<4> };
		for (int i = 0; i < 5; i++) {
			UInt32 site = kAddImpactSites[i];
			if (s_addImpactDetours[i].ReplaceCall(site, (UInt32)kAddImpactHooks[i]))
				s_origAddImpact[i] =
					(AddImpactFn)s_addImpactDetours[i].GetOverwrittenAddr();
			else Log("tyre: impact site %08X not a call, skipped", site);
			if (i == 4) ShipWeapons::SetContactAvailable(s_origAddImpact[i] != nullptr);
		}
	}
}
