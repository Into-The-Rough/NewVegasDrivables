#include "drivables/Config.h"
#include "dynamics/HavokBody.h"
#include "dynamics/TyreDeformation.h"
#include "dynamics/SuspensionContactShadow.h"
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cmath>
#define __cdecl
using Drivables::Config;

struct NiVector3 {
	float x = 0, y = 0, z = 0;
};

struct NiTransform {
	float rotation[9] = {};
	NiVector3 translate;
	float scale = 1;
};

struct NiAVObject {
	char pad[0x34] = {};
	NiTransform m_transformLocal;
	float rest = 0;
};

using NiNode = NiAVObject;
static_assert(offsetof(NiAVObject, m_transformLocal) + offsetof(NiTransform, translate) == 0x58);
NiAVObject nodes[4];
const char* kWheelNames6[] = {"WheelFL", "WheelFR", "WheelRL", "WheelRR", "WheelR2L", "WheelR2R"};

UInt8* Lookup(UInt8*, const char* name)
{
	for (int w = 0; w < 4; ++w)
		if (!std::strcmp(name, kWheelNames6[w])) return (UInt8*)&nodes[w];
	return nullptr;
}

const auto kAddr_GetObjectByName = &Lookup;

float RestZ(UInt8* node, const char*) { return ((NiAVObject*)node)->rest; }

UInt8* FindTyreBone(UInt8*, const char*) { return nullptr; }

void UpdateSceneObject(UInt8*) {}

void SetNodeAxisRot(UInt8*, const char*, int, float) {}

namespace PuncturedTyre {
	NiNode* Find(NiAVObject*) { return nullptr; }

	float Drop(NiNode*, float) { return 0; }
}

namespace ChassisPresentation {
	struct State {
		bool hkMountVisualActive = false;
		float hkMountVisualTime = 0, hkMountWheelZ[4] = {};
	};
}

struct SuspensionWheelVisualFrame {
	UInt8* node[6] = {};
	bool hit[6] = {};
	float ground[6] = {}, support[6] = {}, rail[6] = {}, rawTravel[6] = {}, travelCap[6] = {}, appliedTravel[6] = {};
	int count = 4;
};

struct State {
	float wheelAng = 0, rearWheelAng = 0, crankAng = 0;
};

struct Suspension {
	const float* travel;
	const bool* hit;
	const float* ground;
	const float* support;
	const float* tandemTravel;
	const bool* tandemHit;
	const float* tandemGround;
	const float* tandemSupport;
	const float* airOffset;
	const float* deflate;
	float dt;
	bool passive;
};

constexpr float kMountVisualDuration = 0.45f;

//PRODUCTION
int main()
{
	Config config;
	//PROFILE
	float rest[4] = {REST_VALUES};
	float parent[4] = {PARENT_VALUES};
	float travel[4], zero[6] = {}, support[4] = {1, 1, 1, 1};
	bool hit[4] = {true, true, true, true};
	for (int w = 0; w < 4; ++w) {
		nodes[w].rest = rest[w];
		nodes[w].m_transformLocal.translate.z = rest[w];
		travel[w] = HavokBody::ClampWheelPresentationFloor(
			HavokBody::MountWheelTarget(rest[w], 18, 18, config.hkTravelGain, false),
			w < 2 ? config.wheelUpF : config.wheelUpR);
	}
	assert(travel[0] == 0 && travel[2] == 28);
	Suspension suspension = {travel, hit, zero, support, zero, hit, zero, support, zero, zero, 1.f / 60, false};
	State state;
	ChassisPresentation::State chassis;
	SuspensionWheelVisualFrame frame;
	Config legacy = config;
	legacy.wheelTravelDownF = legacy.wheelTravelDownR = -1;
	Place(state, chassis, legacy, suspension, nullptr, zero, frame);
	assert(std::fabs(frame.appliedTravel[0] + 32.062f) < .001f);
	assert(parent[0] + nodes[0].m_transformLocal.translate.z < -23);
	for (int fps : {30, 60, 144}) {
		suspension.dt = 1.f / fps;
		chassis.hkMountVisualActive = true;
		chassis.hkMountVisualTime = 0;
		for (int w = 0; w < 4; ++w) chassis.hkMountWheelZ[w] = rest[w];
		for (int i = 0; i < fps * 2; ++i) {
			state.wheelAng += .07f;
			Place(state, chassis, config, suspension, nullptr, zero, frame);
			for (int w = 0; w < 4; ++w) {
				assert(frame.appliedTravel[w] == 0);
				assert(std::fabs(nodes[w].m_transformLocal.translate.z - rest[w]) < .001f);
			}
			assert(std::fabs(parent[0] + nodes[0].m_transformLocal.translate.z - 8.106606f) < .001f);
		}
	}
	std::puts("PASS wheelchair actual wheel placement: legacy caster drops 32.062, profile keeps all four hubs attached through mount and spin at 30/60/144 Hz");
}
