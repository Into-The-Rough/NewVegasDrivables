#include "dynamics/BicycleGroundFit.h"
#include "drivables/BicycleRenderLayout.h"
#include "drivables/BicycleRenderDiagnostics.h"
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#define __thiscall
#define __fastcall
using UInt32 = uint32_t;

struct NiVector3 { float x = 0, y = 0, z = 0; };

struct NiMatrix33 { float cr[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}; };

struct NiTransform {
	NiMatrix33 rotate;
	NiVector3 translate;
};
struct NiGeometry;

struct NiAVObject {
	NiTransform m_transformWorld;
	NiGeometry* shape = nullptr;

	NiGeometry* GetNiGeometry() { return shape; }
};

struct NiSkinInstance {
	Drivables::BicycleRenderDiagnostics::SkinDataView* skinData = nullptr;
	NiAVObject** pBones = nullptr;
	uint32_t frameID = 7, numMatrices = 17;
};

struct NiGeometry { NiSkinInstance* skinInstance = nullptr; };

struct TESObjectREFR {
	bool GetIsReference() { return true; }
};

struct PlayerCharacter : TESObjectREFR {
	NiVector3 position;
	uint8_t* body = nullptr;
	static inline PlayerCharacter* instance = nullptr;

	static PlayerCharacter* GetSingleton() { return instance; }

	uint8_t* GetRefNiNode() { return body; }
};

static uint32_t threadId = 1;

static uint32_t GetCurrentThreadId() { return threadId; }

using Original = int (*)(void*, void*, uint8_t, uint8_t);
using Hook = int (*)(void*, void*, void*, uint8_t, uint8_t);
static uintptr_t hooks[2] = {}, originals[2] = {};
static bool failInstall = false;
static int restored = 0;

struct CallDetour {
	uintptr_t original = 0;

	bool ReplaceCall(uint32_t address, uintptr_t hook)
	{
		int slot = address == 0x870244 ? 0 : 1;
		if (slot && failInstall) return false;
		original = originals[slot];
		hooks[slot] = hook;
		return true;
	}

	uintptr_t GetOverwrittenAddr() const { return original; }
};

static void WriteRelCall(uint32_t address, uintptr_t original)
{
	int slot = address == 0x870244 ? 0 : 1;
	assert(original == originals[slot]);
	hooks[slot] = 0;
	++restored;
}

namespace Drivables {
	struct SuspensionWheelVisualFrame {
		uint8_t* node[4] = {};
		int count = 4;
	};

	namespace WheelClearance {
		struct Scene {
			TESObjectREFR* vehicle;
			TESObjectREFR* ignore;
			uint8_t* root;
			uint32_t filterInfo, refID;
		};
	}

	struct Session {
		bool driving = true;
		uint32_t vehRefID = 42;
	} s_playerSession;

	static uint32_t frame = 1;

	UInt32 DrivablesFrame() { return frame; }

	static NiAVObject root, wheels[2], shapes[2], bones[2][17], lean, seat;
	NiVector3 s_lastCameraWorld;
	bool s_lastCameraValid = false;
	static NiGeometry geometry[2];
	static NiSkinInstance skins[2];
	static BicycleRenderDiagnostics::SkinDataView data[2];
	static NiAVObject* boneArray[2][17];
	static TESObjectREFR vehicle;
	static bool loaded = true;
	static int rays = 0, lookups = 0, searches = 0;

	static TESObjectREFR* LookupForm(uint32_t id)
	{
		++lookups;
		return loaded && id == 42 ? &vehicle : nullptr;
	}

	static uint8_t* GetVehicleNode(TESObjectREFR*) { return (uint8_t*)&root; }

	static uint8_t* FindWheelNode(uint8_t*, const char* name)
	{
		++searches;
		if (!std::strcmp(name, "##DrvLean")) return (uint8_t*)&lean;
		if (!std::strcmp(name, "RotControl")) return (uint8_t*)&seat;
		int i = std::strstr(name, "RL") ? 1 : 0;
		return (uint8_t*)(std::strstr(name, "Geometry") ? &shapes[i] : &wheels[i]);
	}

	static bool WheelAxis(NiAVObject*, float& x, float& y, float& z, float& scale)
	{
		x = z = 0;
		y = scale = 1;
		return true;
	}

	static bool ProbeVisualWheelSupport(float, float, float, uint32_t, float* height, TESObjectREFR*, PlayerCharacter*, void*)
	{
		++rays;
		*height = 0;
		return true;
	}

	static std::vector<std::string> messages;

	static void Log(const char* fmt, ...)
	{
		char text[2048];
		va_list args;
		va_start(args, fmt);
		vsnprintf(text, sizeof(text), fmt, args);
		va_end(args);
		messages.emplace_back(text);
	}
}

namespace Drivables::BicycleGroundSurface {
	struct Probe {
		const WheelClearance::Scene& scene;

		explicit Probe(const WheelClearance::Scene& scene) : scene(scene) {}

		bool operator()(float x, float y, float z, float& height)
		{
			return ProbeVisualWheelSupport(x, y, z, scene.filterInfo, &height, scene.vehicle, nullptr, nullptr);
		}
	};
}

//PRODUCTION
static int calls[2] = {}, action = 0;

static int First(void* self, void* target, uint8_t menu, uint8_t pipboy)
{
	assert(self == (void*)1 && target == (void*)2 && menu == 3 && pipboy == 4);
	++calls[0];
	if (action == 1) Drivables::wheels[0].m_transformWorld.translate.z -= 5;
	if (action == 2) Drivables::loaded = false;
	if (action == 3) ((Hook)hooks[1])(self, nullptr, target, menu, pipboy);
	return 123;
}

