#include "nvse/PluginAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "VehicleAwards.h"
#include "VehicleAwardPolicy.h"
#include "AwardNotification.h"
#include "HorseOwnershipPolicy.h"
#include "VehicleDelivery.h"
#include "VehicleAccess.h"
#include "VehicleProfiles.h"
#include "SceneApi.h"
#include "SpawnRetirement.h"
#include "RaceTravel.h"
#include "RaceRewards.h"
#include "FormName.h"
#include "Log.h"
#include <cmath>

namespace Drivables::VehicleAwards {
	using VehicleAwardPolicy::Award;
	using VehicleAwardPolicy::State;
	namespace P = VehicleAwardPolicy;

	static const struct Reward {
		uint32_t base;
		const char* name;
		const char* requirement;
		uint32_t quest;
	} kRewards[P::Count] = {
		{0xDB0, "Shuriken", "WIN A MOTORCYCLE RACE", 0},
		{0x24BA71, "Nuka-Cola Monster Truck", "WIN NUKA-COLA SPEEDWAY", 0},
		{0x24BA72, "Sunset Sarsaparilla Monster Truck", "COMPLETE A VALUABLE LESSON", 0x105998},
		{0xDC0, "Observation Balloon", "COMPLETE COME FLY WITH ME", 0x80664},
		{0xD91, "Brotherhood Vertibird", "COMPLETE STILL IN THE DARK", 0x15D79D},
		{0x24BA75, "Supercharged Highwayman", "FINISH ON THE PODIUM IN ALL SIX RACES", 0},
		{0xDB4, "Khan Scrambler", "COMPLETE OH MY PAPA", 0x140C3A}};

	static const char* const kExternalNames[] = {"Formula Racer", "Hover Bike", "B-29", "Alien Craft"};
	static State s_state, s_before;
	static HorseOwnershipPolicy::LoadState s_load;
	static uint32_t s_generation, s_khan;
	static bool s_bound, s_loading, s_claiming, s_updating;
	static float s_wait;

	static Award Find(uint32_t base)
	{
		uint32_t local = BuiltinVehicleLow(base);
		for (uint8_t i = 0; i < P::Khan; ++i)
			if (local == kRewards[i].base) return static_cast<Award>(i);
		return P::Count;
	}

	static bool QuestComplete(uint32_t id)
	{
		auto* form = LookupForm(id);
		if (!form || form->typeID != kFormType_TESQuest) return false;
		//getquestcompleted at 0x59e400 tests the sdk's questflags byte at +0x3c
		uint8_t flags = static_cast<TESQuest*>(form)->questFlags;
		return (flags & (TESQuest::kFlag_Completed | TESQuest::kFlag_Failed)) == TESQuest::kFlag_Completed;
	}

	static void Acknowledge()
	{
		if (AwardNotification::DismissIfDisabled()) {
			s_state.shown = s_state.earned;
			return;
		}
		uint32_t token = AwardNotification::TakeShown();
		if (token && token <= 11) s_state.shown |= uint16_t((1u << (token - 1)) & s_state.earned);
	}

	static void QueueNotices()
	{
		if (s_loading || s_state.invalid) return;
		Acknowledge();
		for (uint8_t i = 0; i < 11; ++i) {
			if (!(s_state.earned & ~s_state.shown & (1u << i))) continue;
			const char* name = i < P::Count ? kRewards[i].name : kExternalNames[i - P::Count];
			const char* detail = i == P::Khan              ? "Your bike by Papa's longhouse is in your garage now."
				: i >= HoverBike                           ? "It's in your garage now."
				: i == P::NukaTruck || i == P::SunsetTruck ? "In your garage. Collect it inside the Thunderdome."
														   : "In your garage. Ready to collect.";
			AwardNotification::Enqueue(i + 1, name, detail);
		}
	}

	void Bind(uint32_t modIndex, uint32_t khanRewardLocal)
	{
		s_bound = modIndex < 0xFF;
		s_khan = s_bound ? (modIndex << 24) | (khanRewardLocal & 0xFFFFFF) : 0;
	}

