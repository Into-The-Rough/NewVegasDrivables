#include "nvse/GameAPI.h"
#include "SceneApi.h"
#include "nvse/GameObjects.h"
#include "MountedTravellers.h"
#include "HorseTakeover.h"
#include "TravellerEligibility.h"
#include "TravellerHorseSpawn.h"
#include "TravellerLedger.h"
#include "TravellerSettings.h"
#include "TravellerSources.h"
#include "Traffic.h"
#include "TrafficNotices.h"
#include "TrafficOwnership.h"
#include "TrafficLeftovers.h"
#include "RideApi.h"
#include "RideClaims.h"
#include "RideRequests.h"
#include "RiderBrain.h"
#include "SpawnSafety.h"
#include "SpawnRetirement.h"
#include "VehicleAccess.h"
#include "Racing.h"
#include "Log.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <vector>

namespace Drivables::MountedTravellers
{
	using TravellerLedger::Entry;
	using TravellerLedger::Fate;
	constexpr unsigned kMaxAttached = 32;
	constexpr float kRetireCooldown = 60;
	//a lone traveller walks a leg with less than this left beyond its reach
	constexpr float kLegMinimum = 3000;
	//a lone traveller has arrived inside the wider of its package radius and this
	constexpr float kLegReach = 500;
	//a mounted leader holds this pace while any of his people walk, m/s
	constexpr float kAfootPace = 1.0f;
	constexpr float kSlotSide = 450, kSlotBack = 300;
	static UInt32 s_attached[kMaxAttached] = {};
	static bool s_retiring[kMaxAttached] = {};
	//a follower's place beside its leader plus one, zero before it rides
	static UInt8 s_slots[kMaxAttached] = {};
	//the destination a lone traveller's one ride was started for, zero before it rides
	static UInt32 s_legs[kMaxAttached] = {};
	static std::vector<std::pair<UInt32, const char*>> s_met;

	//an actor's rejection is written the first time it is met for that reason, the plugin it was placed by beside it
	static void Met(UInt32 actor, const char* reason)
	{
		if (!actor || s_met.size() >= 4096) return;
		for (const auto& met : s_met)
			if (met.first == actor && !strcmp(met.second, reason)) return;
		s_met.emplace_back(actor, reason);
		TESForm* form = LookupForm(actor);
		TESForm* base = form && form->IsActor() ? ((Actor*)form)->baseForm : nullptr;
		Log("travellers: %08X base %08X placed by %s, %s", actor, base ? base->refID : 0, TravellerSources::Origin(actor), reason);
	}

	struct Rejections {
		static constexpr unsigned kMax = 24;
		const char* reasons[kMax] = {};
		unsigned counts[kMax] = {}, used = 0, actors = 0;
		UInt32 actor = 0;

		void Add(const char* reason)
		{
			if (!reason) reason = "unknown";
			Met(actor, reason);
			for (unsigned i = 0; i < used; ++i)
				if (!strcmp(reasons[i], reason)) {
					++counts[i];
					return;
				}
			if (used < kMax) {
				reasons[used] = reason;
				counts[used++] = 1;
			}
		}

		bool Same(const Rejections& other) const
		{
			if (actors != other.actors || used != other.used) return false;
			for (unsigned i = 0; i < used; ++i)
				if (counts[i] != other.counts[i] || strcmp(reasons[i], other.reasons[i])) return false;
			return true;
		}
	};
	static Rejections s_reported;
	struct Cooldown {
		UInt32 rider = 0;
		float remaining = 0;
	};
	static Cooldown s_cooldowns[kMaxAttached];
	static UInt32 s_epoch = 0;
	static float s_scan = 0, s_tick = 0;
	static bool s_updating = false, s_restore = true;

