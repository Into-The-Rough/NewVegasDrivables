#pragma once

#include <cstdint>

struct AnimData;
class TESIdleForm;
class NiNode;

namespace HorsePivotTrace
{
	struct Snapshot
	{
		std::uintptr_t data = 0, idle = 0, sequence = 0;
		unsigned expected = 0, form = 0, queued = 0;
		unsigned idleState = ~0u, sequenceState = ~0u, cycle = ~0u;
		float clock = 0, sample = 0, begin = 0, end = 0, frequency = 0, blendEnd = 0;
		bool playing = false;
	};

	struct Frame
	{
		Snapshot horse, rider;
		float elapsed = 0, rate = 0;
	};

	struct State
	{
		Frame previous;
		bool sampled = false, reported = false;
	};

	Snapshot Capture(AnimData* data, TESIdleForm* expected, bool playing);
	void Observe(State& state, const Frame& frame, bool started);
	void CaptureNeck(NiNode* root, bool lifeWaiting);
	void CaptureHeadBlend(AnimData* data);
}
