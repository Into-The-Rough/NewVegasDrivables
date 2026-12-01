#include "../dynamics/MissilePrediction.h"
#include <cstdio>
#include <limits>

using namespace MissilePrediction;
static int failures = 0;
static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	failures += !ok;
}

struct FlightResult { float nearest = 1.0e9f, loft = 0, hitTime = 0, estimateError = 0; bool terminal = false; };
static FlightResult Fly(float dt, Vector launch, Vector target, Vector velocity, float speed, bool loft,
	bool delayedGuidance = false)
{
	State state;
	Begin(state, launch, target, speed);
	if (!loft) state.phase = Phase::Direct;
	Vector position = launch, direction = Sub(target, launch);
	MissileSteering::Normalize(direction);
	FlightResult result;
	float firstEstimate = 0;
	Vector endpoint = target;
	for (int frame = 0; frame < int(4 / dt); ++frame) {
		target = { endpoint.x + velocity.x * frame * dt, endpoint.y + velocity.y * frame * dt,
			endpoint.z + velocity.z * frame * dt };
		Sample(state, target, dt);
		Solution solution;
		if (!Solve(state, position, target, speed, solution)) break;
		if (!frame) firstEstimate = solution.seconds;
		if (frame || !delayedGuidance)
			MissileSteering::Turn(direction, Sub(solution.aim, position), kTurnRate * dt, direction);
		Vector step{ direction.x * speed * dt, direction.y * speed * dt, direction.z * speed * dt };
		Vector relativeStep{ step.x - velocity.x * dt, step.y - velocity.y * dt, step.z - velocity.z * dt };
		Vector offset = Sub(target, position);
		float t = std::clamp(Dot(offset, relativeStep) / Dot(relativeStep, relativeStep), 0.0f, 1.0f);
		float closest = Length(Sub(offset, { relativeStep.x * t, relativeStep.y * t, relativeStep.z * t }));
		result.nearest = (std::min)(result.nearest, closest);
		float fraction = closest < 35 ? t : 1;
		Vector sample{ position.x + step.x * fraction, position.y + step.y * fraction,
			position.z + step.z * fraction };
		float progress = std::clamp((sample.y - launch.y)
			/ (target.y + velocity.y * dt * fraction - launch.y), 0.0f, 1.0f);
		float lineZ = launch.z + (target.z + velocity.z * dt * fraction - launch.z) * progress;
		result.loft = (std::max)(result.loft, sample.z - lineZ);
		position = { position.x + step.x, position.y + step.y, position.z + step.z };
		result.terminal |= state.phase == Phase::Terminal;
		if (closest < 35) {
			result.hitTime = (frame + t) * dt;
			result.estimateError = std::fabs(firstEstimate - result.hitTime);
			break;
		}
	}
	return result;
}

