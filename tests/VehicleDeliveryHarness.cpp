#include "Boundary.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <limits>
#include <string>
#include <vector>
#include <algorithm>

namespace D = Drivables::VehicleDelivery;
static constexpr UInt32 baseID = 0x01000ADB, vehicleID = 0xFF000123;
static TESBoundObject base;
static TESObjectREFR vehicle;
static PlayerCharacter player;
static Drivables::Config profile, global;
static unsigned world, places, moves, angles, relocates;
static UInt32 diagnosticBase;
struct SearchCall {
	float radius, searched;
	NiVector3 centre;
};
static std::vector<SearchCall> searches;
static bool wideClearValid;
static bool pcPresent, basePresent, profilePresent, cellPresent, mounted, live;
static bool floorValid, clearValid, wet, hull, registeredActor, living, cleanupFails, spawnFails;
static bool inArena, configPresent, insideCallback;
static const char* arenaRefusal;
static float floorHeight, waterHeight;
static std::vector<std::string> effects;
static std::function<void(const char*)> callback;

static void Touch(const char* name)
{
	effects.emplace_back(name);
	if (callback && !insideCallback) {
		insideCallback = true;
		callback(name);
		insideCallback = false;
	}
}

static bool Has(const char* name) { return std::find(effects.begin(), effects.end(), name) != effects.end(); }

static void Reset()
{
	world = 1;
	places = moves = angles = relocates = 0;
	diagnosticBase = 0;
	searches.clear();
	wideClearValid = false;
	base = {};
	base.refID = baseID;
	vehicle = {};
	vehicle.refID = vehicleID;
	vehicle.reference = true;
	vehicle.baseForm = &base;
	player = {};
	player.refID = 0x14;
	player.parentCell = &player;
	player.position = {10, 20, 30};
	profile = global = {};
	pcPresent = basePresent = profilePresent = cellPresent = floorValid = clearValid = hull = configPresent = true;
	mounted = live = wet = registeredActor = living = cleanupFails = spawnFails = inArena = insideCallback = false;
	arenaRefusal = nullptr;
	floorHeight = 5;
	waterHeight = 20;
	effects.clear();
	callback = {};
}

PlayerCharacter* PlayerCharacter::GetSingleton() { return pcPresent ? &player : nullptr; }

void Log(const char*, ...) {}

namespace Drivables {
	TESForm* LookupForm(UInt32 id)
	{
		if (id == baseID) return basePresent ? &base : nullptr;
		return id == vehicleID && live ? &vehicle : nullptr;
	}

	Config* ProfileForForm(UInt32 id) { return id == baseID && profilePresent ? &profile : nullptr; }
	bool IsRegisteredVehicleBase(TESForm* base) { return base && ProfileForForm(base->refID); }

	UInt32 SpawnedActorWorld() { return world; }

	UInt32 GetPlayerVehicle() { return mounted ? vehicleID : 0; }

	bool UsesRotorcraftPresentation(const Config& p) { return p.rotor; }

	namespace ConfigMenu {
		bool GetGlobalConfig(Config& p)
		{
			p = global;
			return configPresent;
		}
	}

	namespace ArenaVehicleAccess {
		const char* Refusal(UInt32) { return arenaRefusal; }
	}

	namespace Thunderdome {
		bool InArena() { return inArena; }
	}

	namespace SceneQueries {
		bool ProbeWaterHeight(const NiVector3&, void*, float& water)
		{
			water = waterHeight;
			return wet;
		}
	}

	bool RecoveryFloorAt(TESObjectREFR*, float, float, float, float* floor)
	{
		*floor = floorHeight;
		return floorValid;
	}

	bool FindClearGround(TESObjectREFR*, const Config& p, UInt32, const NiVector3& at, float, float, float radius,
		const NiVector3&, float, NiVector3* out, float* floor, float* pitch, float* roll, float* plane, float, UInt32 traceBase, float searched)
	{
		diagnosticBase = traceBase;
		searches.push_back({radius, searched, at});
		assert(p.marker == 42);
		if (!clearValid && !(wideClearValid && searched > 0)) return false;
		*out = at;
		if (searched > 0) out->x += 3000;
		*floor = *plane = floorHeight;
		*pitch = .1f;
		*roll = .2f;
		return true;
	}

