#include "../dynamics/RotorWash.h"
#include <cstdio>
#include <limits>

using namespace RotorWash;
static int failures = 0;
static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) ++failures;
}
static bool Near(float a, float b) { return std::fabs(a - b) < 0.0001f; }

int main()
{
	float z = 0;
	Check(Select(550, false, 0, false, 0, z) == kNone,
		"missing surfaces never become a zero-altitude dust patch");
	Check(Select(550, true, 0, false, 0, z) == kDust && z == 0,
		"a proven surface at world zero remains valid");
	Check(Select(700, true, 300, true, 100, z) == kDust && z == 300,
		"a roof above water receives dust");
	Check(Select(700, true, -100, true, 100, z) == kWater && z == 100,
		"water hides a submerged riverbed");
	Check(Select(700, false, 0, true, 100, z) == kWater,
		"a proven water plane supports spray over deep water");
	float leftZ, rightZ;
	Check(Select(700, true, 140, true, 100, leftZ) == kDust
		&& Select(700, true, 60, true, 100, rightZ) == kWater,
		"opposite rotors can straddle a shoreline");
	Check(Select(500, true, 600, true, 700, z) == kNone,
		"surfaces above a hub cannot receive downward wash");
	Check(Select(2000, true, 0, true, 100, z) == kNone,
		"high-altitude probes cannot produce low-altitude wash");
	float nan = std::numeric_limits<float>::quiet_NaN();
	Check(Select(nan, true, 0, true, 0, z) == kNone
		&& Select(500, true, nan, true, nan, z) == kNone,
		"invalid coordinates fail closed");
	Check(Strength(0, 500, 1) == 0 && Near(Strength(0.5f, 500, 1), 0.25f),
		"stopped rotors produce no wash; half shaft speed produces quarter strength");
	Check(Near(Strength(1, 500, 0.5f), 0.5f) && Strength(1, 500, -1) == 0,
		"tilted rotors lose downward wash and inverted rotors produce none");
	Check(Strength(1, 1400, 1) == 0 && Strength(1, -1, 1) == 0
		&& Strength(nan, 500, 1) == 0 && Strength(1, nan, 1) == 0,
		"out-of-range and non-finite strength inputs are silent");
	bool monotonic = true;
	float last = 1;
	for (int height = 0; height <= 1600; ++height) {
		float gain = Strength(1, (float)height, 1);
		monotonic &= gain <= last && gain >= 0 && gain <= 1;
		last = gain;
	}
	Check(monotonic, "climbing never makes surface wash stronger");
	float reference = 0;
	const int rates[] = { 30, 60, 120 };
	for (int fps : rates) {
		float gain = 0;
		for (int i = 0; i < fps; ++i) gain = Approach(gain, 1, 1.0f / fps);
		if (!reference) reference = gain;
		Check(Near(gain, reference), "spool envelope is independent of presentation frame rate");
		for (int i = 0; i < fps * 2; ++i) gain = Approach(gain, 0, 1.0f / fps);
		Check(gain == 0, "shutdown stops births completely instead of leaking a residual emitter");
	}
	return failures ? 1 : 0;
}
