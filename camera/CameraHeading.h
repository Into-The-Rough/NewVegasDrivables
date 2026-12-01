#pragma once

#include <cmath>

namespace CameraHeading
{
	constexpr float kMinFlat = 0.05f;

	inline float Wrap(float angle)
	{
		while (angle > 3.14159265f) angle -= 6.2831853f;
		while (angle < -3.14159265f) angle += 6.2831853f;
		return angle;
	}

	//heading a chase camera follows from a row major body matrix. the nose laid flat and
	//the left axis turned flat agree while the body is upright, so their sum stays defined
	//through a vertical nose or a vertical left. upside down they disagree, the one nearer
	//the previous heading is the way the car went over
	inline bool Follow(const float m[9], float previous, bool previousValid, float& out)
	{
		for (int i = 0; i < 9; i++)
			if (!std::isfinite(m[i])) return false;
		float nx = m[0], ny = m[3];
		float sx = m[4], sy = -m[1];
		float nose = std::sqrt(nx * nx + ny * ny), side = std::sqrt(sx * sx + sy * sy);
		if (m[8] >= 0 || !previousValid) {
			float x = nx + sx, y = ny + sy;
			if (std::sqrt(x * x + y * y) < kMinFlat) return false;
			out = std::atan2(x, y);
			return true;
		}
		bool noseFlat = nose >= kMinFlat, sideFlat = side >= kMinFlat;
		if (!noseFlat && !sideFlat) return false;
		float noseHeading = std::atan2(nx, ny), sideHeading = std::atan2(sx, sy);
		if (!sideFlat) out = noseHeading;
		else if (!noseFlat) out = sideHeading;
		else out = std::fabs(Wrap(noseHeading - previous)) <= std::fabs(Wrap(sideHeading - previous))
			? noseHeading : sideHeading;
		return true;
	}
}