	void Notify(Notice notice)
	{
		if (s_loading || s_state.invalid || notice < Formula || notice > Alien) return;
		s_state.earned |= uint16_t(1u << notice);
		QueueNotices();
	}

	void NotifyGift(uint32_t id)
	{
		if (s_loading || !s_bound || !VehicleAccess::IsRetained(id)) return;
		auto* form = LookupForm(id);
		if (!form || form->typeID != kFormType_TESObjectREFR) return;
		auto* ref = static_cast<TESObjectREFR*>(form);
		if (ref->IsDeleted() || ref->IsDestroyed() || !ref->baseForm) return;
		uint32_t base = ref->baseForm->refID, low = BuiltinVehicleLow(base);
		constexpr uint32_t kScrambler = 0xDB4, kHoverBike = 0xB2D, kBomber = 0xC39, kAlienCraft = 0xC6A;
		if (Handles(base) || RaceRewards::IsFormula(base) || low == kScrambler
			|| low == kHoverBike || low == kBomber || low == kAlienCraft) return;
		const char* name = FormFullName(ref->baseForm);
		AwardNotification::Enqueue(id | 0x80000000u, name && *name ? name : "Vehicle",
			"It's in your garage now.");
	}

	void RecordFinish(const char* course, bool motorcycle, bool finished, bool dnf, bool estimated,
		uint32_t place, uint32_t entrants)
	{
		if (s_loading || !s_bound) return;
		P::RecordFinish(s_state, course, motorcycle, finished, dnf, estimated, place, entrants);
		QueueNotices();
	}

	static void GrantKhan()
	{
		if (s_state.awards[P::Khan] != P::Available || !s_khan || s_claiming) return;
		auto* form = LookupForm(s_khan);
		if (!form || form->typeID != kFormType_TESObjectREFR) return;
		auto* ref = static_cast<TESObjectREFR*>(form);
		if (ref->IsDeleted() || ref->IsDestroyed() || !ref->baseForm
			|| BuiltinVehicleLow(ref->baseForm->refID) != kRewards[P::Khan].base) return;
		uint32_t generation = s_generation, id = ref->refID;
		s_claiming = true;
		s_state.awards[P::Khan] = P::Claimed;
		s_state.earned |= uint16_t(1u << P::Khan);
		bool acquired = VehicleAccess::IsRetained(id) || VehicleAccess::GiveToPlayer(id);
		if (generation != s_generation) return;
		if (!acquired) {
			s_state.awards[P::Khan] = P::Available;
			s_state.earned &= uint16_t(~(1u << P::Khan));
			s_state.shown &= s_state.earned;
		}
		s_claiming = false;
	}

	void Update(float dt)
	{
		if (s_loading || s_state.invalid || s_updating) return;
		Acknowledge();
		if (!s_bound) return;
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		s_wait -= dt;
		if (s_wait > 0) return;
		s_wait = 1.f;
		s_updating = true;
		uint32_t generation = s_generation;
		for (uint8_t i = 0; i < P::Count; ++i)
			if (s_state.awards[i] == P::Locked && kRewards[i].quest && QuestComplete(kRewards[i].quest))
				P::Unlock(s_state, static_cast<Award>(i));
		GrantKhan();
		if (generation != s_generation) return;
		QueueNotices();
		s_updating = false;
	}

	bool Handles(uint32_t base) { return Find(base) != P::Count; }

	bool Available(uint32_t base)
	{
		Award award = Find(base);
		return award != P::Count && !s_loading && !s_state.invalid && s_state.awards[award] == P::Available;
	}

	const char* Refusal(uint32_t base)
	{
		Award award = Find(base);
		if (award == P::Count) return nullptr;
		if (s_loading || s_claiming) return "PRIZE CLAIM BUSY";
		if (s_state.invalid) return "VEHICLE AWARD SAVE DATA INVALID";
		if (s_state.awards[award] == P::Locked) return kRewards[award].requirement;
		if (s_state.awards[award] == P::Claimed) return "AWARD ALREADY COLLECTED - USE YOUR GARAGE";
		return nullptr;
	}

