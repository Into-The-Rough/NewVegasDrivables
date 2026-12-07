#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "VehicleFlames.h"
#include "VehicleFlameAccess.h"
#include "VehicleDamageFrame.h"
#include "VehicleDamageVisuals.h"
#include "Config.h"
#include "OneBody.h"
#include "SceneApi.h"
#include "Tyres.h"
#include "VehicleCombat.h"
#include "Log.h"
#include <map>
#include <vector>

namespace Drivables::VehicleFlames
{
	static std::map<UInt32, VehicleDamageFx::FlameContactState> s_contacts;
	static UInt32 s_flameContactLogs = 0;
	static UInt32 s_flameBurnLogs = 0;

	template <typename Visitor>
	static void VisitKnown(Visitor&& visit)
	{
		VehicleFlameAccess::VisitKnown([](UInt32 refID, void* context) {
			(*static_cast<Visitor*>(context))(refID);
		}, &visit);
	}

	bool Burning(UInt32 refID)
	{
		auto found = s_contacts.find(refID);
		return found != s_contacts.end() && (found->second.burning || found->second.criticalFire);
	}

	bool UsesCriticalFire(const Config& config)
	{
		return config.damageFx && !config.detonatesOnShot && IsMotorized(config)
			&& HasCarStorage(config) && UsesTyreContact(config);
	}

	float PrepareDamage(UInt32 refID, UInt32 profileForm, float health,
		float amount)
	{
		Config* profile = ProfileForForm(profileForm);
		if (!profile || !UsesCriticalFire(*profile) || !(health > 0)
			|| health - amount > OneBody::MaxHealth(refID) * VehicleDamageFx::kCriticalFireHealth)
			return amount;
		VehicleDamageFx::FlameContactState& state = s_contacts[refID];
		bool hadCriticalFire = state.criticalFire;
		float damage = VehicleDamageFx::CriticalFireDamage(state, GetTickCount(),
			health, OneBody::MaxHealth(refID), amount);
		if (!hadCriticalFire && state.criticalFire)
			Log("critical fire: %08X hp %.0f -> %.0f, %.1fs to explosion", refID,
				health, health - damage, state.criticalSeconds);
		return damage;
	}

	TESObjectREFR* Eligible(TESObjectREFR* ref)
	{
		//a wrecked hull is disabled in place and a later adopt hands it full health again
		if (!ref || ref->GetDisabled()) return nullptr;
		if (ref->IsActor())
			return IsRegisteredVehicleActor(ref) && !((Actor*)ref)->GetDead() ? ref : nullptr;
		return OneBody::ProfileFormForRef(ref) && OneBody::Health(ref->refID) > 0
			? ref : nullptr;
	}

	UInt32 DamageKind(Projectile* projectile, TESForm* projectileBase)
	{
		if (projectileBase && projectileBase->typeID == kFormType_BGSProjectile
			&& ((BGSProjectile*)projectileBase)->type == BGSProjectile::eProjType_Flame)
			return 1;
		TESObjectWEAP* weapon = projectile ? projectile->sourceWeap : nullptr;
		if (!weapon) return 0;
		if (weapon->projectile
			&& weapon->projectile->type == BGSProjectile::eProjType_Flame)
			return 2;
		EnchantmentItem* enchantment = weapon->enchantable.enchantItem;
		if (!enchantment) return 0;
		//the sdk has no fire-resistance predicate; preserve the bounded effect-list policy
		UInt32 visited = 0;
		for (auto* node = enchantment->magicItem.list.list.Head(); node && visited < 32;
			node = node->next, visited++) {
			EffectItem* effect = node->data;
			if (effect && effect->setting
				&& effect->setting->resistType == kAVCode_FireResist)
				return 3;
		}
		return 0;
	}

	TESObjectREFR* AtPoint(const NiVector3& pos, Projectile* proj)
	{
		TESObjectREFR* best = nullptr;
		float bestD2 = 0;
		VisitKnown([&](UInt32 refID) {
			if (!refID) return;
			TESForm* form = LookupForm(refID);
			TESObjectREFR* veh = form && form->typeID == kFormType_TESObjectREFR
				? Eligible((TESObjectREFR*)form) : nullptr;
			if (!veh || !veh->parentCell || VehicleFlameAccess::IsSource(veh, proj)) return;
			DamageFrame frame;
			if (!BuildDamageFrame(veh, frame)) return;
			NiVector3 local = DamageFrameLocal(frame, pos, true);
			if (!VehicleDamageFx::FlamePointInBox(frame.box, local.x, local.y, local.z,
				VehicleDamageFx::kFlameWidth * 2.0f))
				return;
			float dx = pos.x - veh->position.x, dy = pos.y - veh->position.y,
				dz = pos.z - veh->position.z;
			float d2 = dx * dx + dy * dy + dz * dz;
			if (!best || d2 < bestD2) { best = veh; bestD2 = d2; }
		});
		return best;
	}

