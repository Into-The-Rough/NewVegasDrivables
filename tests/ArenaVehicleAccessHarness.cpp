#include "nvse/PluginAPI.h"
#include "drivables/ArenaVehicleAccess.h"
#include "drivables/ArenaLoans.h"
#include "drivables/Thunderdome.h"
#include "drivables/VehicleProfiles.h"
#include <cassert>
#include <cstdio>
#include <functional>

namespace A = Drivables::ArenaVehicleAccess;
constexpr unsigned kTruck = 0x2C000CDA, kPlane = 0x2C000CCC, kWorld = 0x2C030801, kPrize = 0x2C000BBB;
static bool inArena, travelling, configAvailable = true, ready[3] = {true, true, true};
static unsigned prepared[3];
static std::function<void()> callback;
static Drivables::Config global;
void Log(const char*, ...) {}

namespace Drivables {
	UInt32 BuiltinVehicleLow(UInt32 id) { return (id & 0xFF000000) == 0x2C000000 ? id & 0xFFFFFF : 0; }
	namespace Thunderdome {
		bool InArena() { return inArena; }
		bool IsWorld(unsigned world) { return world == kWorld; }
	}
	namespace RaceTravel { bool Busy() { return travelling; } }
	namespace RaceRewards { bool IsFormula(unsigned base) { return base == kPrize; } }
	namespace ConfigMenu { bool GetGlobalConfig(Config& value) { value = global; return configAvailable; } }
	namespace ArenaLoans {
		bool Prepare(unsigned slot)
		{
			assert(slot < Drivables::ArenaLoans::kLoanCount);
			++prepared[slot];
			auto run = std::move(callback);
			if (run) run();
			return ready[slot];
		}
	}
	namespace VehicleDelivery {
#include "delivery_refusal.h"
	}
}

static NVSESerializationInterface Save()
{
	NVSESerializationInterface ser;
	A::Save(&ser);
	assert(ser.type == A::kRecordType && ser.version == 3 && ser.data.size() == 1);
	return ser;
}

static void Load(NVSESerializationInterface save, bool succeeded = true)
{
	A::OnWorldReset(true);
	A::PrepareLoad();
	A::Load(&save, save.version, save.data.size());
	A::OnPostLoad(succeeded);
}

