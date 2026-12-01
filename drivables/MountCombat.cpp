#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/nvse/SafeWrite.h"
#include "MountCombat.h"
#include "MountProxyPair.h"
#include "SeatOccupancy.h"
#include "SceneApi.h"
#include "SessionLimits.h"
#include "VehicleCombat.h"
#include "Log.h"
#include <atomic>
#include <cmath>

namespace Drivables::MountCombat
{
	constexpr unsigned kAimCentre = 1, kAimHigh = 2, kAimCentreAlt = 3;
	constexpr unsigned kAimSites = 3;
	constexpr unsigned kScanFrames = 30, kLogScans = 4, kMaxActors = 256;
	constexpr unsigned kGroupHasTarget = 0x9865B0;
	using AimFn = NiVector3*(__cdecl*)(NiVector3*, TESObjectREFR*, unsigned);
	static CallDetour s_aim[kAimSites];
	static std::atomic<unsigned> s_aims{0};
	static bool s_ready = false;
	constexpr unsigned kLeadSlots = 1 + kMaxAiSessions;
	constexpr float kLeadMaxSpeed = 6000.0f, kLeadSmoothing = 0.15f;
	using VelocityFn = NiVector3*(__cdecl*)(NiVector3*, TESObjectREFR*);
	struct RideMotion {
		std::atomic<unsigned> id{0};
		std::atomic<float> velocity[3] = {};
		float smoothed[3] = {};
		float last[3] = {};
		bool touched = false;
	};
	static RideMotion s_rides[kLeadSlots];
	static CallDetour s_lead;
	static std::atomic<float> s_leadScale{1.0f};
	static std::atomic<unsigned> s_leads{0};
	static bool s_leadReady = false;

	static Actor* Resolve(unsigned id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		if (!form || !form->IsActor()) return nullptr;
		Actor* actor = (Actor*)form;
		return !actor->IsDeleted() && !actor->GetDisabled() && !actor->GetDead()
			&& actor->baseProcess && actor->GetRefNiNode() ? actor : nullptr;
	}

