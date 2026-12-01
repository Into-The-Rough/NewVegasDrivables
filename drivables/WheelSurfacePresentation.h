#pragma once
#include "Config.h"

struct NiVector3;
namespace Drivables::WheelSurfacePresentation
{
	struct State
	{
		float tireSmokeScale[6] = {};
		float tireDustScale[6] = {};
		float tireFxPulse[4] = {};
		float donutSmokeBuildup = 0;
		bool tireSmoke = false;
		bool tireSmokeWheel[6] = {};
		bool tireDustWheel[6] = {};
	};
	struct Surface
	{
		const SInt32* material;
		const UInt8* surface;
		const int* tandemMaterial;
		const float* tandemSupport;
	};
	struct RearContact { const NiVector3& point; bool valid; };
	void Reset(State& state, UInt8* root);
	void Update(State& state, UInt8* root, const Config& c,
		const DrivingDynamics::State& dynamics, const Surface& materials,
		RearContact contact, bool tyreSurfaceFx, float dt);
}