	static TESObjectREFR* Place(TESObjectREFR*, TESForm* form, UInt32 count, UInt32, UInt32, float)
	{
		assert(form == &base && count == 1);
		++places;
		live = !spawnFails;
		Touch("place");
		return live ? &vehicle : nullptr;
	}

	uintptr_t kAddr_PlaceAtMe = reinterpret_cast<uintptr_t>(&Place);

	void MoveToRefRaw(TESObjectREFR* ref, TESObjectREFR* target, float x, float y, float z)
	{
		ref->position = {target->position.x + x, target->position.y + y, target->position.z + z};
		Touch(++moves == 1 ? "move1" : "move2");
	}

	void SetAngleZ(TESObjectREFR* ref, float, float, float z)
	{
		ref->rotation.z = z;
		Touch(++angles == 1 ? "angle1" : "angle2");
	}

	TESObjectREFR* ApiResolveVehicle(UInt32 id) { return id == vehicleID && live ? &vehicle : nullptr; }

	bool IsLivingMountActor(TESObjectREFR*) { return living; }

	bool IsRegisteredVehicleActor(TESObjectREFR*) { return registeredActor; }

	void NoteSeenVehicle(UInt32) { Touch("seen"); }

	bool SafeDeleteSpawnedRef(TESObjectREFR*, float)
	{
		Touch("delete");
		if (cleanupFails) return false;
		live = false;
		return true;
	}

	bool RefuelVehicle(UInt32 id)
	{
		assert(id == vehicleID);
		Touch("fuel");
		return true;
	}

	bool RepairVehicle(UInt32 id)
	{
		assert(id == vehicleID);
		Touch("repair");
		return true;
	}

	namespace OneBody {
		UInt32 WalkerProbeFilter() { return 0; }

		bool IsHull(UInt32) { return hull; }

		bool EnsureHull(TESObjectREFR*)
		{
			Touch("ensure");
			return hull;
		}

		void Relocate(TESObjectREFR* ref, const NiVector3& at, float, float, float)
		{
			ref->position = at;
			Touch(++relocates == 1 ? "relocate1" : "relocate2");
		}

		bool SettleWhenConfigured(UInt32)
		{
			Touch("settle");
			return true;
		}
	}

	namespace FlightQuery {
		bool ReadShapeAabb(TESObjectREFR*, FlightShell::Vec3& low, FlightShell::Vec3&)
		{
			low.z = -12;
			return true;
		}
	}

	namespace DeliveryCue {
		const char* Select(const Config& p)
		{
			assert(p.marker == 42);
			return "cue";
		}

		void Play(const char*, unsigned, const NiVector3&) { Touch("cue"); }
	}

	namespace CrashMarker {
		void Place(unsigned, int) { Touch("marker"); }
	}

#include "Factory.h"
}

