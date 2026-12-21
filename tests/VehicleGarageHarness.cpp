#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <vector>
#include <algorithm>
using UInt32 = unsigned;
using UInt8 = unsigned char;
constexpr unsigned kFormType_TESObjectCELL = 57, kFormType_TESObjectMISC = 31;
struct Actor;

struct TESForm {
	unsigned refID = 0, typeID = 0;
	bool reference = false;

	bool GetIsReference() { return reference; }
};

struct TESObjectCELL : TESForm {
	enum {
		kState_NotLoaded,
		kState_Unloading,
		kState_Loading,
		kState_Loaded,
		kState_Detaching,
		kState_Attaching,
		kState_Attached
	};

	unsigned loadingStage = kState_Attached;

	bool IsAttached() { return loadingStage == kState_Attached; }
};

struct TESObjectREFR : TESForm {
	TESForm* baseForm = nullptr;
	TESForm* owner = nullptr;
	TESObjectCELL* parentCell = nullptr;
	bool persistent = false, disabled = false, deleted = false, node = true, living = false;
	float fuel = 17, health = 41;

	bool IsDeleted() { return deleted; }

	bool quest = false;
	bool BaseIsQuestItem() { return quest; }

	bool IsPersistent() { return persistent; }

	bool GetDisabled() { return disabled; }

	void* GetRefNiNode() { return node ? this : nullptr; }

	TESForm* GetOwner() { return owner; }

	bool IsOwnedByActor(Actor*, bool);
};

struct Actor : TESObjectREFR {
	bool isTeammate = false;
};

struct PlayerCharacter : Actor { static PlayerCharacter* GetSingleton(); } pc;

PlayerCharacter* PlayerCharacter::GetSingleton() { return &pc; }

bool TESObjectREFR::IsOwnedByActor(Actor* who, bool) { return !owner || (who && owner == who->baseForm); }

struct NVSESerializationInterface {
	std::vector<uint8_t> data;
	unsigned pos = 0, type = 0, version = 0;
	std::map<unsigned, unsigned> remaps;

	bool OpenRecord(unsigned t, unsigned v)
	{
		data.clear();
		pos = 0;
		type = t;
		version = v;
		return true;
	}

	void WriteRecordData(const void* p, unsigned n)
	{
		const auto* b = static_cast<const uint8_t*>(p);
		data.insert(data.end(), b, b + n);
	}

	void WriteRecord32(unsigned v) { WriteRecordData(&v, 4); }

	void WriteRecord8(uint8_t v) { WriteRecordData(&v, 1); }

	unsigned ReadRecordData(void* p, unsigned n)
	{
		if (pos + n > data.size()) return 0;
		memcpy(p, data.data() + pos, n);
		pos += n;
		return n;
	}

	unsigned ReadRecord32()
	{
		unsigned v = 0;
		ReadRecordData(&v, 4);
		return v;
	}

	uint8_t ReadRecord8()
	{
		uint8_t v = 0;
		ReadRecordData(&v, 1);
		return v;
	}

	unsigned PeekRecordData(void* p, unsigned n)
	{
		unsigned old = pos;
		unsigned r = ReadRecordData(p, n);
		pos = old;
		return r;
	}

	bool ResolveRefID(unsigned in, unsigned* out)
	{
		auto i = remaps.find(in);
		*out = i == remaps.end() ? in : i->second;
		return *out != 0;
	}
};

template<size_t N> void strcpy_s(char (&out)[N], const char* in)
{
	assert(strlen(in) < N);
	strcpy(out, in);
}

#include "drivables/VehicleGarage.h"
#include "drivables/VehicleAccess.h"

namespace Drivables {
	namespace ArenaVehicleAccess {
		unsigned loan = 0;
		bool IsLoan(unsigned id) { return id && id == loan; }
	}
	std::map<unsigned, TESForm*> forms;
	std::function<void()> engineCallback, theftCallback, ownerCallback, deliveryCallback;
	unsigned disables = 0, thefts = 0, assignments = 0, busy = 0, passenger = 0, coast = 0, bumped = 0, hitched = 0, burning = 0, wrecked = 0, active = 0, loan = 0, unhulled = 0;
	bool deliverSuccess = true;
	const char* deliveryRefusal = nullptr;
	constexpr unsigned kAddr_RefrDisable = 0x574400;

