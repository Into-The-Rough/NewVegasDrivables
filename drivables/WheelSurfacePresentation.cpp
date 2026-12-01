#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "WheelSurfacePresentation.h"
#include "SceneApi.h"
#include "MotorcycleContact.h"
#include "MaterialApi.h"
#include "../dynamics/WheelSurfaceFx.h"
#include <cmath>

namespace Drivables
{
	float Approach(float cur, float target, float rate, float dt);
}
namespace Drivables::WheelSurfacePresentation
{
	void Reset(State& state, UInt8* root)
	{
		state.donutSmokeBuildup = 0;
		MotorcycleContact::Smoke((NiAVObject*)root, nullptr, 0, false);
		static const char* smokeNodes[6] = {
			"TireSmokeFL", "TireSmokeFR", "TireSmokeRL", "TireSmokeRR",
			"TireSmokeR2L", "TireSmokeR2R"
		};
		static const char* dustNodes[6] = {
			"TireDustFL", "TireDustFR", "TireDustRL", "TireDustRR",
			"TireDustR2L", "TireDustR2R"
		};
		for (int w = 0; w < 6; w++) {
			SetNodeScale(root, smokeNodes[w], 0);
			SetNodeScale(root, dustNodes[w], 0);
			state.tireSmokeScale[w] = state.tireDustScale[w] = 0;
			state.tireSmokeWheel[w] = state.tireDustWheel[w] = false;
		}
		state.tireSmoke = false;
	}
	void Update(State& state, UInt8* root, const Config& c,
		const DrivingDynamics::State& dynamics, const Surface& materials,
		RearContact contact, bool tyreSurfaceFx, float dt)
	{
		static const char* smokeNode[6] = {
			"TireSmokeFL", "TireSmokeFR", "TireSmokeRL", "TireSmokeRR",
			"TireSmokeR2L", "TireSmokeR2R"
		};
		static const char* dustNode[6] = {
			"TireDustFL", "TireDustFR", "TireDustRL", "TireDustRR",
			"TireDustR2L", "TireDustR2R"
		};
		float referenceLoad = c.mass * 9.81f / (c.bicycle ? 2.0f : 4.0f);
		WheelSurfaceFx::Output wheelTarget[6] = {};
		float smokeTarget[6] = {}, dustTarget[6] = {};
		auto resolveWheelFx = [&](int visual, int patchIndex, bool supported,
			int material, UInt8 surface) {
			if (c.bicycle && visual != 0 && visual != 2) return;
			const DrivingDynamics::ContactPatch& patch = dynamics.patch[patchIndex];
			float wheelRadius = patchIndex < 2 ? c.wheelRadF : c.wheelRadR;
			WheelSurfaceFx::Input input;
			input.supported = supported;
			input.surface = surface;
			input.surfaceResolved = material >= 0;
			input.water = material == kHavokWater;
			input.travelSpeed = patch.velocityLong;
			input.treadSpeed = patch.wheelOmega * (wheelRadius / 70.0f);
			input.slipLong = patch.slipRatio;
			input.slipLat = patch.slipAngle;
			input.normalLoad = patch.normalLoad;
			input.referenceLoad = referenceLoad;
			input.wheelRadius = wheelRadius;
			input.pulse = state.tireFxPulse[patchIndex];
			input.singleTrack = c.bicycle != 0;
			input.motorcycle = c.motorcycle != 0;
			if (tyreSurfaceFx) wheelTarget[visual] = WheelSurfaceFx::Resolve(input);
		};
		resolveWheelFx(0, 0, dynamics.patch[0].supported,
			materials.material[0], materials.surface[0]);
		resolveWheelFx(1, 1, dynamics.patch[1].supported,
			materials.material[1], materials.surface[1]);
		if (c.tandemRear) {
			for (int wheel = 0; wheel < 4; wheel++) {
				int patchIndex = 2 + (wheel & 1);
				int visual = wheel + 2;
				int material = materials.tandemMaterial[wheel];
				UInt8 surface = material >= 0
					? SurfaceClass(material) : materials.surface[patchIndex];
				resolveWheelFx(visual, patchIndex,
					dynamics.patch[patchIndex].supported
						&& materials.tandemSupport[wheel] > 0.20f,
					material, surface);
			}
		}
		else {
			resolveWheelFx(2, 2, dynamics.patch[2].supported,
				materials.material[2], materials.surface[2]);
			resolveWheelFx(3, 3, dynamics.patch[3].supported,
				materials.material[3], materials.surface[3]);
		}
		wheelTarget[2].smoke = WheelSurfaceFx::AdvanceDonutSmoke(
			state.donutSmokeBuildup, wheelTarget[2].smoke,
			c.motorcycle && dynamics.donut.active, dt);
		if (c.motorcycle)
			MotorcycleContact::Smoke((NiAVObject*)root, &contact.point,
				state.donutSmokeBuildup, contact.valid
					&& dynamics.donut.blend > 0 && wheelTarget[2].smoke > 0);
		for (int w = 0; w < 6; w++) {
			smokeTarget[w] = wheelTarget[w].smoke;
			dustTarget[w] = wheelTarget[w].dust;
		}
		if (c.tandemRear) {
			for (int side = 0; side < 2; side++) {
				int first = side + 2, second = side + 4;
				bool firstSmoke = wheelTarget[first].smoke > 0;
				bool secondSmoke = wheelTarget[second].smoke > 0;
				bool firstDust = wheelTarget[first].dust > 0;
				bool secondDust = wheelTarget[second].dust > 0;
				smokeTarget[first] = WheelSurfaceFx::TandemEmitterScale(
					wheelTarget[first].smoke, firstSmoke, secondSmoke, false);
				smokeTarget[second] = WheelSurfaceFx::TandemEmitterScale(
					wheelTarget[second].smoke, firstSmoke, secondSmoke, true);
				dustTarget[first] = WheelSurfaceFx::TandemEmitterScale(
					wheelTarget[first].dust, firstDust, secondDust, false);
				dustTarget[second] = WheelSurfaceFx::TandemEmitterScale(
					wheelTarget[second].dust, firstDust, secondDust, true);
			}
		}
		state.tireSmoke = false;
		for (int w = 0; w < 6; w++) {
			state.tireSmokeWheel[w] = smokeTarget[w] > 0;
			state.tireDustWheel[w] = dustTarget[w] > 0;
			//a bike's unused right-side smoke names belong to its twin exhausts
			if (c.bicycle && w != 0 && w != 2) continue;
			float smokeScale = tyreSurfaceFx
				? Approach(state.tireSmokeScale[w], smokeTarget[w],
					smokeTarget[w] > state.tireSmokeScale[w] ? 8.0f : 10.0f, dt) : 0;
			float dustScale = tyreSurfaceFx
				? Approach(state.tireDustScale[w], dustTarget[w],
					dustTarget[w] > state.tireDustScale[w] ? 8.0f : 10.0f, dt) : 0;
			if (smokeTarget[w] == 0 && smokeScale < 0.01f) smokeScale = 0;
			if (dustTarget[w] == 0 && dustScale < 0.01f) dustScale = 0;
			if (fabsf(smokeScale - state.tireSmokeScale[w]) > 0.001f) {
				state.tireSmokeScale[w] = smokeScale;
				SetNodeScale(root, smokeNode[w], smokeScale);
			}
			if (fabsf(dustScale - state.tireDustScale[w]) > 0.001f) {
				state.tireDustScale[w] = dustScale;
				SetNodeScale(root, dustNode[w], dustScale);
			}
			if (smokeTarget[w] > 0) state.tireSmoke = true;
		}
		for (int w = 0; w < 4; w++)
			WheelSurfaceFx::DecayPulse(state.tireFxPulse[w], dt);
	}
}