int main()
{
	const char* failure = nullptr;
	Reset();
	assert(!D::Deliver(baseID, &failure) && failure && !places);
	global.spawnDebug = true;
	assert(!D::Deliver(baseID, &failure) && failure && !places);
	global.worldVehicleSpawning = true;
	assert(D::Deliver(baseID, &failure) == vehicleID && !failure && places == 1);
	assert(searches.size() == 1 && searches[0].radius == 1500 && searches[0].searched == 0);
	Reset();
	assert(D::DeliverReward(baseID, &failure) == vehicleID && !failure && places == 1);
	assert(!diagnosticBase);
	assert(searches.size() == 1 && searches[0].radius == 1500 && searches[0].searched == 0);
	assert(Has("settle") && Has("fuel") && Has("repair") && Has("cue") && Has("marker"));
	assert(std::fabs(vehicle.position.z - 21.f) < .001f);
	for (bool debug : {false, true}) {
		Reset();
		global.spawnDebug = global.worldVehicleSpawning = true;
		arenaRefusal = "THUNDERDOME ONLY";
		assert(!(debug ? D::Deliver(baseID, &failure) : D::DeliverReward(baseID, &failure)) && !places);
	}
	for (unsigned mode = 0; mode < 8; ++mode) {
		Reset();
		if (mode == 0) floorValid = false;
		if (mode == 1) floorHeight = std::numeric_limits<float>::quiet_NaN();
		if (mode == 2) wet = true;
		if (mode == 3) profile.boat = 1;
		if (mode == 4) clearValid = false;
		if (mode == 5) mounted = true;
		if (mode == 6) profilePresent = false;
		if (mode == 7) base.bound = false;
		assert(!D::DeliverReward(baseID, &failure) && failure && !places && !live);
		if (mode == 4) assert(searches.size() == 1);
	}
	Reset();
	profile.boat = 1;
	wet = true;
	assert(D::DeliverReward(baseID, &failure) == vehicleID && places == 1 && !Has("settle"));
	Reset();
	clearValid = false;
	global.spawnDebug = global.worldVehicleSpawning = true;
	assert(D::Deliver(baseID, &failure) == vehicleID && places == 1);
	assert(diagnosticBase == baseID);
	assert(searches.size() == 2 && searches[1].radius == 4200 && searches[1].searched == searches[0].radius);
	assert(vehicle.position.x == searches[0].centre.x && vehicle.position.y == searches[0].centre.y);
	Reset();
	clearValid = false;
	wideClearValid = true;
	global.spawnDebug = global.worldVehicleSpawning = true;
	assert(D::Deliver(baseID, &failure) == vehicleID && places == 1 && !failure);
	assert(searches.size() == 2 && searches[1].searched == searches[0].radius);
	assert(searches[1].centre.x == searches[0].centre.x && searches[1].centre.y == searches[0].centre.y);
	assert(vehicle.position.x == searches[0].centre.x + 3000 && vehicle.position.y == searches[0].centre.y);
	assert(Has("settle") && Has("fuel") && Has("repair") && Has("marker"));

	const char* stages[] = {"place", "move1", "ensure", "angle1", "relocate1", "seen", "move2", "angle2",
		"relocate2", "settle", "fuel", "repair", "cue", "marker"};
	for (const char* stage : stages) {
		Reset();
		callback = [stage](const char* event) {
			if (!std::strcmp(event, stage)) ++world;
		};
		assert(!D::DeliverReward(baseID, &failure) && failure && places == 1);
		assert(!effects.empty() && effects.back() == stage);
	}
	for (const char* stage : stages) {
		Reset();
		callback = [stage](const char* event) {
			if (std::strcmp(event, stage)) return;
			const char* nested = nullptr;
			assert(!D::DeliverReward(baseID, &nested) && std::strstr(nested, "BUSY"));
		};
		assert(D::DeliverReward(baseID, &failure) == vehicleID && places == 1);
	}
	Reset();
	callback = [](const char* event) {
		if (!std::strcmp(event, "place")) {
			profile.marker = -1;
			profile.boat = 1;
		}
	};
	assert(D::DeliverReward(baseID, &failure) == vehicleID && Has("settle"));

	for (const char* stage : {"place", "seen", "move2", "repair"}) {
		Reset();
		callback = [stage](const char* event) {
			if (!std::strcmp(event, stage)) pcPresent = false;
		};
		assert(!D::DeliverReward(baseID, &failure) && failure && places == 1 && !live && Has("delete"));
		callback = {};
		pcPresent = true;
		assert(D::DeliverReward(baseID, &failure) == vehicleID && places == 2);
	}
	for (const char* stage : {"move2", "angle2", "repair"}) {
		Reset();
		callback = [stage](const char* event) {
			if (!std::strcmp(event, stage)) vehicle.deleted = true;
		};
		assert(!D::DeliverReward(baseID, &failure) && failure && places == 1);
		assert(!effects.empty() && effects.back() == stage);
	}
	for (const char* stage : {"place", "seen"}) {
		Reset();
		cleanupFails = true;
		callback = [stage](const char* event) {
			if (!std::strcmp(event, stage)) pcPresent = false;
		};
		assert(D::DeliverReward(baseID, &failure) == vehicleID && failure && live && places == 1);
	}
	Reset();
	cleanupFails = true;
	callback = [](const char* event) {
		if (!std::strcmp(event, "seen")) pcPresent = false;
		if (!std::strcmp(event, "delete")) ++world;
	};
	assert(!D::DeliverReward(baseID, &failure) && failure && places == 1 && effects.back() == "delete");
	std::puts("Fresh delivery and production spawn factory fixtures passed");
}