	template<unsigned I>
	static NiVector3* __cdecl Aim(NiVector3* point, TESObjectREFR* target, unsigned location)
	{
		unsigned id = target ? target->refID : 0;
		NiVector3* result = ((AimFn)s_aim[I].GetOverwrittenAddr())(point, target, location);
		//a rider or a seated body sits on a pivot far from its parked capsule
		if (!result || !target || !target->IsActor()
			|| !(MountProxyPair::VehicleForRider(id) || SeatOccupancy::IsSeatedBody(id))
			|| (location != kAimCentre && location != kAimHigh && location != kAimCentreAlt)) return result;
		Actor* rider = (Actor*)target;
		if (rider->IsDeleted() || rider->GetDisabled() || rider->GetDead()
			|| !rider->baseProcess || !rider->GetRefNiNode()) return result;
		//native firing location adds standing height; los already uses these posed bones
		NiNode* node = location == kAimHigh ? rider->baseProcess->GetNode218()
			: rider->baseProcess->GetNode21C();
		if (!node) return result;
		const NiVector3& position = node->m_transformWorld.translate;
		if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z)) return result;
		*result = position;
		s_aims.fetch_add(1, std::memory_order_relaxed);
		return result;
	}

	static bool AddPartner(unsigned attackerID)
	{
		Actor* attacker = Resolve(attackerID);
		Actor* target = attacker ? attacker->GetCombatTarget() : nullptr;
		unsigned targetID = target ? target->refID : 0;
		unsigned partnerID = MountProxyPair::Partner(targetID);
		if (!partnerID || partnerID == attackerID) return false;
		Actor* partner = Resolve(partnerID);
		CombatActors* group = attacker->GetCombatGroup();
		if (!partner || !group || !ThisCall<bool>(kGroupHasTarget, group, target)
			|| ThisCall<bool>(kGroupHasTarget, group, partner)) return false;
		//additive: native membership and relationship checks stay in force
		return ThisCall<bool>(0x986410, group, partner);
	}

	static unsigned RideOf(TESObjectREFR* target)
	{
		unsigned id = target->refID;
		if (unsigned hull = ActiveSurrogateHull(target)) return hull;
		if (unsigned vehicle = MountProxyPair::HorseForRider(id) ? 0 : MountProxyPair::VehicleForRider(id)) return vehicle;
		return SeatOccupancy::SeatedVehicle(id);
	}

	//0x9A8660 GetTargetVelocity, game units per second, a capsule carried by its ride reads still
	static NiVector3* __cdecl Lead(NiVector3* velocity, TESObjectREFR* target)
	{
		NiVector3* result = ((VelocityFn)s_lead.GetOverwrittenAddr())(velocity, target);
		float scale = s_leadScale.load(std::memory_order_relaxed);
		unsigned ride = result && target && scale > 0 ? RideOf(target) : 0;
		if (!ride) return result;
		for (auto& motion : s_rides) {
			if (motion.id.load(std::memory_order_acquire) != ride) continue;
			result->x = motion.velocity[0].load(std::memory_order_relaxed) * scale;
			result->y = motion.velocity[1].load(std::memory_order_relaxed) * scale;
			result->z = motion.velocity[2].load(std::memory_order_relaxed) * scale;
			s_leads.fetch_add(1, std::memory_order_relaxed);
			break;
		}
		return result;
	}

	static void Forget(RideMotion& motion)
	{
		motion.id.store(0, std::memory_order_release);
		for (unsigned axis = 0; axis < 3; ++axis) {
			motion.velocity[axis].store(0, std::memory_order_relaxed);
			motion.smoothed[axis] = 0;
		}
	}

	void TrackRide(unsigned slot, TESObjectREFR* ride, float dt, float leadScale)
	{
		if (slot >= kLeadSlots) return;
		s_leadScale.store(leadScale, std::memory_order_relaxed);
		RideMotion& motion = s_rides[slot];
		motion.touched = true;
		if (!ride) return Forget(motion);
		const float position[3] = {ride->position.x, ride->position.y, ride->position.z};
		float raw[3] = {0, 0, 0};
		bool fresh = motion.id.load(std::memory_order_relaxed) != ride->refID;
		if (!fresh && dt > 0) {
			for (unsigned axis = 0; axis < 3; ++axis) raw[axis] = (position[axis] - motion.last[axis]) / dt;
		}
		//a jump faster than any ride is a teleport
		if (fresh || !(raw[0] * raw[0] + raw[1] * raw[1] + raw[2] * raw[2] < kLeadMaxSpeed * kLeadMaxSpeed)) {
			Forget(motion);
			raw[0] = raw[1] = raw[2] = 0;
		}
		float blend = dt > 0 ? dt / (dt + kLeadSmoothing) : 0;
		for (unsigned axis = 0; axis < 3; ++axis) {
			motion.smoothed[axis] += (raw[axis] - motion.smoothed[axis]) * blend;
			motion.velocity[axis].store(motion.smoothed[axis], std::memory_order_relaxed);
			motion.last[axis] = position[axis];
		}
		motion.id.store(ride->refID, std::memory_order_release);
	}

	void InitHooks()
	{
		static bool attempted = false;
		if (attempted) return;
		attempted = true;
		//TargetVelocity in ranged aim, the grenade and explosion callers keep the native velocity
		s_leadReady = *(UInt8*)0x9A8D1D == 0xE8 && s_lead.ReplaceCall(0x9A8D1D, (UInt32)Lead);
		Log("mount combat: ride lead %s", s_leadReady ? "installed" : "unavailable at 009A8D1D");
		const unsigned sites[kAimSites] = {0x9A8D0D, 0x9A883D, 0x523F01};
		const unsigned hooks[kAimSites] = {(UInt32)Aim<0>, (UInt32)Aim<1>, (UInt32)Aim<2>};
		for (unsigned site : sites) {
			if (*(UInt8*)site != 0xE8) {
				Log("mount combat: aim call unavailable at %08X", site);
				return;
			}
		}
		for (unsigned i = 0; i < kAimSites; ++i) {
			if (!s_aim[i].ReplaceCall(sites[i], hooks[i])) {
				while (i) { --i; WriteRelCall(sites[i], s_aim[i].GetOverwrittenAddr()); }
				Log("mount combat: incomplete aim hooks rolled back");
				return;
			}
		}
		s_ready = true;
		Log("mount combat: posed aim and additive horse/rider targets installed");
	}

	void Update()
	{
		static unsigned frames = 0, scans = 0, added = 0, leadFrames = 0;
		for (auto& motion : s_rides) {
			if (!motion.touched) Forget(motion);
			motion.touched = false;
		}
		if (s_leadReady && ++leadFrames >= kScanFrames * kLogScans) {
			leadFrames = 0;
			const auto& own = s_rides[0];
			float x = own.velocity[0].load(std::memory_order_relaxed), y = own.velocity[1].load(std::memory_order_relaxed);
			if (unsigned leads = s_leads.exchange(0, std::memory_order_relaxed))
				Log("mount combat: shots led %u, player ride %.0f units/s, scale %.2f", leads, std::sqrt(x * x + y * y),
					s_leadScale.load(std::memory_order_relaxed));
		}
		if (!s_ready || !MountProxyPair::Any() || ++frames < kScanFrames) return;
		frames = 0;
		unsigned actors[kMaxActors], count = 0;
		ProcessManager* manager = ProcessManager::Get();
		if (manager) {
			for (auto* entry = manager->highActors.Head(); entry && count < kMaxActors; entry = entry->next)
				if (entry->data) actors[count++] = entry->data->refID;
		}
		//adding a target can run perk entry points; never retain the live actor list
		for (unsigned i = 0; i < count; ++i) added += AddPartner(actors[i]);
		if (++scans < kLogScans) return;
		scans = 0;
		unsigned aims = s_aims.exchange(0, std::memory_order_relaxed);
		if (aims || added) Log("mount combat: posed aims %u, partner targets added %u", aims, added);
		added = 0;
	}
}
