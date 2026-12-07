#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
using UInt32 = unsigned;

struct NiVector3 {
	float x = 0, y = 0, z = 0;
	NiVector3() = default;

	NiVector3(float a, float b, float c) : x(a), y(b), z(c) {}
};

struct TESForm {
	unsigned refID = 0;
	bool reference = false;

	bool GetIsReference() { return reference; }

	bool IsBoundObject() { return true; }
};

struct TESObjectCELL : TESForm {
	bool attached = true;

	bool IsAttached() { return attached; }
} cell;

struct TESObjectREFR : TESForm {
	TESForm* baseForm = nullptr;
	TESObjectCELL* parentCell = nullptr;
	NiVector3 position, rotation;
	bool disabled = true, deleted = false, node = false;
	float health = 31, fuel = 12;
	unsigned cargo = 7, ammo = 2, upgrade = 3;

	bool IsDeleted() { return deleted; }

	bool IsActor() { return false; }

	bool GetDisabled() { return disabled; }

	void* GetRefNiNode() { return node ? this : nullptr; }
} car;

struct PlayerCharacter : TESObjectREFR { static PlayerCharacter* GetSingleton(); } pc;

PlayerCharacter* PlayerCharacter::GetSingleton() { return &pc; }

TESForm base, other;

namespace Drivables {
	struct Config {
		unsigned livingMount = 0, boat = 0, oneBody = 1;
		bool rotor = false;
	} config;

	unsigned world = 1, revision = 1, moves = 0, enables = 0, disables = 0, angles = 0, relocates = 0, settles = 0, queries = 0, adopts = 0;
	bool hullKnown = true, adoptResult = true;
	bool stored = true, ground = true, bodyClear = true, fleet = false, wet = false, shallow = false, readyNode = false, relocateResult = true;
	float footprint = 50;
	const char* refusal = nullptr;
	std::function<void(unsigned)> callback;
	constexpr unsigned kAddr_RefrDisable = 0x574400;

	TESForm* LookupForm(unsigned id) { return id == car.refID ? &car : nullptr; }

	Config* ProfileForVehicle(TESObjectREFR*) { return &config; }

	unsigned SpawnedActorWorld() { return world; }

	unsigned GetPlayerVehicle() { return 0; }

	bool VehicleBusy(unsigned) { return false; }

	bool UsesRotorcraftPresentation(const Config& c) { return c.rotor; }

	namespace VehicleGarage {
		unsigned Revision() { return revision; }

		bool IsStored(unsigned id) { return stored && id == car.refID; }
	}

	namespace VehicleFlames {
		bool Burning(unsigned) { return false; }
	}

	namespace OneBody {
		unsigned WalkerProbeFilter() { return 37; }

		bool EnsureHull(TESObjectREFR* ref)
		{
			if (hullKnown) return true;
			++adopts;
			return hullKnown = adoptResult && !ref->GetDisabled();
		}

		bool Relocate(TESObjectREFR* ref, const NiVector3& at, float, float, float)
		{
			++relocates;
			ref->position = at;
			if (callback) callback(4);
			return relocateResult;
		}

		bool SettleWhenConfigured(unsigned)
		{
			++settles;
			if (callback) callback(5);
			return true;
		}
	}

	bool RecoveryFloorAt(TESObjectREFR*, float, float, float, float* floor)
	{
		*floor = shallow ? -2 : -100;
		++queries;
		return true;
	}

	bool RecoveryFleetOverlaps(const NiVector3&, float, TESObjectCELL*, unsigned ignored)
	{
		assert(ignored == car.refID);
		return fleet;
	}

	bool RecoveryBodyClear(float, float, float, float, float, float, float, const Config&, unsigned, float) { return bodyClear; }

	namespace SceneQueries {
		bool ProbeWaterHeight(const NiVector3&, TESObjectCELL*, float& h)
		{
			h = 0;
			return wet;
		}
	}

	void MoveToRefRaw(TESObjectREFR* ref, TESObjectREFR* target, float x, float y, float z)
	{
		++moves;
		ref->position = {target->position.x + x, target->position.y + y, target->position.z + z};
		ref->parentCell = target->parentCell;
		if (callback) callback(1);
	}

	void SetAngleZ(TESObjectREFR* ref, float x, float y, float z)
	{
		++angles;
		ref->rotation = {x, y, z};
		if (callback) callback(2);
	}

	template<class R> void ThisCall(unsigned address, TESObjectREFR* ref)
	{
		if (address == 0x573F40) {
			++enables;
			ref->disabled = false;
			ref->node = readyNode;
			if (callback) callback(3);
		} else {
			assert(address == kAddr_RefrDisable);
			++disables;
			ref->disabled = true;
			ref->node = false;
		}
	}

	namespace VehicleDelivery {
		const char* Refusal(unsigned) { return refusal; }

		float FootprintRadius(TESForm*) { return footprint; }