	void Contact(TESObjectREFR* veh, Projectile* proj,
		const NiVector3& position, const char* path, const Ray* ray)
	{
		if (!veh || !proj) return;
		if (VehicleFlameAccess::IsSource(veh, proj)) return;
		UInt32 now = GetTickCount();
		UInt32 refID = veh->refID;
		//the tyre and damage calls below reach seen-slot eviction, take a copy and
		//look the entry up again rather than hold a reference across them
		VehicleDamageFx::FlameContactState state = s_contacts[refID];
		VehicleDamageFx::FlameContactResult contact =
			VehicleDamageFx::RegisterFlameContact(state, now);
		s_contacts[refID] = state;
		bool damaged = contact.damage && CombatHullFlameDamage(veh, proj);
		if (contact.damage)
			ExposedEngineFx::Impact(veh, position, 0.9f);
		if (contact.ignite) {
			Config* profile = ProfileForVehicle(veh);
			bool fxAllowed = profile && profile->damageFx && IsMotorized(*profile);
			if (!fxAllowed) {
				auto entry = s_contacts.find(refID);
				if (entry != s_contacts.end())
					VehicleDamageFx::ExtinguishFlame(entry->second);
			}
			Log("flame: ignited %08X via %s exposure %u until %u fx %u", refID, path,
				state.exposureMs, state.burnUntilTick, fxAllowed ? 1u : 0u);
		}
		bool tyre = false;
		if (contact.tyre) {
			tyre = ray ? TyreRayHitCheck(veh, ray->origin, ray->direction, ray->range)
				: TyreHitCheck(veh, position);
			if (tyre)
				Log("flame: tyre ignited on %08X via %s", refID, path);
		}
		s_flameContactLogs++;
		if (s_flameContactLogs <= 120 || (s_flameContactLogs % 50) == 0)
			Log("flame: contact %08X via %s tick %u gap %u exposure %u burst %u dmg %u/%u tyre %u/%u burning %u",
				refID, path, now, state.gapMs, state.exposureMs,
				contact.burst ? 1u : 0u, contact.damage ? 1u : 0u, damaged ? 1u : 0u,
				contact.tyre ? 1u : 0u, tyre ? 1u : 0u, state.burning ? 1u : 0u);
	}

	TESObjectREFR* ImpactVehicle(TESObjectREFR* hitRef,
		const NiVector3& position, Projectile* proj)
	{
		TESObjectREFR* direct = Eligible(hitRef);
		return direct ? direct : AtPoint(position, proj);
	}

	static float BoxHalfReach(const VehicleDamageFx::FlameBox& box)
	{
		float x = (box.maxX - box.minX) * 0.5f, y = (box.maxY - box.minY) * 0.5f;
		return x > y ? x : y;
	}

	static void Spread(TESObjectREFR* source, const DamageFrame& frame, UInt32 now)
	{
		VisitKnown([&](UInt32 refID) {
			if (!refID || refID == source->refID) return;
			TESForm* form = LookupForm(refID);
			TESObjectREFR* veh = form && form->typeID == kFormType_TESObjectREFR
				? Eligible((TESObjectREFR*)form) : nullptr;
			if (!veh || !veh->parentCell) return;
			Config* profile = ProfileForVehicle(veh);
			if (!profile || !profile->damageFx || !IsMotorized(*profile)) return;
			auto existing = s_contacts.find(refID);
			if (existing != s_contacts.end() && existing->second.burning) return;
			DamageFrame other;
			if (!BuildDamageFrame(veh, other)) return;
			NiVector3 local = DamageFrameLocal(frame, other.root->m_transformWorld.translate,
				true);
			if (!VehicleDamageFx::FlamePointInBox(frame.box, local.x, local.y, local.z,
				BoxHalfReach(other.box) + VehicleDamageFx::kFlameWidth))
				return;
			VehicleDamageFx::IgniteFlame(s_contacts[refID], now);
			Log("flame: spread %08X -> %08X", source->refID, refID);
		});
	}

