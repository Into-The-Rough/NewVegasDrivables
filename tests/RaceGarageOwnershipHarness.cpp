#include <cassert>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <cstring>
#include <map>
#include <vector>
#include "dynamics/RaceCore.h"
#include "drivables/RepconnArenaRace.h"
using UInt32 = unsigned;

struct TESForm { unsigned refID = 0; };

struct NVSESerializationInterface {
	std::vector<unsigned char> data;
	unsigned position = 0, type = 0, version = 0;

	bool OpenRecord(unsigned t, unsigned v)
	{
		data.clear();
		position = 0;
		type = t;
		version = v;
		return true;
	}

	void WriteRecordData(const void* value, unsigned size)
	{
		const auto* bytes = static_cast<const unsigned char*>(value);
		data.insert(data.end(), bytes, bytes + size);
	}

	void WriteRecord32(unsigned value) { WriteRecordData(&value, sizeof value); }

	unsigned ReadRecordData(void* value, unsigned size)
	{
		if (position + size > data.size()) return 0;
		std::memcpy(value, data.data() + position, size);
		position += size;
		return size;
	}

	unsigned ReadRecord32()
	{
		unsigned value = 0;
		ReadRecordData(&value, sizeof value);
		return value;
	}

	bool ResolveRefID(unsigned id, unsigned* result)
	{
		*result = id;
		return id != 0;
	}
};
struct Actor;

struct TESObjectREFR : TESForm {
	TESForm* baseForm = nullptr;
	TESForm* owner = nullptr;
	bool persistent = false;
	unsigned flags = 0;
	TESForm* parentCell = nullptr;
	RaceCore::Point position;

	TESForm* GetOwner() { return owner; }

	bool IsPersistent() { return persistent; }

	bool IsOwnedByActor(Actor*, bool);
};

struct Actor : TESObjectREFR {};

struct PlayerCharacter : Actor { static PlayerCharacter* GetSingleton(); } pc;

PlayerCharacter* PlayerCharacter::GetSingleton() { return &pc; }

bool TESObjectREFR::IsOwnedByActor(Actor* who, bool) { return !owner || owner == who->baseForm; }

namespace Drivables {
	namespace ArenaVehicleAccess {
		bool IsLoan(unsigned) { return false; }
	}
	constexpr unsigned kModPrefix = 0x42000000;
	std::map<unsigned, TESObjectREFR> refs;
	std::map<unsigned, TESForm> bases;
	TESForm playerBase;

	TESObjectREFR* Ref(unsigned id)
	{
		auto found = refs.find(id);
		return found == refs.end() ? nullptr : &found->second;
	}

	TESObjectREFR* Resolve(unsigned id) { return Ref(id); }

	unsigned BuiltinVehicleLow(unsigned id) { return (id & 0xFF000000) == kModPrefix ? id & 0xFFFFFF : 0; }

	template<class... A> void Log(const char*, A...) {}
	template<class R> void ThisCall(unsigned address, TESObjectREFR* ref, bool persistent);

	namespace NativeOwnership {
		void Set(TESObjectREFR* ref, TESForm* owner) { ref->owner = owner; }
	}

	namespace VehicleGarage {
		unsigned tracked = 0;

		bool Track(unsigned)
		{
			++tracked;
			return true;
		}
	}

	namespace Racing {
		bool IsLoanVehicle(unsigned);
	}

	namespace VehicleAccess {
		struct Entry {
			bool retained = false, pendingTheft = false;
			unsigned stolenOwner = 0;
		};

		std::map<unsigned, Entry> s_entries;
		constexpr unsigned kMaxRecords = 4096;
		unsigned s_epoch = 0, s_scanAfter = 0;
		bool s_busy = false, s_loading = false, s_scan = false;

		const char* Fault(unsigned) { return nullptr; }

		void Mounted(unsigned);

		bool Retained(unsigned id)
		{
			auto found = s_entries.find(id);
			return found != s_entries.end() && found->second.retained;
		}
	}

	struct Action {
		char kind;
		unsigned id, base;
	};

	std::vector<Action> actions;
	std::function<void(char, unsigned)> callback;
	unsigned worldEpoch = 0, playerVehicle = 0;
	std::vector<unsigned> deleted;

	unsigned SpawnedActorWorld() { return worldEpoch; }

	unsigned GetPlayerVehicle() { return playerVehicle; }

