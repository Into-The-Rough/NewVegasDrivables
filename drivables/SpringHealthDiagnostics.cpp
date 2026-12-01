#include "SpringHealthDiagnostics.h"
#include "Log.h"
#include <cmath>

namespace Drivables::SpringHealthDiagnostics
{
	void Reset(State& state, UInt8 mode)
	{
		state.mode = mode;
		state.timer = 0;
		for (int w = 0; w < 4; w++) {
			state.minimum[w] = 999.0f;
			state.maximum[w] = -999.0f;
		}
	}

	void Update(State& state, const Config& config, const DriveActions& actions,
		const Frame& frame, float dt)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		if (!config.dynamicsTrace || !frame.calibrated) return;
		bool noInput = actions.throttle == 0 && actions.brake == 0 && actions.reverse == 0
			&& actions.steer == 0 && actions.handbrake == 0;
		UInt8 mode = frame.speed < 0.35f && noInput ? 1 : (frame.speed < 3.5f ? 2 : 0);
		if (!mode) {
			if (state.mode) Reset(state, 0);
			return;
		}
		if (mode != state.mode) Reset(state, mode);
		state.timer += dt;
		for (int w = 0; w < 4; w++) {
			if (frame.length[w] < state.minimum[w]) state.minimum[w] = frame.length[w];
			if (frame.length[w] > state.maximum[w]) state.maximum[w] = frame.length[w];
		}
		if (state.timer < 1.0f) return;
		float minF = config.restLenF - config.travelF, maxF = config.restLenF + config.travelF;
		float minR = config.restLenR - config.travelR, maxR = config.restLenR + config.travelR;
		bool grounded = frame.grounded[0] && frame.grounded[1] && frame.grounded[2] && frame.grounded[3];
		bool pinned = state.maximum[0] <= minF + 0.5f || state.maximum[1] <= minF + 0.5f
			|| state.maximum[2] <= minR + 0.5f || state.maximum[3] <= minR + 0.5f;
		bool symmetric = fabsf(frame.length[0] - frame.length[1]) < 4.0f
			&& fabsf(frame.length[2] - frame.length[3]) < 4.0f;
		bool ok = !frame.fallback && grounded && !pinned && symmetric;
		Log("dynspring: %s ok %u raw %.1f/%.1f anchor %.1f/%.1f rest %.1f/%.1f range %.1f..%.1f/%.1f..%.1f obs %.1f..%.1f %.1f..%.1f %.1f..%.1f %.1f..%.1f gnd %u%u%u%u body %.1f",
			mode == 1 ? "idle" : "roll", ok ? 1 : 0, frame.rawFront, frame.rawRear, frame.anchorFront, frame.anchorRear,
			config.restLenF, config.restLenR, minF, maxF, minR, maxR,
			state.minimum[0], state.maximum[0], state.minimum[1], state.maximum[1],
			state.minimum[2], state.maximum[2], state.minimum[3], state.maximum[3],
			frame.grounded[0] ? 1 : 0, frame.grounded[1] ? 1 : 0, frame.grounded[2] ? 1 : 0, frame.grounded[3] ? 1 : 0, frame.bodyOffset);
		Reset(state, mode);
	}
}
