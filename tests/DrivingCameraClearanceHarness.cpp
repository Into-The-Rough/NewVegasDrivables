#include "../camera/DrivingCameraClearancePolicy.h"
#include <cstdio>
#include <limits>

using namespace Drivables::DrivingCameraClearancePolicy;
static int failures;
static void Check(bool pass, const char* message)
{
	std::printf("%s %s\n", pass ? "PASS" : "FAIL", message);
	if (!pass) ++failures;
}

int main()
{
	float radius = NearPlaneRadius(-1, 1, 0.5625f, -0.5625f, 5, false);
	Check(std::fabs(radius - std::sqrt(25 + 25 + 2.8125f * 2.8125f)) < 0.0001f,
		"perspective sphere encloses eye and all near-plane corners");
	Check(NearPlaneRadius(-2, 1, 1, -0.5f, 5, false) > radius,
		"asymmetric wider projection increases required clearance");
	Check(NearPlaneRadius(-1, 1, 1, -1, 10, false) > radius,
		"changed near distance grows clearance");
	Check(std::fabs(NearPlaneRadius(-4, 4, 3, -3, 12, true) - 13) < 0.0001f,
		"orthographic frustum uses plane dimensions without perspective scaling");
	Check(NearPlaneRadius(1, -1, 1, -1, 5, false) < 0
		&& NearPlaneRadius(-1, 1, 1, -1, 0, false) < 0
		&& NearPlaneRadius(-1, 1, std::numeric_limits<float>::quiet_NaN(), -1, 5, false) < 0,
		"invalid frusta cannot claim a volume proof");
	State state;
	Check(Advance(state, 1, 1, 0.02f, 300, 300, true, false) == 300,
		"clear mount preserves native distance");
	Check(Advance(state, 1, 2, 0.02f, 320, 320, true, false) == 320,
		"uncompressed camera preserves native outward recovery");
	Check(Advance(state, 1, 3, 0.02f, 320, 100, true, true) == 100,
		"obstruction retracts immediately");
	for (unsigned frame = 4; frame < 11; ++frame)
		Check(Advance(state, 1, frame, 0.02f, 320, 320, true, false) == 100,
			"short gaps between beams cannot extend the camera");
	Check(Advance(state, 1, 10, 0.02f, 320, 320, true, false) == 100,
		"repeated camera pass does not consume dwell time");
	Check(Advance(state, 1, 11, 0.02f, 320, 320, true, false) > 100
		&& state.distance <= 103.61f, "outward recovery after dwell is bounded");
	Check(Advance(state, 1, 11, 0.02f, 320, 80, true, true) == 80,
		"moving occluder can retract again within same frame");
	Advance(state, 1, 12, 0.1f, 320, 320, true, false);
	Advance(state, 1, 13, 0.1f, 320, 320, false, false);
	Check(state.clearTime == 0 && state.distance == 80,
		"incomplete query resets dwell and never extends");
	Check(Advance(state, 2, 14, 0.02f, 250, 250, true, false) == 250,
		"owner handoff cannot inherit compression");
	const unsigned rates[] = {30u, 60u, 75u, 144u};
	for (unsigned hz : rates) {
		State s;
		Advance(s, 1, 1, 1.0f / hz, 300, 100, true, true);
		unsigned frame = 2;
		while (s.distance == 100 && frame < hz) {
			Advance(s, 1, frame, 1.0f / hz, 300, 300, true, false);
			++frame;
		}
		float elapsed = float(frame - 2) / hz;
		Check(elapsed >= kClearDwell - 0.00001f && elapsed <= kClearDwell + 1.0f / hz,
			"dwell tracks elapsed simulation time across frame rates");
	}
	return failures ? 1 : 0;
}
