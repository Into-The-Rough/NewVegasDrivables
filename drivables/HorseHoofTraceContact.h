#pragma once
namespace HorseHoofTraceContact
{
	enum Result : unsigned {
		kObserving,
		kSwing,
		kWindow,
		kGroundMiss,
		kTooFar,
		kSteep,
		kUnknown,
		kHard,
		kWater,
		kBudget,
		kDust,
		kSpawnFailed,
		kSnow,
		kSplash,
		kWet,
		kCount
	};
	struct Row
	{
		unsigned frame = 0, slot = 0, horse = 0, hoof = 0, profile = 0, result = 0;
		float phase = 0, x = 0, y = 0, z = 0, gap = 0, nx = 0, ny = 0, nz = 0;
		float lift = 0, plant = 0;
		int material = -1, surface = -1;
		unsigned landTexture = 0;
		float waterDepth = 0, effectZ = 0;
		float speed = 0, effort = 0, brake = 0, scale = 0;
		unsigned variant = 0;
	};
	void Begin();
	void Add(const Row& row);
	void End(const char* reason);
}
