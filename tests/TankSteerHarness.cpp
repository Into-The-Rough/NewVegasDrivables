//full lock held at a steady speed on flat ground through the real solver for every tracked
//profile, built from the shipped ini by the production profile loader. a track's side load
//sits at its centre, so the hull reaches its commanded yaw rate forwards and backwards alike
#include "../dynamics/DynamicsCore.h"
#include "../drivables/ConfigKeys.h"
#include "../drivables/ProfileConfig.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

using namespace DrivingDynamics;

void Log(const char*, ...) {}

static int failures = 0;

static void Expect(bool ok, const std::string& section, const char* what, float value)
{
	if (ok) return;
	failures++;
	std::printf("FAIL %s: %s (%.3f)\n", section.c_str(), what, value);
}

static std::string Trim(const std::string& text)
{
	std::size_t first = text.find_first_not_of(" \t\r\n");
	if (first == std::string::npos) return {};
	return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

struct Section {
	std::string name;
	std::vector<std::pair<std::string, std::string>> keys;
};

static std::vector<Section> TrackedProfiles()
{
	std::ifstream stream("config/NewVegasDrivables.ini");
	std::vector<Section> sections;
	std::string line;
	while (std::getline(stream, line)) {
		line = Trim(line);
		if (line.empty() || line[0] == ';' || line[0] == '#') continue;
		if (line.front() == '[' && line.back() == ']') {
			sections.push_back({line.substr(1, line.size() - 2), {}});
			continue;
		}
		std::size_t equals = line.find('=');
		if (sections.empty() || equals == std::string::npos) continue;
		sections.back().keys.push_back({Trim(line.substr(0, equals)), Trim(line.substr(equals + 1))});
	}
	std::vector<Section> tracked;
	for (const Section& section : sections)
		for (const auto& kv : section.keys)
			if (kv.first == "bTracked" && kv.second == "1") tracked.push_back(section);
	return tracked;
}

static Parameters Load(const Section& section, Drivables::Config& c)
{
	for (const auto& kv : section.keys) Drivables::ApplyKey(c, kv.first, kv.second, true);
	c = Drivables::FinishLoadedProfile(section.name.c_str(), c);
	return Drivables::BuildDynamicsParameters(c);
}

static FrameInput Ground(const Drivables::Config& c)
{
	FrameInput input;
	input.dt = 1.0f / 60.0f;
	input.integrate = input.drivetrain = input.engineOn = true;
	input.driveDirection = 1.0f;
	for (int w = 0; w < kPatchCount; w++) {
		input.hit[w] = input.supported[w] = true;
		input.support[w] = 1.0f;
		input.surfaceFriction[w] = c.gripSoft;
	}
	return input;
}

static void Step(State& state, const Parameters& p, FrameInput& input)
{
	input.loadTargetLong = state.contactAccelerationLong;
	input.loadTargetLat = state.contactAccelerationLat;
	input.positivePowerAllowed = input.throttle > 0;
	StepFrame(state, p, input);
	Expect(state.nanCount == 0 && state.negativeLoadCount == 0, "solver", "nan or negative load", 0);
}

struct Budget {
	float speed = 0, target = 0, yaw = 0, servo = 0, longMoment = 0, latMoment = 0, frontLat = 0, rearLat = 0;
	int samples = 0;

	void Add(const State& state)
	{
		samples++;
		speed += state.forward;
		target += state.differentialTargetYaw;
		yaw += state.yawRate;
		servo += state.differentialYawMoment;
		for (int w = 0; w < kPatchCount; w++) {
			const ContactPatch& patch = state.patch[w];
			float cs = std::cos(patch.steer), sn = std::sin(patch.steer);
			longMoment += patch.x * patch.forceLong * sn - patch.y * patch.forceLong * cs;
			(w < 2 ? frontLat : rearLat) += patch.forceLat;
		}
		latMoment += state.yawMoment - state.differentialYawMoment;
	}

	void Finish()
	{
		float k = samples ? 1.0f / samples : 0;
		speed *= k;
		target *= k;
		yaw *= k;
		servo *= k;
		longMoment *= k;
		latMoment *= k;
		frontLat *= k;
		rearLat *= k;
		latMoment -= longMoment;
	}
};

//cruise to the speed on a proportional throttle, then hold full lock and keep the speed
static Budget Corner(const Parameters& p, const Drivables::Config& c, float speed)
{
	State state;
	Reset(state, p);
	FrameInput input = Ground(c);
	float direction = speed < 0 ? -1.0f : 1.0f, magnitude = std::fabs(speed);
	input.driveDirection = direction;
	for (int f = 0; f < 60 * 40 && state.forward * direction < magnitude; f++) {
		input.throttle = 1;
		Step(state, p, input);
	}
	Budget budget;
	for (int f = 0; f < 60 * 10; f++) {
		float error = magnitude - state.forward * direction;
		input.throttle = Clamp(error * 2.0f + 0.3f, 0, 1);
		input.brake = error < -0.3f ? Clamp(-error * 0.5f, 0, 1) : 0;
		input.differentialSteering = 1.0f;
		Step(state, p, input);
		if (f >= 60 * 7) budget.Add(state);
	}
	budget.Finish();
	return budget;
}

static float Pivot(const Parameters& p, const Drivables::Config& c)
{
	State state;
	Reset(state, p);
	FrameInput input = Ground(c);
	input.driveDirection = 0;
	float yaw = 0;
	int samples = 0;
	for (int f = 0; f < 60 * 5; f++) {
		input.differentialSteering = 1.0f;
		Step(state, p, input);
		if (f >= 60 * 3) {
			yaw += state.yawRate;
			samples++;
		}
	}
	return samples ? yaw / samples : 0;
}

int main()
{
	std::vector<Section> tracked = TrackedProfiles();
	Expect(tracked.size() >= 2, "ini", "tracked profiles found", (float)tracked.size());
	for (const Section& section : tracked) {
		Drivables::Config c;
		Parameters p = Load(section, c);
		Expect(p.tracked && p.differentialSteering, section.name, "tracked differential parameters", 0);
		float top = c.topSpeed / 70.0f, reverse = c.reverseMax / 70.0f;
		std::printf("%s track centre %+.3f m, inertia %.0f\n", section.name.c_str(),
			(p.frontDistance - p.rearDistance) * 0.5f, YawInertia(p));
		std::printf("  speed  cmd deg/s  yaw deg/s  share  servo Nm  long Nm  lat Nm  frontFy  rearFy\n");
		float last = 0;
		for (float wanted : {1.0f, 3.0f, 6.0f, 9.0f, -2.5f}) {
			float speed = wanted > 0 ? std::fmin(wanted, top * 0.9f) : -std::fmin(-wanted, reverse * 0.9f);
			if (speed > 0 && speed < last + 0.5f) continue;
			last = speed;
			Budget b = Corner(p, c, speed);
			float share = b.target > 0 ? b.yaw / b.target : 0;
			std::printf("  %5.2f  %9.1f  %9.1f  %5.2f  %8.0f  %7.0f  %6.0f  %7.0f  %6.0f\n", b.speed,
				b.target * 57.2958f, b.yaw * 57.2958f, share, b.servo, b.longMoment, b.latMoment, b.frontLat,
				b.rearLat);
			Expect(share > 0.8f && share < 1.2f, section.name, "steady full-lock yaw share of command", share);
			//the turn's side force has the track centre's offset from the hull centre as its only arm
			float arm = std::fabs(p.frontDistance - p.rearDistance) * 0.5f + 0.05f;
			Expect(std::fabs(b.latMoment) <= arm * std::fabs(b.frontLat + b.rearLat) * 1.2f + 2000.0f,
				section.name, "side force moment beyond the track centre arm", b.latMoment);
		}
		float pivot = Pivot(p, c) / p.differentialYawRateLow;
		std::printf("  stationary pivot %.2f of the low rate\n", pivot);
		Expect(pivot > 0.95f && pivot < 1.05f, section.name, "stationary pivot share of the low rate", pivot);
	}
	if (failures) {
		std::printf("tank steer: %d checks failed\n", failures);
		return 1;
	}
	std::printf("tank steer: every tracked profile holds 80-120%% of its commanded yaw at full lock, forwards and back, and pivots at its low rate\n");
	return 0;
}