static int Second(void*, void*, uint8_t, uint8_t)
{
	++calls[1];
	return 456;
}

static bool Has(const char* text)
{
	for (const auto& line : Drivables::messages)
		if (line.find(text) != std::string::npos) return true;
	return false;
}

int main(int argc, char** argv)
{
	using namespace Drivables;
	assert(argc == 2);
	failInstall = std::strcmp(argv[1], "fail") == 0;
	originals[0] = (uintptr_t)First;
	originals[1] = (uintptr_t)Second;
	for (int i = 0; i < 2; ++i) {
		wheels[i].m_transformWorld.translate = {float(i * 80), 0, 24.58f};
		shapes[i].shape = &geometry[i];
		geometry[i].skinInstance = &skins[i];
		data[i].boneCount = 17;
		skins[i].skinData = &data[i];
		skins[i].pBones = boneArray[i];
		for (int b = 0; b < 17; ++b) boneArray[i][b] = &bones[i][b];
	}
	SuspensionWheelVisualFrame visual{{(uint8_t*)&wheels[0], nullptr, (uint8_t*)&wheels[1], nullptr}};
	WheelClearance::Scene scene{&vehicle, nullptr, (uint8_t*)&root, 0, 42};
	float radius[4] = {24.5f, 24.5f, 24.5f, 24.5f};
	auto capture = [&](bool sample) {
		BicycleRenderDiagnostics::Capture(scene, visual, radius, {8, 0.05f, 1.5f, true, true}, sample);
	};
	auto render = [&] {
		return ((Hook)hooks[0])((void*)1, nullptr, (void*)2, 3, 4);
	};
	capture(true);
	if (failInstall) {
		assert(!hooks[0] && !hooks[1] && restored == 1);
		puts("PASS render hooks: installation rollback");
		return 0;
	}
	assert(render() == 123 && calls[0] == 1 && Has("bones 17/17"));
	assert(rays == 0 && lookups == 2);
	int before = lookups;
	int searched = searches;
	render();
	assert(lookups == before && calls[0] == 2 && searches == searched);
	++frame;
	capture(false);
	action = 1;
	render();
	assert(rays == 0);
	//an unsampled frame only measures the rider: one lookup, no wheel searches
	assert(!Has("maxMove 5.0000") && searches == searched && lookups == before + 1);
	before = lookups;
	wheels[0].m_transformWorld.translate.z += 5;
	++frame;
	capture(true);
	action = 1;
	render();
	assert(Has("maxMove 5.0000") && lookups == before + 2);
	wheels[0].m_transformWorld.translate.z += 5;
	before = lookups;
	++frame;
	capture(true);
	action = 2;
	size_t lines = messages.size();
	render();
	assert(rays == 0 && lookups == before + 2 && messages.size() == lines + 2);
	loaded = true;
	++frame;
	capture(true);
	before = lookups;
	action = 3;
	assert(render() == 123 && calls[1] == 1 && rays == 0 && lookups == before + 2);
	action = 0;
	++frame;
	capture(true);
	before = lookups;
	threadId = 2;
	assert(render() == 123 && lookups == before);
	threadId = 1;
	s_playerSession.driving = false;
	render();
	assert(lookups == before);
	s_playerSession.driving = true;
	++frame;
	capture(true);
	++frame;
	before = lookups;
	render();
	assert(lookups == before);
	++frame;
	capture(true);
	data[0].boneCount = 1000;
	render();
	assert(Has("bones 0/0"));
	assert(((Hook)hooks[1])((void*)1, nullptr, (void*)2, 3, 4) == 456);
	assert(wheels[0].m_transformWorld.translate.z == 24.58f && rays == 0);
	//the rider's pelvis, held in the bike's frame, jumping between consecutive drawn frames is logged
	data[0].boneCount = 17;
	PlayerCharacter player;
	player.body = (uint8_t*)&root;
	PlayerCharacter::instance = &player;
	++frame;
	capture(false);
	render();
	assert(!Has("bicycle rider jump"));
	wheels[0].m_transformWorld.translate.z += 3;
	++frame;
	capture(false);
	render();
	assert(Has("bicycle rider jump") && Has("moved 3.00"));
	wheels[0].m_transformWorld.translate.z -= 3;
	++frame;
	capture(true);
	render();
	assert(Has("bicycle rider render:") && Has("largest jump 3.00"));
	//every drawn frame logs the fit and the lean, seat frame, actor and camera against the root
	assert(Has("bicycle draw: frame") && Has("fit 8 used 1 pitch 0.05000 lift 1.500 root z 0.00 lean 0.00 seat 0.00 actor 0.00 camera 0 0.00"));
	root.m_transformWorld.translate.z = 100;
	lean.m_transformWorld.translate.z = 102;
	seat.m_transformWorld.translate = {10, 0, 105};
	player.position.z = 126;
	s_lastCameraWorld = {10, -200, 180};
	s_lastCameraValid = true;
	++frame;
	capture(false);
	render();
	assert(Has("root z 100.00 lean 2.00 seat 5.00 actor 26.00 camera 1 80.00 pelvis in seat -10.00/0.00/-80.42 camera in seat 0.00/-200.00/75.00"));
	s_lastCameraValid = false;
	PlayerCharacter::instance = nullptr;
	puts("PASS bicycle render trace: both original calls/args/returns, recursive render, unload across callback, stale frame, wrong thread/session, bounded skin reads, sampled pose capture, zero clearance rays, pose preservation, the rider pelvis jump trace and the drawn frame trace");
}
