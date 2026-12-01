#include "drivables/AiAltitude.h"
#include <cmath>

namespace Drivables::AiAltitude
{
	constexpr float kUnitsPerMetre = 70.0f;
	constexpr float kGainPerMetre = 1.0f;		//m/s of command per metre of height error
	constexpr float kDeadbandMetres = 1.5f;
	constexpr float kSpoolTau = 0.4f;
	constexpr float kTouchdownRate = 2.5f; //m/s a landing sinks at over its last metres
	constexpr float kFlareMetres = 12.0f; //height over which a landing slows to that

	void Command(float& command, const Input& in)
	{
		float desired = in.targetValid ? in.targetZ
			: in.groundValid ? in.groundZ + in.cruiseGap : in.z;
		if (in.groundValid && desired < in.groundZ + in.minGap) desired = in.groundZ + in.minGap;
		float errMetres = (desired - in.z) / kUnitsPerMetre;
		float want = 0;
		if (in.land) {
			//a landing sinks all the way down, the flight planner takes the last of it and rests the craft
			float rate = in.climbRate * 0.75f;
			if (in.groundValid && rate > kTouchdownRate) {
				float flare = (in.z - in.groundZ) / kUnitsPerMetre / kFlareMetres;
				if (flare < 0) flare = 0;
				if (flare < 1) rate = kTouchdownRate + (rate - kTouchdownRate) * flare;
			}
			want = -rate;
		} else if (std::isfinite(errMetres) && std::fabs(errMetres) > kDeadbandMetres) {
			want = errMetres * kGainPerMetre;
			float up = in.climbRate, down = -in.climbRate * 0.75f;
			if (want > up) want = up; else if (want < down) want = down;
		}
		float dt = std::isfinite(in.dt) && in.dt > 0 && in.dt < 0.2f ? in.dt : 0.2f;
		float k = 1.0f - std::exp(-dt / kSpoolTau);
		command += (want - command) * k;
		if (want == 0 && std::fabs(command) < 0.25f) command = 0;
		if (!std::isfinite(command)) command = 0;
	}
}
