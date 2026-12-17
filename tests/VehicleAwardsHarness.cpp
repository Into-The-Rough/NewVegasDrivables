#include "Boundary.h"
#include "VehicleAwards.h"
#include "VehicleAwardPolicy.h"
#include "AwardNotification.h"
#include <cassert>
#include <cstdio>
#include <map>
#include <thread>
#include <atomic>

namespace A = Drivables::VehicleAwards;
namespace P = Drivables::VehicleAwardPolicy;
namespace N = Drivables::AwardNotification;
static constexpr unsigned prefix = 0x2C000000;
static unsigned deliveries, owned;
static bool failed, racing, failOwnership, failCleanup;
static unsigned cleanups;
static char giftName[64] = "Leader Motorcycle";
static TESForm createdBase;
static TESObjectREFR createdRef;
static std::function<void()> callback, transferCallback, cleanupCallback;
static std::map<unsigned, TESForm*> forms;
static std::map<unsigned, bool> retained;

void Log(const char*, ...) {}

namespace Drivables {
	Config s_cfgGlobal;

	TESForm* LookupForm(unsigned id)
	{
		auto i = forms.find(id);
		return i == forms.end() ? nullptr : i->second;
	}

	bool SafeDeleteSpawnedRef(TESObjectREFR* ref, float)
	{
		++cleanups;
		if (cleanupCallback) cleanupCallback();
		if (failCleanup) return false;
		forms.erase(ref->refID);
		retained.erase(ref->refID);
		return true;
	}

	const char* FormFullName(TESForm*) { return giftName; }

	namespace RaceRewards {
		bool IsFormula(unsigned id)
		{
			unsigned low = id & 0xFFFFFF;
			return (id & 0xFF000000) == prefix && (low == 0xBBB || (low >= 0xBBD && low <= 0xBBF));
		}
	}

	unsigned BuiltinVehicleLow(unsigned id) { return (id & 0xFF000000) == prefix ? id & 0xFFFFFF : 0; }

	namespace RaceTravel {
		bool Busy() { return racing; }

		bool InPlainWorld() { return racing; }
	}

	namespace Racing {
		void* LoadedCourse() { return racing ? reinterpret_cast<void*>(1) : nullptr; }
	}

	namespace VehicleAccess {
		bool GiveToPlayer(unsigned id)
		{
			if (transferCallback) transferCallback();
			if (failOwnership) return false;
			++owned;
			retained[id] = true;
			return true;
		}

		bool IsRetained(unsigned id) { return retained[id]; }
	}

	namespace VehicleDelivery {
		unsigned DeliverReward(unsigned base, const char** failure)
		{
			++deliveries;
			createdBase.refID = base;
			createdRef.baseForm = &createdBase;
			createdRef.refID = 0xFF000001;
			createdRef.typeID = kFormType_TESObjectREFR;
			forms[createdRef.refID] = &createdRef;
			if (callback) callback();
			if (failed) {
				*failure = "NO CLEAR GROUND";
				return 0;
			}
			return 0xFF000001;
		}
	}
}

static void Reset()
{
	Drivables::s_cfgGlobal.ridePopups = true;
	A::ClearPersistent(false);
	A::Bind(0x2C);
	failed = racing = failOwnership = failCleanup = false;
	cleanups = 0;
	cleanupCallback = {};
	callback = transferCallback = {};
	deliveries = owned = 0;
	forms.clear();
	retained.clear();
}

static void Finish(const char* name, unsigned place = 1, bool motorcycle = false)
{
	A::RecordFinish(name, motorcycle, true, false, false, place, 8);
}

