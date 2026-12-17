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
static TESObjectCELL cell, otherCell;
static NiVector3 createdAt;
static float avoidDistance, shift;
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
	player.parentCell = &cell;
	createdAt = {};
	avoidDistance = shift = 0;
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

	bool HorseWhistleSameSpace(TESObjectREFR* pc, TESObjectREFR* at)
	{
		return pc && at && pc->parentCell && pc->parentCell == at->parentCell;
	}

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
		const NiVector3& avoid, float distance, NiVector3* out, float* floor, float* pitch, float* roll, float* plane, float, UInt32 traceBase, float searched)
	{
		assert(avoid.x == player.position.x && avoid.y == player.position.y);
		avoidDistance = distance;
		diagnosticBase = traceBase;
		searches.push_back({radius, searched, at});
		assert(p.marker == 42);
		if (!clearValid && !(wideClearValid && searched > 0)) return false;
		*out = at;
		out->x += shift;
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

	constexpr unsigned LAYER_CAMERAPICK = 1;
	unsigned VehicleFilterInfo(TESObjectREFR*, unsigned layer) { return layer; }
	bool ProbeGround(float, float, float, unsigned, float* z, int*, TESForm**, TESObjectREFR*)
	{
		*z = floorHeight;
		return floorValid;
	}
	void CornerMessage(const char*) { Touch("refused"); }

	template<class T>
	T ThisCall(UInt32 address, DataHandler* data, TESForm* form, NiVector3* position, NiVector3* rotation,
		TESObjectCELL* target, void* space, TESObjectREFR* existing, int primitive, ExtraDataList* extra)
	{
		assert(address == 0x4698A0 && data == DataHandler::GetSingleton() && form == &base);
		assert(target == player.parentCell && space == target->worldSpace && !existing && !primitive && !extra);
		createdAt = vehicle.position = *position;
		vehicle.rotation = *rotation;
		++places;
		live = !spawnFails;
		Touch("create");
		return live ? &vehicle : nullptr;
	}

	struct Args {
		bool ExtractArgsEx(TESForm* at, float ahead, float right, TESForm** b, TESForm** a, float* x, float* y)
		{
			*b = &base;
			*a = at;
			*x = ahead;
			*y = right;
			return true;
		}
	} args;
	auto* s_script = &args;
#define COMMAND_ARGS TESObjectREFR *thisObj, TESForm *anchor, float forward, float side, UInt32 *result
#define EXTRACT_ARGS_EX anchor, forward, side
#include "Factory.h"
#undef EXTRACT_ARGS_EX
#undef COMMAND_ARGS
}

static UInt32 Command(TESForm* at = nullptr, float ahead = 0, float right = 0, TESObjectREFR* caller = nullptr)
{
	UInt32 id = ~0u;
	assert(Drivables::Cmd_DrvSpawnVehicle_Execute(caller, at, ahead, right, &id));
	return id;
}

static void TestCommand()
{
	using Drivables::apcBounds;
	for (float heading : {0.f, 1.57079633f, -1.57079633f, 3.14159265f}) {
		Reset();
		std::copy_n(apcBounds, 6, base.bounds);
		player.rotation.z = heading;
		assert(Command() == vehicleID && Has("create") && !Has("place") && !moves && places == 1);
		float x = createdAt.x - player.position.x, y = createdAt.y - player.position.y;
		assert(std::fabs(x * std::sin(heading) + y * std::cos(heading) - 399.122f) < .01f);
		assert(std::fabs(x * std::cos(heading) - y * std::sin(heading)) < .01f);
		assert(avoidDistance > 398 && createdAt.z == floorHeight + 5);
		assert(vehicle.position.x == createdAt.x && vehicle.position.y == createdAt.y);
		assert(!Has("fuel") && !Has("cue") && !Has("marker"));
	}
	Reset();
	player.reference = true;
	shift = 350;
	assert(Command(&player) == vehicleID && createdAt.x == player.position.x + shift);
	Reset();
	clearValid = false;
	assert(!Command(nullptr, 0, 0, &player) && !places && Has("refused"));
	Reset();
	TESObjectREFR marker;
	marker.reference = true;
	marker.parentCell = &cell;
	marker.position = {500, 700, 90};
	assert(Command(&marker) == vehicleID && createdAt.x == 500 && createdAt.y == 700 && createdAt.z == 94);
	Reset();
	marker.rotation.z = 1.57079633f;
	assert(Command(&marker, 200, 50) == vehicleID && !moves && searches.empty());
	assert(std::fabs(createdAt.x - 700) < .01f && std::fabs(createdAt.y - 650) < .01f && createdAt.z == floorHeight + 4);
	Reset();
	assert(!Command(&base) && !Command(nullptr, 4097) && !Command(nullptr, NAN) && !places);
	arenaRefusal = "THUNDERDOME ONLY";
	assert(!Command() && !places);
	Reset();
	profile.boat = 1;
	wet = true;
	assert(Command() == vehicleID && createdAt.z == waterHeight + 4 && createdAt.y > player.position.y);
	Reset();
	callback = [](const char* event) {
		if (!std::strcmp(event, "create")) ++world;
	};
	assert(!Command() && !Has("ensure") && !moves);
	puts("PASS DrvSpawnVehicle: Marine APC clearance, alternate ground, refusal, marker, offsets, water and world change");
}

int main()
{
	TestCommand();
	Reset();
	TESObjectREFR remote;
	remote.parentCell = &otherCell;
	assert(!Drivables::SpawnVehicle(baseID, &remote) && !places);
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
