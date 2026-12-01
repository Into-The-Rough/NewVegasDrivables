#include "PlaneFlightSim.h"
#include <limits>

static float amplitude = 0, wavelength = 12, slope = 0, crossSlope = 0;

static Sim::Surface Terrain(Vec point)
{
	float x = (std::max)(0.0f, point.x - 20);
	float phase = x * 2 * kPi / wavelength;
	float gradient = x > 0 ? slope + amplitude * 2 * kPi / wavelength * std::sin(phase) : 0;
	float across = crossSlope * Clamp(x / 20, 0, 1);
	Vec normal = {-gradient - (x > 0 && x < 20 ? crossSlope * point.y / 20 : 0), -across, 1};
	return {slope * x + across * point.y + amplitude * (1 - std::cos(phase)), Scale(normal, 1 / std::sqrt(Dot(normal, normal)))};
}

static void Run(const Aircraft& spec, std::uint32_t handling, float dt)
{
	Sim sim;
	sim.spec = &spec;
	sim.rate = spec.ManualRate();
	sim.handling = handling;
	sim.surface = Terrain;
	float clear = -1;
	for (int i = 0; i < int(50 / dt); ++i) {
		float pitch = handling == DrivingDynamics::kHandlingArcade ? 0 : (sim.s.airspeed > spec.rotate * .8f ? .3f : 0);
		sim.Step(dt, i * dt, pitch, 0, true);
		float height = sim.position.z - Terrain(sim.position).height;
		if (height > 15 && !sim.s.grounded) {
			clear = i * dt;
			break;
		}
	}
	std::printf("%06X mode %u %.0f Hz bump %.1f slope %.2f: clear %.2f s / %.1f m, speed %.1f\n",
		spec.profile, handling, 1 / dt, amplitude, slope, clear, sim.position.x, sim.s.airspeed);
	assert(clear > 0);
	assert(sim.position.x < (handling == DrivingDynamics::kHandlingArcade ? 450 : 850));
	assert(sim.u.z > .7f);
}

static void Gates()
{
	using namespace DrivingDynamics;
	constexpr float dt = 1.0f / 60;
	const auto& spec = PlaneSpec::kFighterJet;
	for (auto mode : {kHandlingBalanced, kHandlingArcade}) {
		auto tune = PlaneTakeoff::Resolve(mode);
		PlaneDynamics::State plane;
		plane.spool = plane.throttle = 1;
		Input in;
		in.powered = in.grounded = true;
		in.mass = spec.mass;
		in.velocity.x = spec.rotate;
		in.pitch = .25f;
		PlaneTakeoff::Ground ground;
		ground.contact = true;
		ground.surface.Add(0, 0, 1);
		PlaneTakeoff::State active;
		assert(PlaneTakeoff::Supported(active, tune, spec, plane, in, ground, dt));
		PlaneTakeoff::Advance(active, tune, spec, plane, in, ground, dt);
		assert(active.launching && active.blend > 0);
		for (int condition = 0; condition < 17; ++condition) {
			auto state = active;
			auto p = plane;
			auto i = in;
			auto g = ground;
			switch (condition) {
				case 0: i.powered = false; break;
				case 1: g.brake = 1; break;
				case 2: p.throttle = 0; break;
				case 3: i.pitch = -1; break;
				case 4: p.gear = 0; break;
				case 5: g.up = -1; break;
				case 6: i.crashed = true; break;
				case 7: i.ceiling = true; break;
				case 8: i.assisted = false; break;
				case 9: i.engine[0] = 0; break;
				case 10: i.wing[0] = 0; break;
				case 11: g.surface.wet = true; break;
				case 12:
					i.grounded = false;
					i.roll = 1;
					break;
				case 13:
					i.grounded = false;
					i.rate = true;
					i.pitch = 1;
					break;
				case 14: i.velocity.x = std::numeric_limits<float>::quiet_NaN(); break;
				case 15: i.engine[0] = std::numeric_limits<float>::quiet_NaN(); break;
				case 16: p.pushback = true; break;
			}
			PlaneTakeoff::Advance(state, tune, spec, p, i, g, dt);
			assert(!state.launching && state.blend == 0);
		}
		for (float speed : {-10.0f, 0.0f, spec.rotate * tune.rotation - 1}) {
			auto state = PlaneTakeoff::State{};
			auto i = in;
			i.velocity.x = speed;
			PlaneTakeoff::Supported(state, tune, spec, plane, i, ground, dt);
			PlaneTakeoff::Advance(state, tune, spec, plane, i, ground, dt);
			assert(!state.launching);
		}
		auto state = PlaneTakeoff::State{};
		in.pitch = 0;
		PlaneTakeoff::Supported(state, tune, spec, plane, in, ground, dt);
		PlaneTakeoff::Advance(state, tune, spec, plane, in, ground, dt);
		assert(state.launching == (mode == kHandlingArcade));
		state = active;
		ground.contact = false;
		in.velocity.x = 10;
		assert(PlaneTakeoff::Supported(state, tune, spec, plane, in, ground, dt));
		for (int n = 0; n < 60; ++n) PlaneTakeoff::Supported(state, tune, spec, plane, in, ground, dt);
		assert(!PlaneTakeoff::Supported(state, tune, spec, plane, in, ground, dt));
		state = active;
		in.velocity.x = spec.rotate;
		assert(!PlaneTakeoff::Supported(state, tune, spec, plane, in, ground, dt));
		for (int n = 0; n < 600; ++n) {
			PlaneTakeoff::Supported(state, tune, spec, plane, in, ground, dt);
			PlaneTakeoff::Advance(state, tune, spec, plane, in, ground, dt);
		}
		assert(!state.launching && state.blend == 0);
		state = active;
		PlaneTakeoff::Supported(state, PlaneTakeoff::Resolve(kHandlingSim), spec, plane, in, ground, dt);
		assert(state.contact == 0 && state.blend == 0 && !state.launching);
	}
	std::puts("PASS takeoff gates, pilot override, grace expiry and Sim switch");
}