int main()
{
	using Drivables::VehicleDelivery::DebugRefusal;
	using Drivables::VehicleDelivery::Refusal;
	A::OnWorldReset(false);
	assert(A::IsLoan(0x2C030DA0) && A::IsLoan(0x2C030F00) && A::IsLoan(0x2C030EDD) && !A::IsLoan(0x2D030DA0) && !A::IsLoan(0x2C030EDE));
	constexpr unsigned kBoard = 0x2C000AEF;
	assert(A::MayTravel(kBoard, 0) && A::MayTravel(0x2C030EDE, kBoard, 0) && !A::MayTravel(0x2C030EDD, kBoard, 0)
		&& !A::MayTravel(0x2C030EDD, kBoard, 0x2D030801) && A::MayTravel(0x2C030EDD, kBoard, kWorld));
	assert(!A::MayTravel(0x2C030F00, kTruck, 0) && A::MayTravel(0x2C030F00, kTruck, kWorld) && !A::MayTravel(0x2C0123, kPlane, 0));
	for (unsigned base : {kTruck, kPlane, 0x2C24BA71u, 0x2C24BA72u}) {
		assert(A::Refusal(base) && !A::MayTravel(base, 0) && !A::MayTravel(base, 0x2D030801));
		inArena = true;
		assert(!A::Refusal(base) && A::MayTravel(base, kWorld));
		inArena = false;
	}
	assert(!A::Refusal(0x2D000CCC) && !A::Refusal(kPrize) && A::MayTravel(kPrize, 0));
	global.spawnDebug = global.worldVehicleSpawning = true;
	assert(Refusal(kPlane) && DebugRefusal(kPlane));
	inArena = true;
	assert(!Refusal(kPlane) && !DebugRefusal(kPlane));
	global.spawnDebug = false;
	assert(DebugRefusal(kPlane) && !Refusal(kPlane));
	puts("PASS arena loans and sponsor trucks cannot leave; debug flags cannot bypass it");
	travelling = true;
	A::Update();
	assert(!prepared[0] && !prepared[1]);
	travelling = false;
	ready[1] = false;
	A::Update();
	assert(prepared[0] == 1 && prepared[1] == 1 && prepared[2] == 1);
	auto pending = Save();
	Load(pending);
	ready[1] = true;
	A::Update();
	assert(prepared[0] == 1 && prepared[1] == 2);
	auto complete = Save();
	for (unsigned i = 0; i < 30; ++i) A::Update();
	Load(complete);
	A::Update();
	assert(prepared[0] == 1 && prepared[1] == 2);
	inArena = false;
	travelling = true;
	A::Update();
	assert(A::Refusal(kPlane));
	inArena = true;
	travelling = false;
	A::Update();
	assert(prepared[0] == 2 && prepared[1] == 3 && prepared[2] == 2);
	puts("PASS once per visit, interrupted preparation resumes, in-arena save does not repair again");
	Load(pending, false);
	assert(Save().data == complete.data);
	A::OnWorldReset(true);
	A::ClearPersistent(true);
	A::OnPostLoad(false);
	assert(Save().data == complete.data);
	A::OnWorldReset(true);
	A::ClearPersistent(true);
	A::OnPostLoad(true);
	assert(Save().data != complete.data);
	A::Update();
	A::OnWorldReset(true);
	A::PrepareLoad();
	A::OnPostLoad(true);
	assert(Save().data != complete.data);
	for (unsigned visited : {0u, 1u}) {
		auto legacy = complete;
		legacy.version = 1;
		legacy.data = {static_cast<unsigned char>(visited)};
		Load(legacy);
		assert(Save().data != complete.data);
		A::Update();
		assert(Save().data == complete.data);
		inArena = false;
		assert(A::Refusal(kPlane));
		inArena = true;
	}
	for (unsigned char inside : {4, 5, 6, 7}) {
		auto older = complete;
		older.version = 2;
		older.data = {inside};
		unsigned before[3] = {prepared[0], prepared[1], prepared[2]};
		Load(older);
		A::Update();
		assert(prepared[0] == before[0] + (inside & 1) && prepared[1] == before[1] + ((inside >> 1) & 1) && prepared[2] == before[2] + 1);
		assert(Save().data == complete.data);
	}
	puts("PASS legacy visits, a visit saved before the board loan parks the board, cancelled loads, missing cosaves and new games");
	A::OnWorldReset(false);
	unsigned before = prepared[0];
	callback = [] {
		A::Update();
		A::OnWorldReset(false);
	};
	A::Update();
	assert(prepared[0] == before + 1 && Save().data != complete.data);
	A::Update();
	assert(prepared[0] == before + 2 && Save().data == complete.data);
	for (auto shape : {std::pair<unsigned, unsigned>{4, 1}, {2, 2}, {2, 0}, {1, 1}, {2, 1}, {3, 2}, {0, 1}}) {
		A::OnWorldReset(true);
		A::PrepareLoad();
		auto bad = complete;
		bad.data = {9};
		A::Load(&bad, shape.first, shape.second);
		A::OnPostLoad(true);
		before = prepared[0];
		A::Update();
		assert(prepared[0] == before);
	}
	for (unsigned char value : {7, 16, 0xFF}) {
		A::OnWorldReset(true);
		A::PrepareLoad();
		auto bad = complete;
		bad.data = {value};
		A::Load(&bad, 3, 1);
		A::OnPostLoad(true);
		before = prepared[0];
		A::Update();
		assert(prepared[0] == before);
	}
	A::OnWorldReset(true);
	A::PrepareLoad();
	auto duplicate = complete;
	A::Load(&complete, 3, 1);
	A::Load(&duplicate, 3, 1);
	A::OnPostLoad(true);
	before = prepared[0];
	A::Update();
	assert(prepared[0] == before);
	puts("PASS reentry, reset during preparation, malformed and duplicate records");
}