	void SafeDeleteSpawnedRef(TESObjectREFR* ref) { deleted.push_back(ref->refID); }

	template<class R> void ThisCall(unsigned address, TESObjectREFR* ref, bool persistent)
	{
		assert(address == 0x565480);
		ref->persistent = persistent;
		if (!persistent) {
			unsigned id = ref->refID;
			actions.push_back({'r', id, ref->baseForm->refID});
			if (callback) callback('r', id);
		}
	}

	namespace RaceParkedVehicles {
		void Save(NVSESerializationInterface*) {}
	}

	void StopRideByVehicle(unsigned id, bool handover)
	{
		assert(!handover);
		actions.push_back({'s', id, 0});
		if (callback) callback('s', id);
	}

	namespace OneBody {
		void ForgetHull(unsigned id)
		{
			actions.push_back({'f', id, 0});
			if (callback) callback('f', id);
		}
	}

	namespace Racing {
		using namespace RaceCore;

		struct Racer {
			unsigned vehicle = 0, driver = 0, base = 0, driverBase = 0;

			struct { bool present = false; } car;

			bool owned = false, mounted = false, positioned = false, returning = false;
		};

		/*declarations*/
		static unsigned s_entrants = kEntrants;
		/*retire_function*/
		void Reset();

		/*race_functions*/
		void ResetLoanState() { /*reset_prefix*/ }

		void WorldResetBoundary()
		{
			++worldEpoch;
			ResetLoanState();
			for (auto& racer : s_racers) racer = {};
			s_cleanupCount = 0;
		}

		void Reset() { WorldResetBoundary(); }
	}

	namespace VehicleAccess { /*access_functions*/
	}
}

using namespace Drivables;
using namespace Drivables::Racing;

void Add(unsigned id, unsigned base)
{
	bases[base].refID = base;
	refs[id].refID = id;
	refs[id].baseForm = &bases[base];
}

void ResetFixture()
{
	callback = {};
	WorldResetBoundary();
	s_loanLoadPending = false;
	s_beforeLoanCount = 0;
	refs.clear();
	bases.clear();
	actions.clear();
	deleted.clear();
	playerVehicle = 0;
	VehicleAccess::s_entries.clear();
	VehicleGarage::tracked = 0;
	playerBase.refID = 1;
	pc.baseForm = &playerBase;
}

Racer RacerFor(unsigned slot, unsigned id)
{
	Add(id, kModPrefix | (0xE00 + slot));
	Add(id + 100, kModPrefix | (0xF00 + slot));
	Racer r;
	r.vehicle = id;
	r.driver = id + 100;
	r.base = refs[id].baseForm->refID;
	r.driverBase = refs[id + 100].baseForm->refID;
	r.owned = r.car.present = r.mounted = r.positioned = r.returning = true;
	return r;
}