	TESForm* LookupForm(unsigned id)
	{
		auto it = forms.find(id);
		return it == forms.end() ? nullptr : it->second;
	}

	template<class R, class... A> void ThisCall(unsigned addr, TESObjectREFR* ref, A...)
	{
		if (addr == 0x565480) ref->persistent = true;
		else {
			assert(addr == kAddr_RefrDisable);
			ref->disabled = true;
			ref->node = false;
			++disables;
		}
		if (engineCallback) engineCallback();
	}

	template<class... A> void Log(const char*, A...) {}

	bool IsLivingMountActor(TESObjectREFR* ref) { return ref->living; }

	bool IsRegisteredVehicleActor(TESObjectREFR*) { return false; }

	namespace BootAccess {
		unsigned captive = 0;
		bool hidden = false, failDelivery = false;

		bool Occupied(unsigned id) { return id == captive; }
		unsigned Contents(unsigned id) { return Occupied(id) ? 7 : 0; }
		bool Pending(unsigned id) { return Occupied(id) && hidden; }

		bool Store(unsigned id)
		{
			if (Occupied(id)) hidden = true;
			return true;
		}

		void CancelStore(unsigned id)
		{
			if (Occupied(id)) hidden = false;
		}

		void CancelScrap(TESObjectREFR* ref)
		{
			ref->disabled = false;
			CancelStore(ref->refID);
		}

		bool Restore(unsigned id)
		{
			if (Occupied(id)) {
				assert(hidden);
				if (failDelivery) return false;
				hidden = false;
			}
			return true;
		}

		bool canClear = true;
		bool PrepareScrap(TESObjectREFR*) { return canClear; }
		bool Scrap(TESObjectREFR* vehicle);
	}
	bool VehicleBusy(unsigned id) { return id == busy; }

	bool RideVehicleRidden(unsigned id) { return id == busy; }

	bool IsUnoccupiedCoasting(unsigned id) { return id == coast; }

	namespace SeatOccupancy { unsigned Count(unsigned id) { return id == passenger; } }

	bool VehicleBurning(unsigned id) { return id == burning; }

	bool VehicleWrecked(unsigned id) { return id == wrecked; }

	unsigned GetPlayerVehicle() { return active; }

	namespace OneBody {
		unsigned ProfileFormForRef(TESObjectREFR* ref) { return ref->baseForm ? ref->baseForm->refID : 0; }

		bool IsBumped(unsigned id) { return id == bumped; }

		bool IsHull(unsigned id) { return id != unhulled; }

		unsigned forgotten = 0;

		std::function<void()> onForget;
		void ForgetHull(unsigned id)
		{
			forgotten = id;
			if (onForget) onForget();
		}
	}

	unsigned deleted = 0;
	bool refuseDelete = false, resetDuringDelete = false;
	unsigned world = 1;
	unsigned SpawnedActorWorld() { return world; }

	bool SafeDeleteSpawnedRef(TESObjectREFR* ref, float = 2.0f)
	{
		assert(ref->disabled && !OneBody::forgotten);
		if (refuseDelete) return false;
		ref->deleted = true;
		++deleted;
		if (resetDuringDelete) ++world;
		VehicleAccess::Forget(ref->refID);
		return true;
	}

	bool BootAccess::Scrap(TESObjectREFR* vehicle)
	{
		if (!SafeDeleteSpawnedRef(vehicle)) return false;
		if (Occupied(vehicle->refID)) {
			assert(hidden);
			captive = 0;
		}
		return true;
	}

	namespace Trailer {
		bool IsHitched(unsigned id) { return id == hitched; }
	}

	namespace Racing {
		bool IsLoanVehicle(unsigned id) { return id == loan; }
	}

	namespace RideClaims {
		bool PlayerClaims(unsigned) { return false; }
	}

	namespace HorseOwnership {
		bool IsKnown(unsigned) { return false; }

		unsigned StolenFrom(unsigned) { return 0; }
	}

	namespace VehicleAwards {
		void NotifyGift(unsigned) {}
	}

	namespace NativeOwnership {
		void Set(TESObjectREFR* ref, TESForm* owner)
		{
			ref->owner = owner;
			++assignments;
			if (ownerCallback) ownerCallback();
		}

		void ReportTheft(Actor*, TESObjectREFR* ref, TESForm* owner, int value)
		{
			assert(ref->owner == owner && value == 500);
			++thefts;
			if (theftCallback) theftCallback();
		}
	}

