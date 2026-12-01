#include "../audio/RotorcraftAudioState.h"

#include <cmath>
#include <cstdio>
#include <limits>

static int failures = 0;

static void Check(bool okay, const char* name)
{
	printf("%s %s\n", okay ? "PASS" : "FAIL", name);
	if (!okay) failures++;
}

static RotorcraftAudio::Input BaseInput()
{
	RotorcraftAudio::Input input;
	input.rpm = 1300.0f;
	input.idleRPM = 1300.0f;
	input.redlineRPM = 10500.0f;
	return input;
}

int main()
{
	auto input = BaseInput();
	auto idle = RotorcraftAudio::Mix(input);
	Check(idle.idleWeight == 1.0f && idle.cruiseWeight == 0
		&& idle.strainWeight == 0, "unloaded idle uses the hover bed");

	input.throttle = 1.0f;
	input.torqueNorm = 1.0f;
	auto loadedIdle = RotorcraftAudio::Mix(input);
	Check(loadedIdle.cruiseWeight == 1.0f && loadedIdle.idleWeight == 0,
		"loaded idle moves into the cruise bed");

	input.rpm = input.redlineRPM;
	auto loadedTop = RotorcraftAudio::Mix(input);
	Check(loadedTop.strainWeight == 1.0f && loadedTop.cruiseWeight == 0,
		"loaded redline uses the strain bed");

	input.rpm = (input.idleRPM + input.redlineRPM) * 0.5f;
	input.throttle = 0.5f;
	input.torqueNorm = 0.5f;
	auto middle = RotorcraftAudio::Mix(input);
	float sum = middle.idleWeight + middle.cruiseWeight + middle.strainWeight;
	Check(std::fabs(sum - 1.0f) < 0.0001f,
		"three-way blend preserves total weight");
	Check(middle.idleWeight > 0 && middle.cruiseWeight > 0
		&& middle.strainWeight > 0, "mid-flight blend keeps every layer available");

	input.rpm = std::numeric_limits<float>::infinity();
	input.idleRPM = std::numeric_limits<float>::quiet_NaN();
	input.redlineRPM = -std::numeric_limits<float>::infinity();
	input.throttle = std::numeric_limits<float>::quiet_NaN();
	input.torqueNorm = std::numeric_limits<float>::infinity();
	input.clutch = std::numeric_limits<float>::quiet_NaN();
	input.trimDb = std::numeric_limits<float>::quiet_NaN();
	auto invalid = RotorcraftAudio::Mix(input);
	Check(std::isfinite(invalid.idleDb) && std::isfinite(invalid.cruiseDb)
		&& std::isfinite(invalid.strainDb), "invalid input remains finite");

	input = BaseInput();
	auto shaftIdle = RotorcraftAudio::MixShaft(input);
	Check(shaftIdle.idleWeight == 1 && shaftIdle.cruiseWeight == 0
		&& shaftIdle.strainWeight == 0, "ground idle keeps the rotor body alone");
	input.rpm = input.redlineRPM;
	auto hover = RotorcraftAudio::MixShaft(input);
	Check(hover.idleWeight > 0.7f && hover.cruiseWeight > 0.3f
		&& hover.strainWeight > 0.2f, "stationary flight retains heavy rotors and supporting load");
	input.throttle = input.torqueNorm = 1;
	auto manoeuvre = RotorcraftAudio::MixShaft(input);
	Check(manoeuvre.idleWeight > 0.5f && manoeuvre.cruiseWeight > 0.3f
		&& manoeuvre.strainWeight > hover.strainWeight,
		"manoeuvres add strain while retaining the continuous bed");
	bool bounded = true, constantPower = true, continuous = true;
	for (int speed = 0; speed <= 100; speed++) {
		input.rpm = input.idleRPM + (input.redlineRPM - input.idleRPM) * speed / 100.0f;
		RotorcraftAudio::Output previous;
		for (int load = 0; load <= 100; load++) {
			input.throttle = input.torqueNorm = load / 100.0f;
			auto current = RotorcraftAudio::MixShaft(input);
			float weights[] = { current.idleWeight, current.cruiseWeight, current.strainWeight };
			float power = 0;
			for (float w : weights) {
				bounded = bounded && std::isfinite(w) && w >= 0 && w <= 1;
				power += w * w;
			}
			constantPower = constantPower && std::fabs(power - 1) < 0.00001f;
			if (load) continuous = continuous
				&& std::fabs(current.idleWeight - previous.idleWeight) < 0.01f
				&& std::fabs(current.cruiseWeight - previous.cruiseWeight) < 0.01f
				&& std::fabs(current.strainWeight - previous.strainWeight) < 0.01f;
			previous = current;
		}
	}
	Check(bounded, "shaft envelope sweep stays finite and within native gain range");
	Check(constantPower, "shaft envelope sweep has no crossfade power hole or gain surge");
	Check(continuous, "shaft load sweep has no layer switching discontinuity");
	input.rpm = input.throttle = input.torqueNorm = std::numeric_limits<float>::quiet_NaN();
	auto invalidShaft = RotorcraftAudio::MixShaft(input);
	Check(std::isfinite(invalidShaft.idleDb) && std::isfinite(invalidShaft.cruiseDb)
		&& std::isfinite(invalidShaft.strainDb), "invalid shaft input remains finite");

	printf("%s\n", failures ? "HARNESS FAIL" : "HARNESS PASS");
	return failures ? 1 : 0;
}