	const char* Status(uint32_t base)
	{
		if (!Handles(base)) return nullptr;
		const char* refusal = Refusal(base);
		return refusal ? refusal : "GARAGE AWARD - READY TO COLLECT";
	}

	uint32_t Claim(uint32_t base, const char** failure)
	{
		const char* ignored = nullptr;
		if (!failure) failure = &ignored;
		*failure = Refusal(base);
		if (*failure) return 0;
		Award award = Find(base);
		if (award == P::Count) {
			*failure = "NOT A VEHICLE AWARD";
			return 0;
		}
		if (RaceTravel::Busy() || Racing::LoadedCourse()) {
			*failure = "RETURN FROM THE RACE TO COLLECT YOUR AWARD";
			return 0;
		}
		uint32_t generation = s_generation;
		s_claiming = true;
		s_state.awards[award] = P::Claimed;
		uint32_t id = VehicleDelivery::DeliverReward(base, failure);
		if (generation != s_generation) {
			*failure = "WORLD CHANGED DURING CLAIM";
			return 0;
		}
		if (id) {
			bool acquired = VehicleAccess::GiveToPlayer(id);
			if (generation != s_generation) {
				*failure = "WORLD CHANGED DURING CLAIM";
				return 0;
			}
			if (!acquired) {
				auto* form = LookupForm(id);
				auto* ref = form && form->typeID == kFormType_TESObjectREFR ? static_cast<TESObjectREFR*>(form) : nullptr;
				bool removed = ref && ref->baseForm && ref->baseForm->refID == base && SafeDeleteSpawnedRef(ref);
				if (generation != s_generation) {
					*failure = "WORLD CHANGED DURING CLAIM";
					return 0;
				}
				if (removed) s_state.awards[award] = P::Available;
				s_claiming = false;
				*failure = removed ? "GARAGE REGISTRATION FAILED - TRY AGAIN" : "AWARD DELIVERY FAILED - CLAIM HELD TO PREVENT DUPLICATION";
				return 0;
			}
			*failure = nullptr;
		} else s_state.awards[award] = P::Available;
		s_claiming = false;
		if (id) Log("vehicle award: collected %08X as %08X", base, id);
		return id;
	}

	void Save(NVSESerializationInterface* ser)
	{
		Acknowledge();
		uint8_t bytes[P::kRecordBytes];
		P::Encode(s_state, bytes);
		if (ser->OpenRecord(kRecordType, P::kRecordVersion)) ser->WriteRecordData(bytes, sizeof bytes);
	}

	void Load(NVSESerializationInterface* ser, uint32_t version, uint32_t length)
	{
		uint8_t bytes[P::kRecordBytes]{};
		if (!s_load.ClaimRecord() || version != P::kRecordVersion || length != sizeof bytes
			|| ser->ReadRecordData(bytes, sizeof bytes) != sizeof bytes || !P::Decode(s_state, bytes)) {
			s_state = {};
			s_state.invalid = true;
			Log("vehicle awards: rejected save record version %u length %u", version, length);
		}
	}

	static void ResetTransient()
	{
		++s_generation;
		s_claiming = s_updating = false;
		s_wait = 0;
		AwardNotification::Reset();
	}

	void PrepareLoad()
	{
		ResetTransient();
		s_load.CallbackStarted();
		s_state = {};
	}

	void OnWorldReset(bool loadingSave)
	{
		Acknowledge();
		ResetTransient();
		s_loading = loadingSave;
		if (loadingSave) {
			s_before = s_state;
			s_load.BeginAttempt();
		} else ClearPersistent(false);
	}

	void OnPostLoad(bool succeeded)
	{
		ResetTransient();
		auto action = s_load.Finish(succeeded);
		if (action == HorseOwnershipPolicy::kLoadFinishRestore) s_state = s_before;
		else if (action == HorseOwnershipPolicy::kLoadFinishClear) s_state = {};
		s_loading = false;
		QueueNotices();
	}

	void ClearPersistent(bool loadingSave)
	{
		ResetTransient();
		s_state = {};
		if (loadingSave && s_load.SyntheticNewGame()) return;
		s_before = {};
		s_loading = false;
		s_load.Reset();
	}
}
