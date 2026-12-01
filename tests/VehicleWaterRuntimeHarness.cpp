#include "../drivables/Config.h"
#include "../drivables/VehicleWater.h"
#include <cassert>
#include <map>
#include <string>
#include <vector>
#include <cstdio>
#include <limits>

using Drivables::Config;
using Drivables::UsesHullWaterDamage;
struct NiVector3 { float x = 0, y = 0, z = 0; };
struct NiTransform { float rotate[9] = {1,0,0,0,1,0,0,0,1}; NiVector3 translate; float scale = 1; };
struct NiAVObject { NiTransform m_transformWorld; };
constexpr int kFormType_TESObjectREFR = 1;
struct TESForm
{
	UInt32 refID = 0;
	int typeID = kFormType_TESObjectREFR;
	bool actor = false;
	bool IsActor() const { return actor; }
};
struct TESBoundObject : TESForm { short bounds[6] = {-50,-50,0,50,50,100}; };
struct TESObjectCELL
{
	enum { kCellFlag_HasWater = 2 };
	int cellFlags = kCellFlag_HasWater;
	float height = 75;
};
struct TESObjectREFR : TESForm
{
	TESBoundObject* baseForm = nullptr;
	TESObjectCELL* parentCell = nullptr;
	NiAVObject node;
	Config config;
	float water = 75, health = 100;
	bool valid = true, disabled = false, deleted = false, rendered = true;
	bool driving = false, hull = false, hasProfile = true;
	bool GetDisabled() const { return disabled; }
	bool IsDeleted() const { return deleted; }
};
static TESBoundObject base;
static TESObjectCELL cell;
static TESObjectREFR vehicles[80];
static std::vector<std::string> events;
static bool pointValid = true;
static float pointHeight = 75;
static int mutation = 0;
static void (*forgetTrack)(UInt32) = nullptr;
static void (*resetTracks)() = nullptr;
static bool (*consumeCause)(UInt32) = nullptr;

static void Record(const char* action, UInt32 id = 0)
{
	events.push_back(std::string(action) + ':' + std::to_string(id));
}
static TESForm* LookupForm(UInt32 id)
{
	Record("lookup", id);
	return id && id <= 80 && vehicles[id-1].valid ? &vehicles[id-1] : nullptr;
}
static UInt8* GetVehicleNode(TESObjectREFR* vehicle)
{
	Record("node", vehicle->refID);
	return vehicle->rendered ? (UInt8*)&vehicle->node : nullptr;
}
template<class T> T ThisCall(UInt32 address, TESObjectREFR* vehicle)
{
	assert(address == 0x57B0A0);
	Record("cached-water", vehicle->refID);
	return vehicle->water;
}
template<class T> T ThisCall(UInt32 address, TESObjectCELL* source)
{
	assert(address == 0x5471E0);
	Record("cell-water");
	return source->height;
}
static bool ProbeWaterHeight(const NiVector3&, TESObjectCELL*, float& height)
{
	Record("point-water"); height = pointHeight; return pointValid;
}
namespace SceneQueries { using ::ProbeWaterHeight; }
static bool AnySessionDriving(UInt32 id)
{
	Record("driving", id); return vehicles[id-1].driving;
}
static Config* ProfileForVehicle(TESObjectREFR* vehicle)
{
	Record("profile", vehicle->refID); return vehicle->hasProfile ? &vehicle->config : nullptr;
}
static float VehicleCurrentHealth(TESObjectREFR* vehicle)
{
	Record("health", vehicle->refID); return vehicle->health;
}
namespace OneBody
{
	static bool IsHull(UInt32 id) { Record("hull", id); return vehicles[id-1].hull; }
}
static void DamageVehicle(TESObjectREFR* vehicle, float amount, bool fire)
{
	Record("damage", vehicle->refID);
	assert(!fire && amount > vehicle->health);
	vehicle->health -= amount;
	if (mutation == 1) { forgetTrack(vehicle->refID); vehicle->valid = false; }
	if (mutation == 2) resetTracks();
}
static void HulkSwap(TESObjectREFR* vehicle)
{
	Record(consumeCause(vehicle->refID) ? "water-wreck" : "other-wreck", vehicle->refID);
	vehicle->valid = false;
}
static void Log(const char* format, ...) { events.emplace_back(format); }

//production state and control flow; only engine/project boundaries above are mocked
#include <WaterRuntime.inc>
namespace B = Before::VehicleWaterRuntime;
namespace A = After::VehicleWaterRuntime;
static const A::Services services {AnySessionDriving, ProfileForVehicle,
	VehicleCurrentHealth, DamageVehicle, HulkSwap};
static void UpdateAfter(float dt) { A::UpdateTracked(dt, services); }

struct TrackValue
{
	UInt32 id;
	float floodTime, destroyTime, fraction;
	bool flooded, pending;
	bool operator==(const TrackValue& other) const
	{
		return id == other.id && floodTime == other.floodTime && destroyTime == other.destroyTime
			&& fraction == other.fraction && flooded == other.flooded && pending == other.pending;
	}
};
template<class Map> static std::vector<TrackValue> Snapshot(const Map& tracks)
{
	std::vector<TrackValue> result;
	for (auto& [id, track] : tracks) result.push_back({id, track.state.floodTime,
		track.state.destroyTime, track.fraction, track.state.flooded, track.wreckPending});
	return result;
}
static auto BeforeTracks() { return Snapshot(B::s_tracks); }
static auto AfterTracks() { return Snapshot(A::s_tracks); }
struct Api
{
	decltype(&A::ObserveDriven) observe;
	decltype(&A::MountBlocked) blocked;
	void (*update)(float);
	decltype(&A::Forget) forget;
	decltype(&A::Reset) reset;
	decltype(&A::TakeWreckCause) consume;
	std::vector<TrackValue> (*snapshot)();
};
static const Api before {B::ObserveDriven, B::MountBlocked, B::UpdateTracked,
	B::Forget, B::Reset, B::TakeWreckCause, BeforeTracks};