static void Airborne()
{
	amplitude = slope = crossSlope = 0;
	for (const Aircraft* spec : PlaneSpec::kAll) {
		Sim baseline;
		baseline.spec = spec;
		baseline.rate = spec->ManualRate();
		baseline.position.z = 600;
		baseline.velocity.x = 70;
		baseline.s.grounded = false;
		baseline.s.spool = baseline.s.throttle = 1;
		for (auto mode : {DrivingDynamics::kHandlingBalanced, DrivingDynamics::kHandlingArcade}) {
			Sim expected = baseline, actual = baseline;
			actual.handling = mode;
			for (int i = 0; i < 600; ++i) {
				expected.Step(1.0f / 60, i / 60.0f, .1f, .5f, true);
				actual.Step(1.0f / 60, i / 60.0f, .1f, .5f, true);
				assert(actual.position.x == expected.position.x && actual.position.y == expected.position.y && actual.position.z == expected.position.z);
				assert(actual.omega.x == expected.omega.x && actual.omega.y == expected.omega.y && actual.omega.z == expected.omega.z);
				assert(actual.takeoffAssist.blend == 0);
			}
		}
	}
	std::puts("PASS existing airborne controls in all modes");
}

static void Survey()
{
	using namespace DrivingDynamics;
	using namespace PlaneNavigation;
	for (const Aircraft* spec : PlaneSpec::kAll) {
		float sim = TakeoffRun(*spec, 0, 0, spec->mass, 1);
		float balanced = TakeoffRun(*spec, 0, 0, spec->mass, 1, kHandlingBalanced);
		float arcade = TakeoffRun(*spec, 0, 0, spec->mass, 1, kHandlingArcade);
		assert(arcade > 0 && arcade < balanced && balanced < sim);
	}
	Section ground{{0, 1, .5f}, {.9f, .9f, .9f}, {true, true, true}};
	float previous[3] = {};
	assert(Surface(ground, previous, 10) == kRough);
	assert(Surface(ground, previous, 10, kHandlingBalanced) == kClear);
	ground.normal[0] = .7f;
	assert(Surface(ground, previous, 10, kHandlingBalanced) == kRough);
	assert(Surface(ground, previous, 10, kHandlingArcade) == kClear);
	for (auto mode : {kHandlingSim, kHandlingBalanced, kHandlingArcade}) {
		ground.obstruction = true;
		assert(Surface(ground, previous, 10, mode) == kBlocked);
		ground.obstruction = false;
		ground.complete = false;
		assert(Surface(ground, previous, 10, mode) == kUnknown);
		ground.complete = true;
		ground.wet = true;
		assert(Surface(ground, previous, 10, mode) == kRough);
		ground.wet = false;
	}
	std::puts("PASS preset guidance and obstruction checks");
}

int main()
{
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	Gates();
	Airborne();
	Survey();
	for (float dt : {1.0f / 30, 1.0f / 60, 1.0f / 120}) {
		for (const Aircraft* spec : PlaneSpec::kAll) {
			for (std::uint32_t mode : {DrivingDynamics::kHandlingBalanced, DrivingDynamics::kHandlingArcade}) {
				for (float bump : {0.0f, .25f, .6f}) {
					amplitude = bump;
					slope = 0;
					Run(*spec, mode, dt);
				}
				amplitude = .3f;
				slope = .12f;
				Run(*spec, mode, dt);
				crossSlope = .12f;
				Run(*spec, mode, dt);
				crossSlope = 0;
				if (mode == DrivingDynamics::kHandlingArcade) {
					amplitude = 1;
					slope = .2f;
					Run(*spec, mode, dt);
				}
			}
		}
	}
}