int main()
{
	constexpr unsigned bike = prefix | 0xDB0, nuka = prefix | 0x24BA71, highway = prefix | 0x24BA75;
	Reset();
	assert(A::Handles(bike) && !A::Handles(0xDB0) && !A::Handles(prefix | 0xDB4));
	assert(!A::Available(bike));
	A::RecordFinish("Mojave Oval", true, true, false, true, 1, 8);
	A::RecordFinish("Mojave Oval", true, true, true, false, 1, 8);
	A::RecordFinish("Mojave Oval", true, false, false, false, 1, 8);
	A::RecordFinish("Mojave Oval", true, true, false, false, 1, 1);
	assert(!A::Available(bike));
	Finish("Mojave Oval", 2, true);
	assert(!A::Available(bike));
	Finish("Mojave Oval", 1, true);
	assert(A::Available(bike) && !A::Available(nuka));
	Finish("Nuka-Cola Speedway", 2);
	assert(!A::Available(nuka));
	Finish("Nuka-Cola Speedway");
	assert(A::Available(nuka));
	Finish("Mojave Cycle Circuit", 3);
	Finish("Ivanpah Buggy Race", 2);
	Finish("Mojave Steeplechase", 3);
	Finish("Other", 1);
	assert(!A::Available(highway));
	Finish("The Repconn Arena", 3);
	assert(A::Available(highway));
	A::OnWorldReset(true);
	A::ClearPersistent(true);
	A::OnPostLoad(false);
	assert(A::Available(highway));
	A::OnWorldReset(true);
	A::OnPostLoad(false);
	assert(A::Available(highway));
	const char* failure = nullptr;
	failed = true;
	assert(!A::Claim(bike, &failure) && failure && A::Available(bike));
	failed = false;
	callback = [&] {
		assert(!A::Claim(bike, nullptr));
		assert(!A::Claim(nuka, nullptr));
		NVSESerializationInterface reserved;
		A::Save(&reserved);
		uint8_t encoded[P::kRecordBytes];
		std::memcpy(encoded, reserved.data.data(), sizeof encoded);
		P::State state;
		assert(P::Decode(state, encoded) && state.awards[P::Shuriken] == P::Claimed);
	};
	assert(A::Claim(bike, &failure) && !failure && !A::Available(bike));
	assert(!A::Claim(bike, nullptr));
	assert(deliveries == 2 && owned == 1);
	callback = {};
	NVSESerializationInterface save;
	A::Save(&save);
	A::OnWorldReset(true);
	A::PrepareLoad();
	A::Load(&save, P::kRecordVersion, save.data.size());
	A::OnPostLoad(true);
	assert(!A::Available(bike) && A::Available(highway));
	A::OnWorldReset(true);
	A::PrepareLoad();
	NVSESerializationInterface broken;
	broken.data = {0};
	A::Load(&broken, P::kRecordVersion, 1);
	A::OnPostLoad(false);
	assert(A::Available(highway));
	A::OnWorldReset(true);
	A::PrepareLoad();
	save.cursor = 0;
	A::Load(&save, P::kRecordVersion, save.data.size());
	save.cursor = 0;
	A::Load(&save, P::kRecordVersion, save.data.size());
	A::OnPostLoad(true);
	assert(!A::Available(highway));
	assert(std::strstr(A::Refusal(highway), "INVALID"));
	Reset();
	Finish("Mojave Oval", 1, true);
	callback = [] {
		A::OnWorldReset(false);
	};
	assert(!A::Claim(bike, &failure));
	assert(!A::Available(bike));
	callback = {};
	Finish("Mojave Oval", 1, true);
	assert(A::Claim(bike, nullptr));

	Reset();
	TESQuest quest;
	quest.typeID = kFormType_TESQuest;
	quest.questFlags = TESQuest::kFlag_Completed | TESQuest::kFlag_Failed;
	forms[0x80664] = &quest;
	A::Update(1);
	assert(!A::Available(prefix | 0xDC0));
	quest.questFlags = TESQuest::kFlag_Completed;
	A::Update(1);
	assert(A::Available(prefix | 0xDC0));
	forms[0x140C3A] = &quest;
	TESForm base;
	base.refID = prefix | 0xDB4;
	TESObjectREFR scrambler;
	scrambler.typeID = kFormType_TESObjectREFR;
	scrambler.refID = prefix | 0xDCA;
	scrambler.baseForm = &base;
	forms[scrambler.refID] = &scrambler;
	scrambler.destroyed = true;
	A::Update(1);
	assert(!owned && !deliveries);
	scrambler.destroyed = false;
	Drivables::s_cfgGlobal.ridePopups = false;
	failOwnership = true;
	transferCallback = [&] {
		A::Save(&save);
	};
	A::Update(1);
	Drivables::s_cfgGlobal.ridePopups = true;
	A::Save(&save);
	uint8_t khanBytes[P::kRecordBytes];
	std::memcpy(khanBytes, save.data.data(), sizeof khanBytes);
	P::State khanState;
	assert(P::Decode(khanState, khanBytes) && khanState.awards[P::Khan] == P::Available);
	transferCallback = {};
	failOwnership = false;
	A::Update(1);
	assert(owned == 1 && !deliveries && retained[scrambler.refID]);
	A::Update(1);
	assert(owned == 1);
	A::ClearPersistent(false);
	A::Update(1);
	assert(owned == 1 && !deliveries);
	A::OnWorldReset(true);
	A::OnPostLoad(true);
	assert(!A::Available(prefix | 0xDC0));

	Reset();
	A::Notify(A::Formula);
	N::Card card;
	N::Update(1, false);
	assert(!N::CurrentCard(card));
	A::Save(&save);
	A::OnWorldReset(true);
	A::PrepareLoad();
	A::Load(&save, P::kRecordVersion, save.data.size());
	A::OnPostLoad(true);
	N::Update(.1f, true);
	assert(N::CurrentCard(card) && std::strstr(card.name, "Formula"));
	uint64_t stale = card.serial;
	N::Rendered(card.serial);
	N::Update(.1f, true);
	A::Update(1);
	A::Save(&save);
	A::OnWorldReset(true);
	A::PrepareLoad();
	A::Load(&save, P::kRecordVersion, save.data.size());
	A::OnPostLoad(true);
	A::Notify(A::Formula);
	N::Update(.1f, true);
	assert(!N::CurrentCard(card));
	A::Notify(A::B29);
	N::Rendered(stale);
	N::Update(.1f, true);
	assert(N::CurrentCard(card) && card.serial != stale && !N::TakeShown());
	N::Rendered(stale);
	N::Update(.1f, true);
	assert(!N::TakeShown());
	N::Rendered(card.serial);
	N::Update(.1f, true);
	assert(N::TakeShown() == A::B29 + 1);

	Reset();
	Finish("Mojave Oval", 1, true);
	failOwnership = true;
	assert(!A::Claim(bike, &failure) && A::Available(bike) && cleanups == 1);
	assert(std::strstr(failure, "TRY AGAIN"));
	failCleanup = true;
	assert(!A::Claim(bike, &failure) && !A::Available(bike) && cleanups == 2);
	assert(std::strstr(failure, "CLAIM HELD"));
	unsigned attempts = deliveries;
	assert(!A::Claim(bike, nullptr) && deliveries == attempts);
	Reset();
	Finish("Mojave Oval", 1, true);
	failOwnership = true;
	transferCallback = [] {
		A::OnWorldReset(false);
	};
	assert(!A::Claim(bike, nullptr) && !A::Available(bike) && !cleanups);
	transferCallback = {};
	Finish("Mojave Oval", 1, true);
	cleanupCallback = [] {
		A::OnWorldReset(false);
	};
	assert(!A::Claim(bike, nullptr) && !A::Available(bike) && cleanups == 1);
	cleanupCallback = {};
	failOwnership = false;
	Finish("Mojave Oval", 1, true);
	assert(A::Claim(bike, nullptr));

	P::State policy;
	uint8_t bytes[P::kRecordBytes]{};
	P::Encode(policy, bytes);
	bytes[P::Count + 4] = 0x80;
	assert(!P::Decode(policy, bytes) && policy.invalid);
	policy = {};
	P::Encode(policy, bytes);
	bytes[P::Shuriken] = 9;
	assert(!P::Decode(policy, bytes));
	policy = {};
	P::Encode(policy, bytes);
	bytes[P::Highwayman] = P::Available;
	assert(!P::Decode(policy, bytes));

	Reset();
	createdBase.refID = prefix | 0xA11;
	createdRef.baseForm = &createdBase;
	createdRef.refID = 0xFF000001;
	createdRef.typeID = kFormType_TESObjectREFR;
	forms[createdRef.refID] = &createdRef;
	A::NotifyGift(createdRef.refID);
	N::Update(.1f, true);
	assert(!N::CurrentCard(card));
	retained[createdRef.refID] = true;
	for (unsigned low : {0xDB0, 0x24BA71, 0x24BA72, 0xDC0, 0xD91, 0x24BA75,
			 0xDB4, 0xB2D, 0xC39, 0xC6A, 0xBBB, 0xBBD, 0xBBE, 0xBBF}) {
		createdBase.refID = prefix | low;
		A::NotifyGift(createdRef.refID);
		N::Update(.1f, true);
		assert(!N::CurrentCard(card));
	}
	createdBase.refID = prefix | 0xA11;
	A::NotifyGift(createdRef.refID);
	A::NotifyGift(createdRef.refID);
	std::strcpy(giftName, "Changed after queue");
	N::Update(.1f, true);
	assert(N::CurrentCard(card) && !std::strcmp(card.name, "Leader Motorcycle"));
	N::Rendered(card.serial);
	N::Update(.1f, true);
	A::Update(1);
	A::Save(&save);
	uint8_t encoded[P::kRecordBytes];
	std::memcpy(encoded, save.data.data(), sizeof encoded);
	P::State giftState;
	assert(P::Decode(giftState, encoded) && !giftState.earned && !giftState.shown);
	for (unsigned i = 0; i < 70; ++i) N::Update(.1f, true);
	assert(N::CurrentCard(card) && card.alpha == 1.f);
	for (unsigned i = 0; i < 70; ++i) {
		N::Rendered(card.serial);
		N::Update(.1f, true);
	}
	assert(!N::CurrentCard(card));

	Finish("Mojave Oval", 1, true);
	N::Update(.1f, true);
	assert(N::CurrentCard(card) && !std::strcmp(card.name, "Shuriken"));
	stale = card.serial;
	A::NotifyGift(createdRef.refID);
	A::Notify(A::Formula);
	Drivables::s_cfgGlobal.ridePopups = false;
	A::Update(.01f);
	assert(!N::HasCard() && !N::TakeShown());
	N::Rendered(stale);
	N::Update(.1f, false);
	A::NotifyGift(createdRef.refID);
	A::Notify(A::HoverBike);
	Finish("Nuka-Cola Speedway");
	A::Save(&save);
	std::memcpy(encoded, save.data.data(), sizeof encoded);
	P::State muted;
	assert(P::Decode(muted, encoded));
	assert(muted.shown == muted.earned && muted.earned == ((1u << P::Shuriken) | (1u << P::NukaTruck) | (1u << A::Formula) | (1u << A::HoverBike)));
	Drivables::s_cfgGlobal.ridePopups = true;
	A::Update(1);
	N::Update(.1f, true);
	assert(!N::CurrentCard(card));
	A::OnWorldReset(true);
	A::PrepareLoad();
	A::Load(&save, P::kRecordVersion, save.data.size());
	A::OnPostLoad(true);
	assert(A::Available(bike) && A::Available(nuka));
	A::Notify(A::Formula);
	N::Update(.1f, true);
	assert(!N::CurrentCard(card));
	assert(A::Claim(bike, nullptr));
	A::Notify(A::Alien);
	N::Update(.1f, true);
	assert(N::CurrentCard(card) && !std::strcmp(card.name, "Alien Craft") && card.serial != stale);
	N::Rendered(stale);
	N::Update(.1f, true);
	assert(!N::TakeShown());
	N::Rendered(card.serial);
	N::Update(.1f, true);
	assert(N::TakeShown() == A::Alien + 1);

	N::Reset();
	std::atomic<bool> done{false};
	std::thread render([&] { while (!done.load()) { N::Card copied; if (N::CurrentCard(copied)) N::Rendered(copied.serial); } });
	for (unsigned i = 0; i < 1000; ++i) {
		N::Enqueue(1, "A vehicle", "In your garage.");
		N::Update(.1f, true);
		N::TakeShown();
		if (!(i % 100)) N::Reset();
	}
	done = true;
	render.join();
	std::puts("Vehicle award and notification runtime fixtures passed");
}