	namespace VehicleDelivery {
		const char* Refusal(unsigned) { return deliveryRefusal; }

		bool Retrieve(unsigned id, const char*& failure)
		{
			assert(VehicleGarage::IsStored(id));
			if (deliveryCallback) deliveryCallback();
			if (!deliverSuccess) {
				failure = "blocked";
				return false;
			}
			auto* ref = static_cast<TESObjectREFR*>(LookupForm(id));
			if (ref) {
				ref->disabled = false;
				ref->node = true;
			}
			return true;
		}
	}
}

#define VEHICLE_ACCESS_TEST
#include "drivables/VehicleAccess.cpp"
namespace Drivables::CarriedBoard {
	static unsigned packed;
	bool IsPacked(unsigned id) { return id && id == packed; }
}

namespace Drivables::KitFits {
	static unsigned paidFor;
	unsigned Salvage(unsigned id) { return id == paidFor ? 250 : 0; }
	void Forget(unsigned id)
	{
		if (paidFor == id) paidFor = 0;
	}
}

namespace Drivables::KitShop {
	unsigned paid;
	void PaySalvage(unsigned amount) { paid += amount; }
}

#define VEHICLE_GARAGE_TEST
#include "drivables/VehicleGarage.cpp"
using namespace Drivables;
TESForm playerBase, foreignBase, vehicleBase;
TESObjectCELL cell;
TESObjectREFR car, second;

void reset()
{
	BootAccess::captive = 0;
	BootAccess::hidden = BootAccess::failDelivery = false;
	ArenaVehicleAccess::loan = 0;
	engineCallback = theftCallback = ownerCallback = deliveryCallback = {};
	VehicleAccess::ClearPersistent(false);
	VehicleGarage::ClearPersistent(false);
	forms.clear();
	disables = thefts = assignments = busy = passenger = coast = bumped = hitched = burning = wrecked = active = loan = unhulled = 0;
	deleted = OneBody::forgotten = 0;
	OneBody::onForget = {};
	refuseDelete = resetDuringDelete = false;
	CarriedBoard::packed = 0;
	deliveryRefusal = nullptr;
	deliverSuccess = true;
	playerBase.refID = 1;
	foreignBase.refID = 2;
	vehicleBase.refID = 3;
	pc.baseForm = &playerBase;
	cell = {};
	cell.refID = 4;
	cell.typeID = kFormType_TESObjectCELL;
	car = {};
	car.refID = 10;
	car.reference = true;
	car.baseForm = &vehicleBase;
	car.parentCell = &cell;
	second = car;
	second.refID = 11;
	for (TESForm* f : {&playerBase, &foreignBase, &vehicleBase, static_cast<TESForm*>(&cell), static_cast<TESForm*>(&car), static_cast<TESForm*>(&second)}) forms[f->refID] = f;
}

void tick() { VehicleGarage::Update(.25f); }

bool refused(const char* reason)
{
	const char* refusal = VehicleGarage::Refusal(10);
	return refusal && !strcmp(refusal, reason);
}

void detach()
{
	cell.loadingStage = TESObjectCELL::kState_NotLoaded;
	car.node = false;
	car.parentCell = nullptr;
	tick();
	tick();
}

void own()
{
	VehicleAccess::Mounted(car.refID);
	VehicleAccess::Update();
}

void saveLoad(NVSESerializationInterface& s, bool success = true)
{
	VehicleGarage::OnWorldReset(true);
	VehicleGarage::PrepareLoad();
	VehicleGarage::Load(&s, s.version, s.data.size());
	VehicleGarage::OnPostLoad(success);
}