	//a levelled rider's base is rebuilt under a new id on every load, so a rider is looked up by reference alone
	static Actor* ActorFor(UInt32 id, UInt32 base = 0)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		Actor* actor = form && form->IsActor() ? static_cast<Actor*>(form) : nullptr;
		return actor && !actor->IsDeleted() && actor->baseForm
			&& (!base || actor->baseForm->refID == base) ? actor : nullptr;
	}

	static bool Claimed(UInt32 horse)
	{
		return VehicleAccess::IsRetained(horse) || RideClaims::PlayerClaims(horse)
			|| GetPlayerVehicle() == horse;
	}

	static bool CategoryOn(TravellerEligibility::Category category)
	{
		const auto& settings = TravellerSettings::Current();
		return category == TravellerEligibility::kLegion ? settings.legion
			: category == TravellerEligibility::kNCR ? settings.ncr : settings.civilian;
	}

	static bool Suitable(const Entry& entry, bool riding, const char** reason = nullptr,
		TravellerEligibility::Candidate* read = nullptr)
	{
		auto reject = [&](const char* why) { if (reason) *reason = why; return false; };
		if (!Traffic::Enabled()) return reject("road traffic off");
		if (!TravellerSettings::Current().enabled || !TravellerSources::Ready()) return reject("settings or source changed");
		if (entry.roll >= TravellerSettings::Current().chance) return reject("chance roll");
		Actor* actor = ActorFor(entry.rider);
		Actor* leader = ActorFor(entry.leader);
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!actor || !leader || !player || !actor->parentCell || !leader->parentCell
			|| !player->parentCell || actor->parentCell->worldSpace != player->parentCell->worldSpace
			|| leader->parentCell->worldSpace != actor->parentCell->worldSpace) return reject("group left the loaded world");
		TravellerEligibility::Candidate candidate;
		if (!TravellerEligibility::Read(actor, candidate, riding)) return reject(candidate.rejection);
		if (candidate.leaderID != entry.leader) return reject("group leader changed");
		if (!CategoryOn(candidate.category) || !TravellerSources::Allows(actor) || !Traffic::WorldAllowed()
			|| (entry.horseBase && !TravellerSources::HorseAllowed(entry.horseBase))) return reject("filter changed");
		if (read) *read = candidate;
		return true;
	}

	static UInt32* LegFor(UInt32 rider)
	{
		for (unsigned i = 0; i < kMaxAttached; ++i)
			if (s_attached[i] == rider) return &s_legs[i];
		return nullptr;
	}

	static bool PeopleAfoot(Actor* leader)
	{
		UInt32 people[kMaxAttached];
		UInt32 count = TravellerEligibility::People(leader, people, kMaxAttached);
		for (UInt32 i = 0; i < count; ++i)
			if (!ActorIsRiding(people[i])) return true;
		return false;
	}

	//the lowest place beside the leader no other rider of the group holds
	static unsigned SlotFor(const Entry& entry)
	{
		unsigned own = kMaxAttached;
		bool taken[kMaxAttached] = {};
		for (unsigned i = 0; i < kMaxAttached; ++i) {
			if (s_attached[i] == entry.rider) {
				own = i;
				continue;
			}
			Entry other;
			if (s_attached[i] && s_slots[i] && TravellerLedger::Get(s_attached[i], other) && other.leader == entry.leader)
				taken[s_slots[i] - 1] = true;
		}
		if (own == kMaxAttached) return 0;
		if (!s_slots[own]) {
			unsigned slot = 0;
			while (slot < kMaxAttached - 1 && taken[slot]) ++slot;
			s_slots[own] = (UInt8)(slot + 1);
		}
		return s_slots[own] - 1;
	}

	//distance left beyond the leg's reach, zero or less once the rider is there
	static float LegRemaining(Actor* rider, const TravellerEligibility::Candidate& candidate)
	{
		TESForm* form = LookupForm(candidate.destinationID);
		if (!rider || !form || !form->GetIsReference()) return 0;
		auto* destination = static_cast<TESObjectREFR*>(form);
		float dx = destination->position.x - rider->position.x;
		float dy = destination->position.y - rider->position.y;
		return std::sqrt(dx * dx + dy * dy) - std::fmax(candidate.radius, kLegReach);
	}

	UInt32 ActiveCount()
	{
		UInt32 count = 0;
		for (UInt32 id : s_attached) if (id) ++count;
		return count;
	}

	UInt32 LoadedCount()
	{
		UInt32 count = 0;
		for (UInt32 id : s_attached) {
			TESForm* form = id ? LookupForm(id) : nullptr;
			if (!form || !form->IsActor()) continue;
			auto* cell = static_cast<Actor*>(form)->parentCell;
			if (cell && cell->IsAttached()) ++count;
		}
		return count;
	}

	bool OwnsHorse(UInt32 horse)
	{
		if (!horse) return false;
		UInt32 riders[kMaxAttached];
		unsigned count = TravellerLedger::CopyAttached(riders, kMaxAttached);
		Entry entry;
		for (unsigned i = 0; i < count; ++i)
			if (TravellerLedger::Get(riders[i], entry) && entry.horse == horse) return true;
		return false;
	}

	bool OwnsPair(UInt32 rider, UInt32 horse)
	{
		Entry entry;
		return horse && TravellerLedger::Get(rider, entry) && entry.horse == horse && entry.fate == Fate::Available;
	}

	static void Forget(UInt32 rider)
	{
		for (unsigned i = 0; i < kMaxAttached; ++i)
			if (s_attached[i] == rider) {
				s_attached[i] = 0;
				s_retiring[i] = false;
				s_legs[i] = 0;
				s_slots[i] = 0;
			}
	}

	static bool Track(UInt32 rider)
	{
		for (UInt32 id : s_attached)
			if (id == rider) return true;
		for (unsigned i = 0; i < kMaxAttached; ++i)
			if (!s_attached[i]) {
				s_attached[i] = rider;
				s_legs[i] = 0;
				s_slots[i] = 0;
				return true;
			}
		return false;
	}

	static bool CoolingDown(UInt32 rider)
	{
		for (const auto& slot : s_cooldowns)
			if (slot.rider == rider && slot.remaining > 0) return true;
		return false;
	}

	static void CoolDown(UInt32 rider)
	{
		Cooldown* oldest = &s_cooldowns[0];
		for (auto& slot : s_cooldowns) {
			if (slot.rider == rider) {
				oldest = &slot;
				break;
			}
			if (slot.remaining < oldest->remaining) oldest = &slot;
		}
		*oldest = {rider, kRetireCooldown};
	}

	static void End(Entry entry, Fate fate)
	{
		const UInt32 epoch = s_epoch;
		UInt32 horseID = entry.horse;
		entry.horse = 0;
		entry.fate = fate;
		if (!TravellerLedger::Put(entry)) return;
		Forget(entry.rider);
		RiderBrain::ForgetParked(entry.rider);
		if (fate == Fate::Claimed) return;
		RideRequests::Cancel(horseID);
		StopRideByVehicle(horseID, false);
		if (epoch != s_epoch) return;
		if (Actor* rider = ActorFor(entry.rider))
			TrafficOwnership::Release(horseID, rider, false);
		if (epoch != s_epoch || Claimed(horseID)) return;
		//only our horse enters the leftover ledger; its borrowed rider never does
		TrafficLeftovers::Add(horseID, TrafficLeftovers::kLeftover, true);
		Log("travellers: rider %08X finished (%u)", entry.rider, (unsigned)fate);
	}

	void ClaimHorse(UInt32 horse)
	{
		for (UInt32 rider : s_attached) {
			Entry entry;
			if (rider && TravellerLedger::Get(rider, entry) && entry.horse == horse) {
				End(entry, Fate::Claimed);
				return;
			}
		}
	}

	static void Retire(Entry entry, const char* reason)
	{
		if (HorseTakeover::Waiting(entry.horse)) return;
		const UInt32 epoch = s_epoch;
		for (unsigned i = 0; i < kMaxAttached; ++i) {
			if (s_attached[i] != entry.rider || s_retiring[i]) continue;
			s_retiring[i] = true;
			CoolDown(entry.rider);
			Log("travellers: horse %08X retirement requested: %s",entry.horse,reason ? reason : "unsuitable");
			TravellerEligibility::LogStop(ActorFor(entry.rider), "rider");
			TravellerEligibility::LogStop(ActorFor(entry.leader),"leader");
			TravellerEligibility::LogStop(ActorFor(entry.horse,entry.horseBase),"horse");
		}
		if (Claimed(entry.horse)) { End(entry, Fate::Claimed); return; }
		RideRequests::Cancel(entry.horse);
		RiderBrain::ForgetParked(entry.rider);
		Actor* rider = ActorFor(entry.rider);
		bool loaded = rider && !rider->GetDisabled() && rider->GetRefNiNode()
			&& rider->baseProcess && !rider->baseProcess->processLevel;
		if (RideVehicleRidden(entry.horse)) {
			if (loaded) RequestRideDismount(entry.horse);
			else StopRideByVehicle(entry.horse, false);
			return;
		}
		Actor* horse = ActorFor(entry.horse, entry.horseBase);
		if (horse && SpawnSafety::InView(horse)) return;
		UInt32 horseID = entry.horse;
		entry.horse = 0;
		if (!TravellerLedger::Put(entry)) return;
		CoolDown(entry.rider);
		Forget(entry.rider);
		if (epoch != s_epoch || Claimed(horseID)) return;
		horse = ActorFor(horseID, entry.horseBase);
		if (horse) TrafficNotices::Ended(horse, ActorFor(entry.rider), "despawned");
		if (horse) SafeDeleteSpawnedRef(horse);
		Log("travellers: rider %08X walks on, horse %08X retired", entry.rider, horseID);
	}

	static void Begin(Entry entry)
	{
		const UInt32 epoch = s_epoch;
		Actor* horse = ActorFor(entry.horse, entry.horseBase);
		Actor* rider = ActorFor(entry.rider);
		TravellerEligibility::Candidate candidate;
		if (!horse || !rider || !Suitable(entry, false, nullptr, &candidate) || ActorIsRiding(entry.rider)
			|| RideRequests::DriverQueued(entry.rider) || Claimed(entry.horse)) return;
		const bool alone = candidate.SelfLed();
		//a lone traveller rides one leg, a ride that ended is not restarted for it
		const UInt32* leg = alone ? LegFor(entry.rider) : nullptr;
		float remaining = alone ? LegRemaining(rider, candidate) : 0;
		if (alone && (!leg || *leg || remaining <= 0)) return;
		float dx = horse->position.x - rider->position.x, dy = horse->position.y - rider->position.y;
		if (dx * dx + dy * dy > 400.0f * 400.0f) return;
		RideRequest request;
		request.vehicle = horse;
		request.driver = rider;
		request.source = kRide_Traveller;
		request.navMode = kNav_Destination;
		request.destRefID = alone ? candidate.destinationID : entry.leader;
		request.groupLeaderVehID = alone ? 0 : entry.leader;
		const unsigned slot = alone ? 0 : SlotFor(entry);
		request.groupSide = alone ? 0 : slot & 1 ? -kSlotSide
												 : kSlotSide;
		request.groupBack = alone ? 0 : kSlotBack * (1 + slot / 2);
		request.cruise = alone && PeopleAfoot(rider) ? kAfootPace : Traffic::HorseCruise(horse);
		const char* error = nullptr;
		bool started = StartRide(request, &error);
		if (epoch != s_epoch) return;
		if (started) {
			if (UInt32* current = alone ? LegFor(entry.rider) : nullptr) *current = candidate.destinationID;
			if (alone)
				Log("travellers: %08X rides %08X alone to %08X, %.0f to go", entry.rider, entry.horse,
					candidate.destinationID, remaining);
			else Log("travellers: %08X rides %08X with leader %08X", entry.rider, entry.horse, entry.leader);
			TrafficNotices::Spawned(horse->position, horse, rider);
		}
		else Log("travellers: ride refused (%s)", error ? error : "unknown");
	}

	static void UpdateAttached(UInt32 key, bool scan)
	{
		const UInt32 epoch = s_epoch;
		Entry entry;
		if (!TravellerLedger::Get(key, entry) || !entry.horse || entry.fate != Fate::Available) {
			Forget(key);
			return;
		}
		if (!entry.horseBase) {
			entry.horse = 0;
			TravellerLedger::Put(entry);
			Forget(key);
			return;
		}
		if (HorseTakeover::Waiting(entry.horse)) return;
		if (Claimed(entry.horse)) { End(entry, Fate::Claimed); return; }
		Actor* rider = ActorFor(entry.rider);
		Actor* horse = ActorFor(entry.horse, entry.horseBase);
		if (rider && rider->GetDead()) { End(entry, Fate::RiderDead); return; }
		if (horse && horse->GetDead()) { End(entry, Fate::HorseDead); return; }
		for (unsigned i = 0; i < kMaxAttached; ++i) {
			if (s_attached[i] == key && s_retiring[i]) {
				Retire(entry, "retirement in progress");
				return;
			}
		}
		const char* reason = "horse missing, disabled or in combat";
		TravellerEligibility::Candidate candidate;
		if (!horse || horse->GetDisabled() || horse->isInCombat
			|| !Suitable(entry, RideVehicleRidden(entry.horse), &reason, &candidate)) {
			Retire(entry, reason);
			return;
		}
		const UInt32* leg = candidate.SelfLed() ? LegFor(key) : nullptr;
		if (scan && candidate.SelfLed() && RideStateForVehicle(entry.horse))
			SetRideCruise(entry.horse, PeopleAfoot(rider) ? kAfootPace : Traffic::HorseCruise(horse));
		if (leg && *leg && RideStateForVehicle(entry.horse)) {
			if (*leg != candidate.destinationID) {
				Retire(entry, "leg destination changed");
				return;
			}
			if (LegRemaining(rider, candidate) <= 0) {
				Log("travellers: %08X arrived at %08X, steps off", entry.rider, *leg);
				Retire(entry, "leg arrived");
				return;
			}
		}
		if (!RideStateForVehicle(entry.horse)) {
			//remount only unseen; a horse left behind never teleports after its rider
			if (scan && !SpawnSafety::InView(horse) && !SpawnSafety::InView(rider)) Begin(entry);
			if (epoch != s_epoch) return;
			if (!RideStateForVehicle(entry.horse)) Retire(entry, "ride ended");
		}
	}

	//discover runs on the 2 s scan, so this logs one line per scan at most
	static void Report(const Rejections& tally)
	{
		if (tally.Same(s_reported)) return;
		s_reported = tally;
		char line[640];
		int used = snprintf(line, sizeof line, "travellers: scan %u actors, rejected:", tally.actors);
		for (unsigned i = 0; i < tally.used && used > 0 && (size_t)used < sizeof line; ++i)
			used += snprintf(line + used, sizeof line - used, "%s %s %u", i ? "," : "",
				tally.reasons[i], tally.counts[i]);
		if (!tally.used && used > 0 && (size_t)used < sizeof line)
			snprintf(line + used, sizeof line - used, " none");
		Log("%s", line);
	}

	static void Discover()
	{
		if (!Traffic::Enabled() || !TravellerSettings::Current().enabled || !TravellerSources::Ready()
			|| Racing::Active() || !Traffic::WorldAllowed() || !Traffic::SpawnBudget()) return;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player || !player->parentCell || player->parentCell->IsInterior()) return;
		UInt32 actors[512];
		UInt32 count = TravellerEligibility::Snapshot(actors, 512);
		struct Scan {
			Rejections tally;
			~Scan() { Report(tally); }
		} scan;
		scan.tally.actors = count;
		auto& tally = scan.tally;
		const UInt32 epoch = s_epoch;
		SpawnSafety::Begin(true);
		for (UInt32 i = 0; i < count && epoch == s_epoch; ++i) {
			tally.actor = 0;
			if (!Traffic::SpawnBudget()) {
				tally.Add("spawn budget");
				return;
			}
			Actor* actor = ActorFor(actors[i]);
			tally.actor = actors[i];
			TravellerEligibility::Candidate candidate;
			if (!TravellerEligibility::Read(actor, candidate)) {
				tally.Add(candidate.rejection);
				continue;
			}
			if (!CategoryOn(candidate.category)) {
				tally.Add("category off");
				continue;
			}
			if (!TravellerSources::Allows(actor)) {
				tally.Add("source filter");
				continue;
			}
			if (ActorIsRiding(candidate.actorID) || RideRequests::DriverQueued(candidate.actorID)) {
				tally.Add("already riding");
				continue;
			}
			Entry entry;
			if (!TravellerLedger::Get(candidate.actorID, entry)) {
				entry.leader = candidate.leaderID;
				entry.rider = candidate.actorID;
				entry.riderBase = actor->baseForm->refID;
				//a group rides or walks as one, every rider of it holds its leader's roll
				if (!TravellerLedger::GroupRoll(candidate.leaderID, entry.roll))
					entry.roll = (float)((double)rand() / ((double)RAND_MAX + 1.0) * 100.0);
				if (!TravellerLedger::Put(entry)) {
					tally.Add("ledger refused");
					continue;
				}
			}
			if (entry.horse) {
				tally.Add("has a horse");
				continue;
			}
			if (entry.fate != Fate::Available) {
				tally.Add("fate decided");
				continue;
			}
			if (CoolingDown(entry.rider)) {
				tally.Add("cooling down");
				continue;
			}
			const char* why = nullptr;
			if (!Suitable(entry, false, &why)) {
				tally.Add(why);
				continue;
			}
			if (candidate.SelfLed() && LegRemaining(actor, candidate) < kLegMinimum) {
				tally.Add("leg too short");
				continue;
			}
			player = PlayerCharacter::GetSingleton();
			if (!player) return;
			float dx = actor->position.x - player->position.x, dy = actor->position.y - player->position.y;
			float distance2 = dx * dx + dy * dy;
			if (distance2 < 1000.0f * 1000.0f) {
				tally.Add("near the player");
				continue;
			}
			if (distance2 > 6000.0f * 6000.0f) {
				tally.Add("far from the player");
				continue;
			}
			if (SpawnSafety::PointInView(actor->position)) {
				tally.Add("in view");
				continue;
			}
			why = nullptr;
			if (!SpawnSafety::Clear(actor->position, &why)) {
				tally.Add(why ? why : "spawn blocked");
				continue;
			}
			if (!entry.horseBase) entry.horseBase = TravellerSources::PickHorse();
			if (!entry.horseBase || !TravellerLedger::Put(entry) || !Track(entry.rider)) {
				tally.Add("no horse slot");
				continue;
			}
			UInt32 horseID = TravellerHorseSpawn::Create(entry.horseBase, entry.rider);
			if (epoch != s_epoch) return;
			if (!horseID) {
				Forget(entry.rider);
				tally.Add("horse placement failed");
				continue;
			}
			entry.horse = horseID;
			if (!TravellerLedger::Put(entry)) {
				Forget(entry.rider);
				if (Actor* horse = ActorFor(horseID, entry.horseBase)) SafeDeleteSpawnedRef(horse);
				return;
			}
			Actor* horse = ActorFor(horseID, entry.horseBase);
			actor = ActorFor(entry.rider);
			if (horse && actor) TrafficOwnership::Assign(horse, actor);
			if (epoch != s_epoch) return;
			Begin(entry);
		}
	}

	void ProcessSettings()
	{
		if (TravellerSettings::ProcessPending()) TravellerSources::InitOrReload();
	}

	void Init() { TravellerSettings::Init(); ProcessSettings(); }
	void Reload() { TravellerSettings::Reload(); ProcessSettings(); }

	void Reset()
	{
		++s_epoch;
		for (UInt32& id : s_attached) id = 0;
		for (bool& retiring : s_retiring) retiring = false;
		for (UInt32& leg : s_legs) leg = 0;
		for (UInt8& slot : s_slots) slot = 0;
		s_reported = {};
		s_met.clear();
		for (auto& slot : s_cooldowns) slot = {};
		TravellerLedger::Clear();
		s_scan = s_tick = 0;
		s_restore = true;
	}

	void Update(float dt)
	{
		if (s_updating || !std::isfinite(dt) || dt <= 0) return;
		s_updating = true;
		struct Guard { ~Guard() { s_updating = false; } } guard;
		for (auto& slot : s_cooldowns) slot.remaining = std::fmax(0.0f, slot.remaining - dt);
		ProcessSettings();
		if (s_restore) {
			TravellerLedger::CopyAttached(s_attached, kMaxAttached);
			s_restore = false;
		}
		s_scan -= dt;
		s_tick -= dt;
		if (s_tick > 0) return;
		s_tick = 0.25f;
		bool scan = s_scan <= 0;
		if (scan) s_scan = 2.0f;
		UInt32 keys[kMaxAttached];
		for (unsigned i = 0; i < kMaxAttached; ++i) keys[i] = s_attached[i];
		const UInt32 epoch = s_epoch;
		for (UInt32 key : keys) {
			if (key) UpdateAttached(key, scan);
			if (epoch != s_epoch) return;
		}
		if (scan) Discover();
	}
}