static const Api after {A::ObserveDriven, A::MountBlocked, UpdateAfter,
	A::Forget, A::Reset, A::TakeWreckCause, AfterTracks};
static void Prepare(const Api& api)
{
	api.reset(); events.clear(); cell = {}; base = {};
	pointValid = true; pointHeight = 75; mutation = 0;
	forgetTrack = api.forget; resetTracks = api.reset; consumeCause = api.consume;
	for (int i = 0; i < 80; i++) {
		vehicles[i] = {}; vehicles[i].refID = i + 1;
		vehicles[i].baseForm = &base; vehicles[i].parentCell = &cell;
	}
}
struct Observation
{
	std::vector<std::string> calls;
	std::vector<TrackValue> tracks;
	std::vector<float> health;
	std::vector<bool> valid;
	bool first = false, second = false, third = false;
	bool operator==(const Observation& other) const
	{
		return calls == other.calls && tracks == other.tracks && health == other.health
			&& valid == other.valid && first == other.first && second == other.second && third == other.third;
	}
};
static Observation Capture(const Api& api, bool a = false, bool b = false, bool c = false)
{
	Observation result {events, api.snapshot(), {}, {}, a, b, c};
	for (auto& vehicle : vehicles) { result.health.push_back(vehicle.health); result.valid.push_back(vehicle.valid); }
	events.clear(); return result;
}
static std::vector<Observation> Replay(const Api& api, unsigned seed)
{
	Prepare(api);
	std::vector<Observation> result;
	for (int step = 0; step < 600; step++) {
		seed = seed * 1664525u + 1013904223u;
		auto& vehicle = vehicles[(seed >> 12) % 80];
		vehicle.water = ((seed >> 20) % 130) - 10.0f;
		vehicle.rendered = (seed & 15) != 0;
		vehicle.driving = (seed & 31) == 0;
		vehicle.config.fixedWing = (seed & 7) == 1;
		pointHeight = vehicle.water;
		pointValid = (seed & 63) != 1;
		float dt = (seed & 7) * .03f;
		switch (step % 7) {
		case 0: result.push_back(Capture(api, api.blocked(&vehicle, vehicle.config))); break;
		case 1: case 2: {
			auto r = api.observe(&vehicle, vehicle.config, dt);
			result.push_back(Capture(api, r.floodStarted, r.recovered, r.destroy)); break;
		}
		case 3: api.update(dt); result.push_back(Capture(api)); break;
		case 4: api.forget(vehicle.refID); result.push_back(Capture(api)); break;
		case 5: result.push_back(Capture(api, api.consume(vehicle.refID))); break;
		case 6: api.update(dt); result.push_back(Capture(api)); break;
		}
	}
	return result;
}
static std::vector<Observation> Batch(const Api& api, int mode)
{
	Prepare(api);
	for (auto& vehicle : vehicles) {
		vehicle.water = 100;
		assert(api.blocked(&vehicle, vehicle.config));
		vehicle.actor = mode == 3;
		vehicle.hull = mode == 4;
	}
	mutation = mode;
	std::vector<Observation> result;
	for (int i = 0; i < 17; i++) { api.update(.1f); result.push_back(Capture(api)); }
	int wrecks = 0;
	for (auto& frame : result) {
		int damages = 0;
		for (auto& event : frame.calls) {
			if (event.rfind("damage:", 0) == 0) damages++;
			if (event.rfind("water-wreck:", 0) == 0) wrecks++;
		}
		assert(damages <= 64);
	}
	if (mode == 0 || mode == 3) assert(wrecks == 80 && api.snapshot().empty());
	if (mode == 4) { assert(wrecks == 0 && api.snapshot().size() == 80); assert(api.consume(1)); assert(!api.consume(1)); }
	if (mode == 1) assert(api.snapshot().empty());
	if (mode == 2) assert(api.snapshot().empty());
	return result;
}
int main()
{
	for (unsigned seed = 1; seed <= 20; seed++) assert(Replay(before, seed) == Replay(after, seed));
	for (int mode = 0; mode <= 4; mode++) assert(Batch(before, mode) == Batch(after, mode));
	Prepare(after);
	auto& vehicle = vehicles[0];
	vehicle.water = -FLT_MAX; cell.height = 75;
	assert(after.blocked(&vehicle, vehicle.config));
	cell.height = -FLT_MAX;
	assert(after.blocked(&vehicle, vehicle.config));
	cell.height = 40;
	assert(!after.blocked(&vehicle, vehicle.config) && after.snapshot().empty());
	vehicle.config.fixedWing = true; pointHeight = 100;
	assert(after.blocked(&vehicle, vehicle.config));
	pointValid = false; after.update(.1f);
	assert(after.snapshot()[0].flooded && after.snapshot()[0].destroyTime == 0);
	vehicle.disabled = true; after.update(.1f); assert(after.snapshot().empty());
	puts("water runtime: 12000 baseline frames, ordered effects, 64-wreck batching, damage reentry, queued hull causes and sampling contracts passed");
}