int main()
{
	ResetFixture();
	s_racers[0] = RacerFor(0, 10);
	assert(IsLoanVehicle(10));
	VehicleAccess::Mounted(10);
	assert(!VehicleAccess::Retained(10) && !VehicleGarage::tracked && !refs[10].persistent);
	s_racers[0].owned = false;
	assert(!IsLoanVehicle(10));
	VehicleAccess::Mounted(10);
	assert(VehicleAccess::Retained(10) && VehicleGarage::tracked == 1 && refs[10].owner == &playerBase);

	ResetFixture();
	for (unsigned i = 0; i < RepconnArenaRace::kColours; ++i) {
		unsigned id = 20 + i, low = RepconnArenaRace::kFirstKart + i;
		Add(id, kModPrefix | low);
		assert(IsLoanVehicle(id));
		VehicleAccess::Mounted(id);
		assert(!VehicleAccess::Retained(id));
		Add(id + 20, 0x43000000 | low);
		assert(!IsLoanVehicle(id + 20));
		VehicleAccess::Mounted(id + 20);
		assert(VehicleAccess::Retained(id + 20));
	}
	Add(70, kModPrefix | (RepconnArenaRace::kFirstKart - 1));
	Add(71, kModPrefix | (RepconnArenaRace::kFirstKart + RepconnArenaRace::kColours));
	assert(!IsLoanVehicle(0) && !IsLoanVehicle(70) && !IsLoanVehicle(71) && !IsLoanVehicle(9999));

	ResetFixture();
	s_racers[0] = RacerFor(0, 10);
	s_racers[1] = RacerFor(1, 11);
	bool nested = false;
	callback = [&](char kind, unsigned id) {
		assert(IsLoanVehicle(10));
		VehicleAccess::Mounted(10);
		assert(!VehicleAccess::Retained(10));
		if (nested) {
			assert(IsLoanVehicle(11));
			VehicleAccess::Mounted(11);
			assert(!VehicleAccess::Retained(11));
		}
		if (kind == 's' && id == 10) {
			assert(!s_racers[0].vehicle && !s_racers[0].driver && !s_racers[0].car.present);
			nested = true;
			RetireCar(s_racers[1]);
			nested = false;
			assert(IsLoanVehicle(10) && !IsLoanVehicle(11));
			s_racers[0].driver = 999;
			s_racers[0].driverBase = 888;
		}
	};
	RetireCar(s_racers[0]);
	assert(!s_retiringCount && !IsLoanVehicle(10) && !IsLoanVehicle(11));
	assert(actions.size() == 8);
	assert(actions[1].kind == 's' && actions[1].id == 11);
	assert(actions[5].kind == 'r' && actions[5].id == 110 && actions[5].base == (kModPrefix | 0xF00));
	assert(actions[6].kind == 'f' && actions[6].id == 10 && actions[7].id == 10);

	for (char phase : {'s', 'r', 'f'}) {
		ResetFixture();
		s_racers[0] = RacerFor(0, 10);
		callback = [phase](char kind, unsigned) {
			if (kind == phase) WorldResetBoundary();
		};
		RetireCar(s_racers[0]);
		assert(actions.size() == (phase == 's' ? 1 : phase == 'r' ? 2
																  : 3));
		assert(!s_retiringCount && !IsLoanVehicle(10));
		if (phase == 'f') assert(deleted == std::vector<unsigned>{110});
		else assert(deleted.empty());
	}
	ResetFixture();
	s_racers[0] = RacerFor(0, 10);
	callback = [](char kind, unsigned id) {
		if (kind == 'r' && id == 10) {
			WorldResetBoundary();
			s_retiringLoans[0] = 999;
			s_retiringCount = 1;
		}
	};
	RetireCar(s_racers[0]);
	assert(s_retiringCount == 1 && IsLoanVehicle(999));

	ResetFixture();
	for (unsigned i = 0; i < kOwnedRaceRefs; ++i) s_loadCleanup[i] = {200 + i, 300 + i};
	s_cleanupCount = kOwnedRaceRefs;
	for (unsigned i = 0; i < kOwnedRaceRefs; ++i) assert(IsLoanVehicle(200 + i));
	assert(!IsLoanVehicle(199) && !IsLoanVehicle(200 + kOwnedRaceRefs));
	for (unsigned i = 0; i < kEntrants; ++i) s_retiringLoans[i] = 400 + i;
	s_retiringCount = kEntrants;
	for (unsigned i = 0; i < kEntrants; ++i) assert(IsLoanVehicle(400 + i));
	assert(!IsLoanVehicle(400 + kEntrants));
	Racer extra = RacerFor(0, 10);
	callback = [](char, unsigned) {
		assert(s_retiringCount == kEntrants);
		assert(!IsLoanVehicle(9999));
	};
	RetireCar(extra);
	assert(s_retiringCount == kEntrants);
	ResetFixture();
	s_racers[0] = RacerFor(0, 10);
	playerVehicle = 10;
	NVSESerializationInterface saved;
	Save(&saved);
	assert(saved.type == 'DRRC' && saved.version == 1);
	WorldResetBoundary();
	Load(&saved, saved.version, saved.data.size());
	assert(IsLoanVehicle(10) && s_cleanupCount == 1);
	VehicleAccess::Mounted(10);
	assert(!VehicleAccess::Retained(10));
	CleanupLoans();
	assert(actions.empty() && deleted.empty() && s_cleanupCount == 1);
	NVSESerializationInterface resaved;
	Save(&resaved);
	WorldResetBoundary();
	Load(&resaved, resaved.version, resaved.data.size());
	assert(IsLoanVehicle(10) && s_cleanupCount == 1);
	playerVehicle = 0;
	callback = [](char, unsigned id) {
		assert(IsLoanVehicle(id));
		VehicleAccess::Mounted(id);
		assert(!VehicleAccess::Retained(id));
		CleanupLoans();
	};
	CleanupLoans();
	assert(!s_cleanupCount && !IsLoanVehicle(10) && deleted == std::vector<unsigned>{10});

	for (char phase : {'f', 'r'}) {
		ResetFixture();
		Add(10, kModPrefix | 0xE00);
		s_loadCleanup[0] = {10, refs[10].baseForm->refID};
		s_cleanupCount = 1;
		callback = [phase](char kind, unsigned) {
			if (kind == phase) WorldResetBoundary();
		};
		CleanupLoans();
		assert(!s_cleanupCount && deleted.empty());
		assert(actions.size() == (phase == 'f' ? 1 : 2));
	}

	ResetFixture();
	s_racers[0] = RacerFor(0, 10);
	bool savedDuringRetire = false;
	callback = [&](char kind, unsigned) {
		if (kind == 's') {
			Save(&saved);
			savedDuringRetire = true;
		}
	};
	RetireCar(s_racers[0]);
	assert(savedDuringRetire);
	WorldResetBoundary();
	Load(&saved, saved.version, saved.data.size());
	assert(IsLoanVehicle(10));

	ResetFixture();
	for (unsigned i = 0; i < kOwnedRaceRefs; ++i) {
		Add(200 + i, kModPrefix | (0xE00 + i));
		s_loadCleanup[i] = {200 + i, refs[200 + i].baseForm->refID};
	}
	s_cleanupCount = kOwnedRaceRefs;
	s_racers[0] = RacerFor(0, 200);
	s_retiringLoans[0] = 200;
	s_retiringCount = 1;
	Save(&saved);
	assert(saved.data.size() == 4 + kOwnedRaceRefs * sizeof(Owned));
	WorldResetBoundary();
	Load(&saved, saved.version, saved.data.size());
	assert(s_cleanupCount == kOwnedRaceRefs);
	for (unsigned i = 0; i < kOwnedRaceRefs; ++i) assert(IsLoanVehicle(200 + i));

	for (unsigned incoming = 0; incoming < 3; ++incoming) {
		ResetFixture();
		s_racers[0] = RacerFor(0, 10);
		playerVehicle = 10;
		OnWorldReset(true);
		if (incoming == 1) {
			NVSESerializationInterface invalid;
			invalid.OpenRecord('DRRC', 1);
			invalid.WriteRecord32(kOwnedRaceRefs + 1);
			Load(&invalid, 1, invalid.data.size());
		} else if (incoming == 2) {
			NVSESerializationInterface different;
			Add(20, kModPrefix | 0xE01);
			Owned other{20, refs[20].baseForm->refID};
			different.OpenRecord('DRRC', 1);
			different.WriteRecord32(1);
			different.WriteRecordData(&other, sizeof other);
			Load(&different, 1, different.data.size());
		}
		OnPostLoad(false);
		assert(IsLoanVehicle(10) && !IsLoanVehicle(20));
		VehicleAccess::Mounted(10);
		assert(!VehicleAccess::Retained(10));
		CleanupLoans();
		assert(deleted.empty() && s_cleanupCount == 1);
		playerVehicle = 0;
		CleanupLoans();
		assert(deleted == std::vector<unsigned>{10});
	}
	ResetFixture();
	s_racers[0] = RacerFor(0, 10);
	playerVehicle = 10;
	OnWorldReset(true);
	Racing::Reset();
	OnWorldReset(true);
	OnPostLoad(false);
	assert(IsLoanVehicle(10));
	OnWorldReset(false);
	OnPostLoad(false);
	assert(!IsLoanVehicle(10));

	ResetFixture();
	s_racers[0] = RacerFor(0, 10);
	OnWorldReset(true);
	Add(20, kModPrefix | 0xE01);
	Owned incomingLoan{20, refs[20].baseForm->refID};
	saved.OpenRecord('DRRC', 1);
	saved.WriteRecord32(1);
	saved.WriteRecordData(&incomingLoan, sizeof incomingLoan);
	Load(&saved, 1, saved.data.size());
	OnPostLoad(true);
	assert(!IsLoanVehicle(10) && IsLoanVehicle(20));

	puts("PASS production race loan ownership, all kart identities, nested retirement, epoch reset, save/load while riding, pending cleanup and capacity bounds");
}