int main()
{
	reset();
	own();
	assert(car.owner == &playerBase && car.persistent && VehicleAccess::IsRetained(10));
	assert(VehicleGarage::GetOwnedRows(nullptr, 0) == 1);
	VehicleAccess::Mounted(11);
	assert(VehicleGarage::GetOwnedRows(nullptr, 0) == 2);
	reset();
	car.owner = &foreignBase;
	VehicleAccess::Mounted(10);
	assert(car.owner == &foreignBase && thefts == 0);
	VehicleAccess::Mounted(10);
	VehicleAccess::Update();
	assert(thefts == 1 && car.owner == &playerBase);
	VehicleAccess::Mounted(10);
	VehicleAccess::Update();
	assert(thefts == 1);
	reset();
	loan = 10;
	own();
	assert(!VehicleAccess::IsRetained(10) && !car.persistent && !VehicleGarage::GetOwnedRows(nullptr, 0));
	reset();
	ArenaVehicleAccess::loan = 10;
	own();
	assert(!VehicleAccess::IsRetained(10) && !car.persistent && !VehicleGarage::GetOwnedRows(nullptr, 0));
	assert(!VehicleAccess::GiveToPlayer(10) && !VehicleGarage::Track(10));
	VehicleAccess::s_entries[10].retained = true;
	VehicleAccess::OnPostLoad(true);
	VehicleAccess::Update();
	assert(!assignments && !VehicleAccess::IsRetained(10));
	reset();
	VehicleAccess::s_entries[10].retained = true;
	VehicleAccess::OnPostLoad(true);
	VehicleAccess::Update();
	assert(car.owner == &playerBase);
	reset();
	car.owner = &foreignBase;
	VehicleAccess::s_entries[10].retained = true;
	VehicleAccess::s_entries[10].stolenOwner = 2;
	VehicleAccess::OnPostLoad(true);
	VehicleAccess::Update();
	assert(!thefts && car.owner == &playerBase && VehicleGarage::GetOwnedRows(nullptr, 0) == 1);
	reset();
	car.owner = &foreignBase;
	VehicleAccess::Mounted(10);
	theftCallback = [] {
		VehicleAccess::Mounted(10);
		VehicleAccess::Update();
	};
	VehicleAccess::Update();
	assert(thefts == 1 && assignments == 1);
	reset();
	car.owner = &foreignBase;
	VehicleAccess::Mounted(10);
	theftCallback = [] {
		VehicleAccess::Forget(10);
	};
	VehicleAccess::Update();
	assert(thefts == 1 && !assignments && !VehicleAccess::IsRetained(10));
	reset();
	engineCallback = [] {
		VehicleAccess::Forget(10);
	};
	VehicleAccess::Mounted(10);
	assert(!assignments && !VehicleAccess::IsRetained(10));
	reset();
	own();
	//by default parked vehicles stay in the world when their cell unloads
	detach();
	assert(!disables && !car.disabled && !VehicleGarage::IsStored(10) && !VehicleGarage::Parked(10));
	cell.loadingStage = TESObjectCELL::kState_Attached;
	car.node = true;
	car.parentCell = &cell;
	tick();
	assert(!disables && !car.disabled && VehicleGarage::Parked(10));
	//opt-in auto-store disables after two unloaded polls and toggling it off clears any pending detach
	VehicleGarage::Configure(true);
	cell.loadingStage = TESObjectCELL::kState_NotLoaded;
	car.node = false;
	car.parentCell = nullptr;
	tick();
	assert(!disables);
	VehicleGarage::Configure(false);
	VehicleGarage::Configure(true);
	tick();
	assert(!disables);
	tick();
	assert(disables == 1 && VehicleGarage::IsStored(10) && car.disabled && !VehicleGarage::Parked(10));
	reset();
	own();
	car.node = false;
	tick();
	tick();
	assert(!disables);
	for (unsigned stage : {1u, 2u, 4u, 5u}) {
		cell.loadingStage = stage;
		tick();
		tick();
		assert(!disables);
	}
	cell.loadingStage = 0;
	tick();
	assert(!disables);
	tick();
	assert(disables == 1 && VehicleGarage::IsStored(10) && car.disabled && !VehicleGarage::Parked(10));
	car.disabled = false;
	tick();
	assert(car.disabled && disables == 2);
	const char* failure = nullptr;
	active = 11;
	assert(!VehicleGarage::Retrieve(10, failure) && failure);
	active = 0;
	deliverSuccess = false;
	assert(!VehicleGarage::Retrieve(10, failure) && VehicleGarage::IsStored(10));
	deliverSuccess = true;
	deliveryCallback = [] {
		const char* f = nullptr;
		assert(!VehicleGarage::Retrieve(10, f));
	};
	assert(VehicleGarage::Retrieve(10, failure));
	assert(!VehicleGarage::IsStored(10) && !car.disabled && car.health == 41 && car.fuel == 17);
	//out in the world it can be pointed at, unless it is the one being ridden, switched off or filed nowhere
	assert(VehicleGarage::Parked(10) && !VehicleGarage::Parked(99));
	active = 10;
	assert(!VehicleGarage::Parked(10));
	active = 11;
	assert(VehicleGarage::Parked(10));
	active = 0;
	car.disabled = true;
	assert(!VehicleGarage::Parked(10));
	car.disabled = false;
	assert(!VehicleGarage::Retrieve(10, failure));
	for (unsigned* block : {&busy, &passenger, &coast, &bumped, &hitched, &burning}) {
		reset();
		own();
		*block = 10;
		detach();
		assert(!disables);
		*block = 0;
		tick();
		tick();
		assert(disables == 1);
	}
	reset();
	own();
	car.disabled = true;
	detach();
	assert(!disables && !VehicleGarage::IsStored(10));
	reset();
	own();
	wrecked = 10;
	detach();
	assert(!disables);
	VehicleGarage::Row row;
	VehicleGarage::GetOwnedRows(&row, 1);
	assert(row.status == VehicleGarage::Status::Unavailable);
	reset();
	own();
	VehicleGarage::MarkDestroyed(10);
	assert(VehicleGarage::Track(10));
	VehicleGarage::GetOwnedRows(&row, 1);
	assert(row.status == VehicleGarage::Status::Unavailable && VehicleGarage::Refusal(10));
	detach();
	assert(!disables);
	reset();
	own();
	engineCallback = [] {
		VehicleGarage::Forget(10);
	};
	detach();
	assert(!VehicleGarage::GetOwnedRows(nullptr, 0));
	reset();
	own();
	detach();
	deliveryCallback = [] {
		VehicleGarage::OnWorldReset(false);
	};
	assert(!VehicleGarage::Retrieve(10, failure));
	assert(!VehicleGarage::GetOwnedRows(nullptr, 0));
	reset();
	own();
	detach();
	NVSESerializationInterface save;
	VehicleGarage::Save(&save);
	assert(save.type == VehicleGarage::kRecordType && save.data.size() == 18);
	saveLoad(save);
	assert(VehicleGarage::IsStored(10));
	VehicleGarage::OnWorldReset(true);
	VehicleGarage::PrepareLoad();
	VehicleGarage::ClearPersistent(true);
	VehicleGarage::OnPostLoad(false);
	assert(VehicleGarage::IsStored(10));
	save.pos = 0;
	save.remaps[3] = 0;
	saveLoad(save);
	VehicleGarage::GetOwnedRows(&row, 1);
	assert(row.status == VehicleGarage::Status::Unavailable);
	//a base record retired since the save is taken from the reference, which carries its successor
	save.pos = 0;
	save.remaps[3] = 99;
	saveLoad(save);
	VehicleGarage::GetOwnedRows(&row, 1);
	assert(row.base == vehicleBase.refID && row.status == VehicleGarage::Status::Stored && VehicleGarage::IsStored(10));
	reset();
	own();
	detach();
	VehicleGarage::Save(&save);
	save.remaps.clear();
	save.data[0] = 2;
	auto duplicate = std::vector<uint8_t>(save.data.begin() + 4, save.data.end());
	save.data.insert(save.data.end(), duplicate.begin(), duplicate.end());
	saveLoad(save);
	assert(!VehicleGarage::GetOwnedRows(nullptr, 0));
	reset();
	own();
	detach();
	VehicleGarage::OnWorldReset(true);
	VehicleGarage::PrepareLoad();
	VehicleGarage::OnPostLoad(false);
	assert(VehicleGarage::IsStored(10));
	reset();
	car.disabled = true;
	VehicleAccess::GiveToPlayer(10);
	assert(VehicleGarage::StoreAward(10) && VehicleGarage::IsStored(10) && !thefts);
	reset();
	ownerCallback = [] {
		VehicleGarage::OnWorldReset(true);
	};
	assert(!VehicleAccess::GiveToPlayer(10) && !VehicleAccess::IsRetained(10));

	//a vehicle left in use until its cell unloaded is collected from the world on retrieve, a drawn one is pointed at
	reset();
	own();
	assert(!VehicleGarage::Retrieve(10, failure) && !strcmp(failure, "This vehicle is parked nearby.") && VehicleGarage::Parked(10));
	active = 10;
	assert(!VehicleGarage::Retrieve(10, failure) && !strcmp(failure, "You are riding this vehicle."));
	active = 0;
	coast = 10;
	car.node = false;
	car.parentCell = nullptr;
	tick();
	tick();
	assert(!disables && !VehicleGarage::Parked(10));
	assert(!VehicleGarage::Retrieve(10, failure) && !strcmp(failure, "This vehicle is in use."));
	coast = 0;
	deliverSuccess = false;
	assert(!VehicleGarage::Retrieve(10, failure) && disables == 1 && VehicleGarage::IsStored(10) && car.disabled);
	deliverSuccess = true;
	assert(VehicleGarage::Retrieve(10, failure) && !VehicleGarage::IsStored(10) && !car.disabled && disables == 1);
	reset();
	own();
	car.node = false;
	cell.loadingStage = TESObjectCELL::kState_Attaching;
	assert(!VehicleGarage::Retrieve(10, failure) && !disables && VehicleGarage::Parked(10));
	cell.loadingStage = TESObjectCELL::kState_Loaded;
	assert(!VehicleGarage::Parked(10) && VehicleGarage::Retrieve(10, failure) && disables == 1);
	//the remembered cell follows a ridden vehicle, so it stores once left behind in a cell that unloads
	reset();
	TESObjectCELL far = cell;
	far.refID = 5;
	forms[5] = &far;
	own();
	BootAccess::captive = 10;
	assert(VehicleGarage::Occupied(10));
	assert(!VehicleGarage::SendRefusal(10) && VehicleGarage::ScrapRefusal(10) && VehicleGarage::Refusal(10));
	assert(VehicleGarage::SendToGarage(10, failure) && BootAccess::hidden);
	deliverSuccess = false;
	assert(!VehicleGarage::Retrieve(10, failure) && BootAccess::hidden);
	deliverSuccess = true;
	BootAccess::failDelivery = true;
	assert(!VehicleGarage::Retrieve(10, failure) && car.disabled && BootAccess::hidden);
	BootAccess::failDelivery = false;
	assert(VehicleGarage::Retrieve(10, failure) && !BootAccess::hidden && VehicleGarage::Occupied(10));
	reset();
	own();
	forms[5] = &far;
	busy = 10;
	car.parentCell = &far;
	tick();
	busy = 0;
	far.loadingStage = TESObjectCELL::kState_NotLoaded;
	car.node = false;
	car.parentCell = nullptr;
	cell.loadingStage = TESObjectCELL::kState_Attached;
	tick();
	tick();
	assert(disables == 1 && VehicleGarage::IsStored(10));
	//an externally disabled nearby world vehicle is neither parked nor refused as parked nearby
	reset();
	own();
	car.disabled = true;
	assert(!VehicleGarage::Parked(10) && VehicleGarage::Refusal(10) == nullptr);
	CarriedBoard::packed = 10;
	assert(VehicleGarage::Refusal(10) != nullptr);
	//a 1.0.3 save keeps a wreck as a world row whose hull is disabled with no record
	reset();
	own();
	unhulled = 10;
	car.disabled = true;
	car.node = false;
	VehicleGarage::Save(&save);
	save.remaps.clear();
	saveLoad(save);
	assert(refused("This vehicle has been destroyed."));
	assert(!VehicleGarage::Retrieve(10, failure) && !disables && car.disabled);
	tick();
	VehicleGarage::GetOwnedRows(&row, 1);
	assert(row.status == VehicleGarage::Status::Unavailable && refused("This vehicle is unavailable."));
	//a gift switched off before it was ever drawn has no record yet and is still delivered
	reset();
	unhulled = 10;
	car.disabled = true;
	car.node = false;
	assert(VehicleAccess::GiveToPlayer(10));
	tick();
	assert(!VehicleGarage::IsStored(10) && VehicleGarage::Refusal(10) == nullptr && VehicleGarage::Retrieve(10, failure) && !car.disabled);
	reset();
	unhulled = 10;
	car.disabled = true;
	car.node = false;
	VehicleAccess::GiveToPlayer(10);
	assert(VehicleGarage::StoreAward(10) && VehicleGarage::IsStored(10));
	//a stolen vehicle wrecked before the access scan files it is filed destroyed, the scan adds nothing
	reset();
	car.owner = &foreignBase;
	VehicleAccess::Mounted(10);
	assert(VehicleAccess::IsRetained(10) && !VehicleGarage::GetOwnedRows(nullptr, 0));
	unhulled = 10;
	VehicleGarage::MarkDestroyed(10);
	car.disabled = true;
	car.node = false;
	VehicleAccess::Update();
	assert(thefts == 1 && car.owner == &playerBase && VehicleGarage::GetOwnedRows(nullptr, 0) == 1);
	VehicleGarage::GetOwnedRows(&row, 1);
	assert(row.status == VehicleGarage::Status::Unavailable && !VehicleGarage::StoreAward(10));
	assert(!VehicleGarage::Retrieve(10, failure) && !disables);
	//a vehicle nobody retains is not filed by its wreck
	reset();
	VehicleGarage::MarkDestroyed(10);
	assert(!VehicleGarage::GetOwnedRows(nullptr, 0));
	//a stored hull the player never walked up to has no record and is still delivered
	reset();
	own();
	detach();
	unhulled = 10;
	tick();
	tick();
	assert(VehicleGarage::IsStored(10) && VehicleGarage::Refusal(10) == nullptr);
	assert(VehicleGarage::Retrieve(10, failure) && !car.disabled && disables == 1);
	//a packed skateboard keeps its record and comes back usable
	reset();
	own();
	CarriedBoard::packed = 10;
	car.disabled = true;
	car.node = false;
	tick();
	tick();
	VehicleGarage::GetOwnedRows(&row, 1);
	assert(row.status == VehicleGarage::Status::World && refused("This skateboard is packed."));
	CarriedBoard::packed = 0;
	car.disabled = false;
	car.node = true;
	tick();
	assert(VehicleGarage::Parked(10) && refused("This vehicle is parked nearby."));
	//a ride parked beside the player is sent to the garage on request
	reset();
	own();
	assert(VehicleGarage::Parked(10) && VehicleGarage::SendRefusal(10) == nullptr);
	assert(VehicleGarage::SendToGarage(10, failure) && VehicleGarage::IsStored(10) && car.disabled && disables == 1);
	assert(!strcmp(VehicleGarage::SendRefusal(10), "This vehicle is already in the garage."));
	//the ride under the player and a ride someone else uses stay in the world
	reset();
	own();
	active = 10;
	assert(!VehicleGarage::SendToGarage(10, failure) && !strcmp(failure, "You are riding this vehicle.") && !car.disabled);
	reset();
	own();
	VehicleAccess::Mounted(second.refID);
	VehicleAccess::Update();
	passenger = 11;
	assert(VehicleGarage::SendAllToGarage() == 1 && VehicleGarage::IsStored(10) && !VehicleGarage::IsStored(11) && !second.disabled);
	//a ride found in the world is never deleted, a wreck's row is dropped and the wreck left as scenery
	reset();
	own();
	assert(!VehicleGarage::Scrap(10, failure) && !strcmp(failure, "Vehicles found in the world can only be sent to the garage."));
	assert(VehicleGarage::GetOwnedRows(nullptr, 0) == 1 && !car.disabled && !deleted);
	KitFits::paidFor = 10;
	VehicleGarage::MarkDestroyed(10);
	assert(!KitFits::paidFor && !VehicleGarage::ScrapBonus(10));
	assert(VehicleGarage::Scrap(10, failure) && !VehicleGarage::GetOwnedRows(nullptr, 0) && !deleted && !car.disabled);
	//a created ride leaves the scene by disable, then its reference is deleted and its row dropped
	reset();
	forms.erase(car.refID);
	car.refID = 0xFF000010;
	forms[car.refID] = &car;
	own();
	assert(VehicleGarage::GetOwnedRows(nullptr, 0) == 1);
	KitFits::paidFor = car.refID;
	assert(VehicleGarage::ScrapBonus(car.refID) == 250);
	assert(VehicleGarage::Scrap(car.refID, failure) && car.deleted && deleted == 1 && disables == 1);
	assert(!KitFits::paidFor && !VehicleGarage::ScrapBonus(car.refID) && KitShop::paid == 250);
	assert(!VehicleGarage::GetOwnedRows(nullptr, 0) && !VehicleAccess::IsRetained(car.refID));
	auto created = [] {
		reset();
		forms.erase(car.refID);
		car.refID = 0xFF000010;
		forms[car.refID] = &car;
		own();
		second.refID = car.refID;
		second.disabled = true;
	};
	created();
	assert(!VehicleGarage::CrushRefusal(car.refID));
	for (auto* blocked : {&burning, &coast, &bumped}) {
		*blocked = car.refID;
		assert(VehicleGarage::CrushRefusal(car.refID));
		*blocked = 0;
	}
	wrecked = car.refID;
	assert(!VehicleGarage::CrushRefusal(car.refID));
	wrecked = 0;
	for (auto* special : {&loan, &ArenaVehicleAccess::loan, &hitched}) {
		*special = car.refID;
		assert(!VehicleGarage::CrushRefusal(car.refID) && VehicleGarage::ScrapRefusal(car.refID));
		*special = 0;
	}
	passenger = car.refID;
	assert(!VehicleGarage::CrushRefusal(car.refID));
	passenger = 0;
	car.quest = true;
	assert(!VehicleGarage::CrushRefusal(car.refID) && VehicleGarage::ScrapRefusal(car.refID));
	car.quest = false;
	car.owner = &foreignBase;
	assert(!VehicleGarage::CrushRefusal(car.refID) && !VehicleGarage::ScrapRefusal(car.refID));
	assert(VehicleGarage::Scrap(car.refID, failure, true) && deleted);
	created();
	VehicleAccess::Forget(car.refID);
	assert(!VehicleGarage::CrushRefusal(car.refID) && VehicleGarage::ScrapRefusal(car.refID));
	created();
	car.owner = &playerBase;
	assert(VehicleAccess::SetFault(car.refID, "missing engine"));
	assert(!VehicleGarage::CrushRefusal(car.refID) && VehicleGarage::ScrapRefusal(car.refID));
	created();
	BootAccess::canClear = false;
	assert(!VehicleGarage::Scrap(car.refID, failure) && !disables && !deleted);
	BootAccess::canClear = true;
	created();
	second.baseForm = &foreignBase;
	forms[car.refID] = &second;
	tick();
	assert(!VehicleGarage::Scrap(car.refID, failure, true));
	assert(VehicleGarage::Scrap(car.refID, failure));
	assert(!deleted && !OneBody::forgotten && !VehicleGarage::GetOwnedRows(nullptr, 0));
	assert(!VehicleAccess::IsRetained(car.refID));
	created();
	resetDuringDelete = true;
	assert(!VehicleGarage::Scrap(car.refID, failure, true));
	created();
	engineCallback = [] {
		forms[car.refID] = &second;
	};
	assert(!VehicleGarage::Scrap(car.refID, failure) && !deleted && !OneBody::forgotten);
	created();
	engineCallback = [] {
		forms[car.refID] = &second;
	};
	assert(!VehicleGarage::Scrap(car.refID, failure, true) && !deleted);
	created();
	engineCallback = [] {
		car.disabled = false;
	};
	assert(!VehicleGarage::Scrap(car.refID, failure) && !deleted);
	created();
	engineCallback = [] {
		VehicleGarage::OnWorldReset(true);
	};
	assert(!VehicleGarage::Scrap(car.refID, failure) && !deleted);
	created();
	engineCallback = [] {
		BootAccess::captive = car.refID;
	};
	assert(!VehicleGarage::Scrap(car.refID, failure, true) && !deleted && !car.disabled);
	assert(VehicleAccess::IsRetained(car.refID) && BootAccess::Occupied(car.refID));
	created();
	BootAccess::captive = car.refID;
	refuseDelete = true;
	assert(!VehicleGarage::Scrap(car.refID, failure, true) && !deleted);
	assert(!car.disabled && !BootAccess::hidden && BootAccess::Occupied(car.refID) && !OneBody::forgotten);
	refuseDelete = false;
	assert(VehicleGarage::Scrap(car.refID, failure, true) && !BootAccess::Occupied(car.refID));
	created();
	refuseDelete = true;
	assert(!VehicleGarage::Scrap(car.refID, failure, true) && !deleted);
	assert(!VehicleGarage::IsStored(car.refID) && !car.disabled && VehicleAccess::IsRetained(car.refID));
	assert(VehicleGarage::SendToGarage(car.refID, failure));
	assert(!VehicleGarage::Scrap(car.refID, failure, true) && !deleted);
	assert(VehicleGarage::IsStored(car.refID) && car.disabled);
	created();
	OneBody::onForget = [] {
		const char* reason = nullptr;
		assert(!VehicleGarage::Scrap(car.refID, reason));
	};
	assert(VehicleGarage::Scrap(car.refID, failure, true) && deleted == 1 && OneBody::forgotten == car.refID);
	puts("PASS garage ownership, native callback boundaries, real unload gating, individual identity, retrieval, migration and save rollback");
}
