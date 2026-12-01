#pragma once

#include <cmath>

//the skateboard pack's clips throw the upper body about more than the rest of the mod's riders move. a bone is drawn part
//of the way back to how the riding stance holds it against the rider's own frame, the legs keep the clip
namespace DeckCalm {
	//radians under which a bone is where the stance holds it, and over which the turn back has no one way to go
	constexpr float kNear = 0.002f, kFar = 3.05f;

	//rotations are row major and carry a bone's own axes to the frame they are given in. the turn that carries `from`
	//to `to`, as a unit axis and radians in that frame. false when there is nothing to turn or no one way to turn it
	inline bool Turn(const float from[9], const float to[9], float axis[3], float& radians)
	{
		float d[9];
		for (int r = 0; r < 3; r++)
			for (int c = 0; c < 3; c++) {
				d[r * 3 + c] = 0;
				for (int k = 0; k < 3; k++) d[r * 3 + c] += to[r * 3 + k] * from[c * 3 + k];
				if (!std::isfinite(d[r * 3 + c])) return false;
			}
		float cosine = (d[0] + d[4] + d[8] - 1.0f) * 0.5f;
		if (cosine > 1.0f) cosine = 1.0f;
		else if (cosine < -1.0f) cosine = -1.0f;
		radians = std::acos(cosine);
		if (radians < kNear || radians > kFar) return false;
		float x = d[7] - d[5], y = d[2] - d[6], z = d[3] - d[1];
		float length = std::sqrt(x * x + y * y + z * z);
		if (!(length > 1e-6f)) return false;
		axis[0] = x / length;
		axis[1] = y / length;
		axis[2] = z / length;
		return true;
	}

	//a bone's rotation in the rider's frame from both in the world
	inline void Within(const float frame[9], const float world[9], float out[9])
	{
		for (int r = 0; r < 3; r++)
			for (int c = 0; c < 3; c++) {
				out[r * 3 + c] = 0;
				for (int k = 0; k < 3; k++) out[r * 3 + c] += frame[k * 3 + r] * world[k * 3 + c];
			}
	}

	//and back out to the world
	inline void Out(const float frame[9], const float within[9], float out[9])
	{
		for (int r = 0; r < 3; r++)
			for (int c = 0; c < 3; c++) {
				out[r * 3 + c] = 0;
				for (int k = 0; k < 3; k++) out[r * 3 + c] += frame[r * 3 + k] * within[k * 3 + c];
			}
	}
}