	void Update(float dt)
	{
		if (s_contacts.empty()) return;
		UInt32 now = GetTickCount();
		static std::vector<UInt32> burning;
		static UInt32 lastSpread = 0;
		UInt32 spreadRef = 0;
		burning.clear();
		for (auto it = s_contacts.begin(); it != s_contacts.end();) {
			if (!it->second.burning) {
				if (!it->second.active || now - it->second.lastContactTick
					> VehicleDamageFx::kFlameContinuousGapMs)
					it = s_contacts.erase(it);
				else ++it;
				continue;
			}
			burning.push_back(it->first);
			if (VehicleDamageFx::TickReached(now, it->second.nextChainTick)
				&& (!spreadRef || (spreadRef <= lastSpread && it->first > lastSpread)))
				spreadRef = it->first;
			++it;
		}
		for (UInt32 refID : burning) {
			auto it = s_contacts.find(refID);
			if (it == s_contacts.end()) continue;
			TESForm* form = LookupForm(refID);
			TESObjectREFR* veh = form && form->typeID == kFormType_TESObjectREFR
				? (TESObjectREFR*)form : nullptr;
			if (!veh || !veh->parentCell || veh->GetDisabled()) {
				s_contacts.erase(it);
				continue;
			}
			bool hull = OneBody::IsHull(refID);
			float maxHealth = OneBody::MaxHealth(refID);
			float health = hull ? OneBody::Health(refID) : maxHealth;
			VehicleDamageFx::FlameContactState state = it->second;
			UInt32 nextChainTick = state.nextChainTick;
			const Config* profile = nullptr;
			if (state.criticalFire) profile = ProfileForVehicle(veh);
			else if (hull) profile = ProfileForForm(OneBody::ProfileFormForHull(refID));
			if (state.criticalFire && (!profile || !UsesCriticalFire(*profile))) {
				VehicleDamageFx::ExtinguishFlame(it->second);
				DamageVisuals::StopFlames(veh);
				continue;
			}
			VehicleDamageFx::FlameBurnResult burn = VehicleDamageFx::UpdateFlameBurn(
				state, now, dt, health, maxHealth,
				profile ? profile->hullBurnRate : VehicleDamageFx::kFlameBurnDamagePerSecond);
			if (burn.chain && refID != spreadRef) state.nextChainTick = nextChainTick;
			it->second = state;
			if (burn.ended) {
				DamageVisuals::StopFlames(veh);
				Log("flame: burn ended %08X hp %.0f", refID, health);
				continue;
			}
			if (burn.shaderSeconds > 0) {
				bool played = DamageVisuals::PlayFlames(veh,
					burn.shaderSeconds);
				if (!played) {
					it->second.shaderUntilTick = 0;
					it->second.shaderRetryTick = now + VehicleDamageFx::kFlameShaderRetryMs;
				}
				s_flameBurnLogs++;
				if (s_flameBurnLogs <= 60 || (s_flameBurnLogs % 50) == 0)
					Log("flame: burning %08X fx %u for %.1fs hp %.0f until %u", refID,
						played ? 1u : 0u, burn.shaderSeconds, health, state.burnUntilTick);
			}
			if (burn.damage > 0 && hull) OneBody::Damage(refID, burn.damage, false);
			if (burn.cookOff && hull) {
				//the wreck drain takes it from here, a driven car waits for the dismount
				Log("flame: cook-off %08X", refID);
				OneBody::Damage(refID, maxHealth, false);
			}
			if (burn.chain && refID == spreadRef) {
				lastSpread = refID;
				DamageFrame frame;
				if (BuildDamageFrame(veh, frame)) Spread(veh, frame, now);
			}
		}
	}

	void RestoreCritical(TESObjectREFR* veh, const Config& config, float healthFraction)
	{
		if (veh && OneBody::IsHull(veh->refID) && UsesCriticalFire(config)
			&& healthFraction > 0 && healthFraction <= VehicleDamageFx::kCriticalFireHealth) {
			//saved hull health survives loading, the transient shader and timer do not
			if (VehicleDamageFx::IgniteCriticalFire(s_contacts[veh->refID],
				GetTickCount()))
				Log("critical fire: %08X restored at %.1f%% health", veh->refID,
					healthFraction * 100.0f);
		}
	}

	void IgniteBlast(UInt32 refID, UInt32 now)
	{
		VehicleDamageFx::FlameContactState& state = s_contacts[refID];
		VehicleDamageFx::IgniteFlame(state, now);
		state.cookOffTick = now + VehicleDamageFx::BlastCookOffDelay(refID);
		Log("blast: %08X gutted, cook-off at %u", refID, state.cookOffTick);
	}

	void Forget(UInt32 refID) { s_contacts.erase(refID); }
	void Reset() { s_contacts.clear(); }
}