		float RestZ(TESForm*, const Config&, float floor) { return floor + 14; }

		bool ClearGround(PlayerCharacter*, TESForm*, const Config&, NiVector3& at, float, float, float, float* pitch, float* roll, float* plane)
		{
			at.z = 14;
			*pitch = .02f;
			*roll = .01f;
			*plane = 0;
			return ground;
		}
	}
}

#define VEHICLE_GARAGE_DELIVERY_TEST
#include "drivables/VehicleGarageDelivery.cpp"
using namespace Drivables;

void reset()
{
	callback = {};
	world = revision = 1;
	moves = enables = disables = angles = relocates = settles = queries = adopts = 0;
	hullKnown = adoptResult = stored = ground = bodyClear = relocateResult = true;
	fleet = wet = shallow = readyNode = false;
	footprint = 50;
	refusal = nullptr;
	config = {};
	cell = {};
	cell.refID = 20;
	base.refID = 30;
	other.refID = 31;
	car = {};
	car.refID = 10;
	car.reference = true;
	car.baseForm = &base;
	pc = {};
	pc.parentCell = &cell;
}

int main()
{
	const char* error = nullptr;
	reset();
	assert(VehicleDelivery::Retrieve(10, error));
	assert(!error && moves == 1 && enables == 1 && angles == 1 && !relocates && settles == 1 && !car.disabled);
	assert(car.health == 31 && car.fuel == 12 && car.cargo == 7 && car.ammo == 2 && car.upgrade == 3);
	reset();
	readyNode = true;
	assert(VehicleDelivery::Retrieve(10, error));
	assert(relocates == 1);
	reset();
	ground = false;
	assert(!VehicleDelivery::Retrieve(10, error) && error && !moves && !enables);
	reset();
	refusal = "arena";
	assert(!VehicleDelivery::Retrieve(10, error) && !moves);
	reset();
	footprint = 0;
	assert(!VehicleDelivery::Retrieve(10, error) && !moves);
	reset();
	stored = false;
	assert(!VehicleDelivery::Retrieve(10, error) && !moves);
	reset();
	cell.attached = false;
	assert(!VehicleDelivery::Retrieve(10, error) && !moves);
	reset();
	car.disabled = false;
	assert(!VehicleDelivery::Retrieve(10, error) && !moves);
	reset();
	config.boat = 1;
	wet = true;
	assert(VehicleDelivery::Retrieve(10, error));
	assert(car.position.z == 4 && !settles && queries == 9);
	for (unsigned cause = 0; cause < 4; ++cause) {
		reset();
		config.boat = 1;
		wet = true;
		if (cause == 0) wet = false;
		if (cause == 1) shallow = true;
		if (cause == 2) fleet = true;
		if (cause == 3) bodyClear = false;
		assert(!VehicleDelivery::Retrieve(10, error) && !moves && car.disabled);
	}
	for (unsigned phase = 1; phase <= 5; ++phase) {
		reset();
		readyNode = true;
		callback = [phase](unsigned p) {
			if (p == phase) ++world;
		};
		assert(!VehicleDelivery::Retrieve(10, error));
		assert(moves == 1);
		if (phase == 1) assert(!angles);
		if (phase <= 2) assert(!enables);
		if (phase <= 3) assert(!relocates);
	}
	for (unsigned phase = 1; phase <= 5; ++phase) {
		reset();
		readyNode = true;
		callback = [phase](unsigned p) {
			if (p == phase) {
				const char* nested = nullptr;
				assert(!VehicleDelivery::Retrieve(10, nested));
			}
		};
		assert(VehicleDelivery::Retrieve(10, error));
		assert(moves == 1 && enables == 1);
	}
	reset();
	readyNode = true;
	relocateResult = false;
	assert(!VehicleDelivery::Retrieve(10, error) && disables == 1 && car.disabled);
	reset();
	callback = [](unsigned p) {
		if (p == 3) ++revision;
	};
	assert(!VehicleDelivery::Retrieve(10, error) && disables == 1 && car.disabled);
	reset();
	callback = [](unsigned p) {
		if (p == 1) car.baseForm = &other;
	};
	assert(!VehicleDelivery::Retrieve(10, error) && !angles && !enables);
	reset();
	callback = [](unsigned p) {
		if (p == 1) car.deleted = true;
	};
	assert(!VehicleDelivery::Retrieve(10, error) && !angles && !enables);
	reset();
	hullKnown = false;
	assert(VehicleDelivery::Retrieve(10, error) && !error && moves == 1 && enables == 1 && adopts == 1 && settles == 1 && !car.disabled);
	reset();
	hullKnown = adoptResult = false;
	assert(!VehicleDelivery::Retrieve(10, error) && error && adopts == 1 && disables == 1 && car.disabled);
	puts("PASS same-reference garage delivery, dry/water clearance, preserved state, callback boundaries and failure rollback");
}
