#include "nvse/GameAPI.h"
#include "nvse/GameData.h"
#include "JumpSlowMotion.h"
#include "camera/CameraMotionPolicy.h"
#include "Log.h"
#include <cmath>
namespace Drivables::JumpSlowMotion
{
	static float* const kTargetMultiplier = (float*)0x11AC3A4;
	static float* const kCurrentMultiplier = (float*)0x11AC3A0;
	constexpr UInt32 kSetMultiplier = 0xAA4DB0;
	//thiscall(timer, multiplier, immediate); zero lets the engine ease to the target
	constexpr float kGravity = 9.81f;
	//probes reach about this far below the hull, a miss means at least this much drop
	constexpr float kProbeReachMetres = 5.0f;

	float PredictedFlight(float airDuration, float verticalSpeed, float groundGap)
	{
		if (!std::isfinite(airDuration) || !std::isfinite(verticalSpeed)) return 0;
		float gap = std::isfinite(groundGap) && groundGap >= 0 ? groundGap : kProbeReachMetres;
		float remaining = (verticalSpeed + sqrtf(verticalSpeed * verticalSpeed + 2.0f * kGravity * gap)) / kGravity;
		return airDuration + (remaining > 0 ? remaining : 0);
	}

	void Release(State& state, const Config& config)
	{
		if (!state.slowmoOn) return;
		state.slowmoOn = false;
		if (fabsf(*kTargetMultiplier - config.slowmoJump) < 0.01f) {
			ThisCall<void>(kSetMultiplier, TimeGlobal::Get(), 1.0f, (char)0);
			Log("evt: SLOWMO release cur %.2f", *kCurrentMultiplier);
		}
	}
	void Advance(State& state, const Config& config, Frame frame, float dt)
	{
		//gta style jump slowmo, hold through the air and a beat past the landing. only
		//engage when nobody else owns time and only release while it is still ours
		if (CameraMotionPolicy::AllowsJumpSlowmo(config.cameraMotion,
			config.cameraJumpSlowmoEnabled) && AllowsJumpSlowmo(config) && !frame.passive
			&& config.slowmoJump > 0 && config.slowmoJump < 1.0f) {
			//one slowmo per fall: a graze or bounce must not re arm it, only sustained
			//wheels down driving does. tumbles belong to the director, not the clock
			if (!frame.airborne && !state.slowmoOn) {
				state.slowmoGroundT += dt;
				if (state.slowmoGroundT > 1.5f) state.slowmoSpent = false;
			}
			else state.slowmoGroundT = 0;
			bool slowmoTumble = frame.tumbling;
			//a big jump is judged by where it is heading, apex timing waits for the climb to end
			bool timingReady = config.slowmoTiming != 2 || frame.verticalSpeed <= 0;
			if (!frame.ai && !state.slowmoOn && !state.slowmoSpent && !slowmoTumble && frame.airborne
				&& frame.airDuration > config.slowmoMinAir && timingReady
				&& PredictedFlight(frame.airDuration, frame.verticalSpeed, frame.groundGap) >= config.slowmoMinFlight
				&& fabsf(*kTargetMultiplier - 1.0f) < 0.01f) {
				state.slowmoOn = true;
				state.slowmoLinger = 0.25f;
				state.slowmoTime = 0;
				//snap in hard, the eased engine ramp is too slow to read inside one jump
				ThisCall<void>(kSetMultiplier, TimeGlobal::Get(), config.slowmoJump, (char)1);
				Log("evt: SLOWMO engage air %.2f predicted %.2f gap %.1f vz %.1f", frame.airDuration,
					PredictedFlight(frame.airDuration, frame.verticalSpeed, frame.groundGap),
					frame.groundGap, frame.verticalSpeed);
			}
			else if (state.slowmoOn) {
				//dt runs on the slowed clock, the cap and linger count real seconds
				float cur = *kCurrentMultiplier;
				float realDt = dt / (cur > 0.05f ? cur : 0.05f);
				state.slowmoTime += realDt;
				if (frame.airborne) state.slowmoLinger = 0.25f;
				else state.slowmoLinger -= realDt;
				bool apexPassed = config.slowmoTiming == 1 && frame.verticalSpeed <= 0;
				if (state.slowmoLinger <= 0 || state.slowmoTime > config.slowmoMaxTime || apexPassed) {
					state.slowmoSpent = true;
					Release(state, config);
				}
			}
		}
		else if (!frame.passive) Release(state, config);
	}
}
