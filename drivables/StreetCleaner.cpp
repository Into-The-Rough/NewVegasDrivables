#include "internal/prefix.h"
#include "StreetCleaner.h"
#include "SceneApi.h"
#include <cmath>

namespace Drivables::StreetCleaner
{
	static UInt32 s_vehicleID;
	static float s_angle;
	static float s_speed;

	void Reset()
	{
		s_vehicleID = 0;
		s_angle = 0;
		s_speed = 0;
	}

	bool Running()
	{
		return s_speed > 0.25f;
	}

	void Update(UInt32 vehicleID, UInt8* root, bool engineOn, bool active, float dt)
	{
		if (!vehicleID || !root) {
			Reset();
			return;
		}
		if (vehicleID != s_vehicleID) {
			Reset();
			s_vehicleID = vehicleID;
		}
		if (!std::isfinite(dt) || dt <= 0) return;
		if (dt > 0.1f) dt = 0.1f;
		constexpr float kBrushSpeed = 31.41592654f;
		float target = engineOn && active ? kBrushSpeed : 0;
		float change = 45.0f * dt;
		if (s_speed < target) s_speed = fminf(target, s_speed + change);
		else s_speed = fmaxf(target, s_speed - change);
		if (s_speed == 0) return;
		s_angle = fmodf(s_angle + s_speed * dt, 6.283185307f);
		//the authored brush starts at identity; the shared publisher updates with controllers disabled
		SetNodeAxisRot(root, "SweepBrush", 1, s_angle);
	}
}