int main()
{
	float seconds = 0;
	Check(Intercept({ 0, 10000, 0 }, {}, 20000, seconds) && std::fabs(seconds - 0.5f) < .0001f,
		"stationary intercept time uses world units per second");
	Check(Intercept({ 0, 10000, 0 }, { 2000, 0, 0 }, 20000, seconds)
		&& std::fabs(Length({ 2000 * seconds, 10000, 0 }) - 20000 * seconds) < .01f,
		"crossing target is led to the physical intercept");
	Check(Intercept({ 0, 10000, 0 }, { 0, -20000, 0 }, 20000, seconds) && std::fabs(seconds - .25f) < .0001f,
		"equal-speed approaching intercept handles degenerate quadratic");
	Check(!Intercept({ 0, 10000, 0 }, { 0, 21000, 0 }, 20000, seconds),
		"faster escaping target has no promised intercept");
	Check(!Intercept({ 0, 1000000, 0 }, {}, 20000, seconds), "unbounded prediction horizon is rejected");
	Check(!Intercept({ 0, 10000, 0 }, {}, 0, seconds), "stopped missile has no time estimate");
	Check(!Intercept({ 0, 10000, 0 }, { std::numeric_limits<float>::quiet_NaN(), 0, 0 }, 20000, seconds),
		"nonfinite target motion is rejected");
	Check(Intercept({ 0, 10000, 0 }, { 0, -19999.99f, 0 }, 20000, seconds)
		&& std::fabs(seconds - .25f) < .0001f, "near-equal closing speeds retain numerical precision");
	State state;
	Begin(state, {}, { 0, 18000, 0 }, 20650);
	Check(state.phase == Phase::Loft && state.loftHeight > 500, "distant shot selects a visible loft");
	Begin(state, {}, { 0, 4000, 0 }, 20650);
	Check(state.phase == Phase::Direct, "close targets retain direct interception");
	Begin(state, {}, { 0, 5000, 0 }, 20650);
	Check(state.phase == Phase::Loft && state.loftHeight >= 80,
		"loft starts within existing thermal acquisition range at native missile speed");
	Begin(state, {}, { 0, 1000, 10000 }, 20650);
	Check(state.phase == Phase::Direct, "near-vertical targets do not receive a horizontal loft");
	Begin(state, {}, { 0, 18000, 0 }, 20650);
	Check(Sample(state, { 40, 18000, 0 }, .1f) && std::fabs(state.velocity.x - 400) < .001f,
		"first target sample learns real motion without launch-history bias");
	Check(!Sample(state, { 4040, 18000, 0 }, .016f), "target teleport stops prediction");
	Check(!Sample(state, { 40, 18000, 0 }, 0), "zero sample duration cannot divide target motion");
	Check(!Sample(state, { std::numeric_limits<float>::infinity(), 18000, 0 }, .016f),
		"invalid aim point cannot poison retained motion");
	Check(Sample(state, { 80, 18000, 0 }, .5f) && !state.sampledVelocity
		&& Length(state.velocity) == 0 && state.phase == Phase::Terminal, "long frame reseeds motion and retires the loft");
	Solution solution;
	Check(Solve(state, { 0, 17000, 0 }, { 80, 18000, 0 }, 20650, solution)
		&& state.phase == Phase::Terminal && solution.aim.z == 0, "terminal approach never climbs back into loft");
	for (float dt : { 1.f / 30, 1.f / 60, 1.f / 144 }) {
		for (float distance : { 5000.0f, 6000.0f, 7000.0f }) {
			for (float elevation : { -3000.0f, 0.0f, 3000.0f }) {
				FlightResult arc = Fly(dt, {}, { 0, distance, elevation }, { 400, 150, 0 }, 20650, true, true);
				std::printf("acquisition-range loft dt %.4f range %.0f elevation %.0f miss %.1f peak %.1f time %.3f\n",
					dt, distance, elevation, arc.nearest, arc.loft, arc.hitTime);
				Check(arc.nearest < 35 && arc.loft > 40 && arc.terminal,
					"current-range lock lofts meaningfully and intercepts after a delayed first guidance frame");
			}
		}
		for (float distance : { 12000.0f, 14000.0f }) {
			FlightResult arc = Fly(dt, {}, { 0, distance, 0 }, { 400, 150, 0 }, 20650, true, true);
			std::printf("extended-range loft dt %.4f range %.0f miss %.1f peak %.1f time %.3f\n",
				dt, distance, arc.nearest, arc.loft, arc.hitTime);
			Check(arc.nearest < 35 && arc.loft > 350 && arc.terminal,
				"extended loaded-actor lock range supports a larger visible loft without changing native speed");
		}
		for (Vector velocity : { Vector{}, Vector{ 600, 0, 0 }, Vector{ -900, 350, 0 } }) {
			FlightResult direct = Fly(dt, { 0, 0, 3000 }, { 0, 4000, 0 }, velocity, 20650, false);
			std::printf("direct dt %.4f vx %.0f miss %.1f impact %.3f estimate-error %.3f\n",
				dt, velocity.x, direct.nearest, direct.hitTime, direct.estimateError);
			Check(direct.nearest < 35, "short moving/stationary target remains hittable at all frame rates");
			FlightResult arc = Fly(dt, { 0, 0, 3000 }, { 0, 18000, 0 }, velocity, 20650, true);
			std::printf("loft dt %.4f vx %.0f miss %.1f impact %.3f loft %.1f estimate-error %.3f\n",
				dt, velocity.x, arc.nearest, arc.hitTime, arc.loft, arc.estimateError);
			Check(arc.nearest < 35 && arc.loft > 250 && arc.terminal, "loft produces clearance and descends onto the moving lock");
			Check(arc.estimateError < .20f, "advisory time stays near ideal-solver impact time");
		}
		for (Vector target : { Vector{ 0, 9500, 0 }, Vector{ 0, 30000, 0 }, Vector{ 0, 18000, 8000 },
			Vector{ 0, 18000, -8000 } }) {
			FlightResult arc = Fly(dt, {}, target, { 400, 150, 0 }, 20650, true);
			Check(arc.nearest < 35 && arc.terminal, "loft remains hittable at medium and long range, uphill and downhill");
		}
	}
	return failures ? 1 : 0;
}
