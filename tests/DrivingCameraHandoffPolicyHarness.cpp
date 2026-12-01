#include "../camera/DrivingCameraHandoffPolicy.h"

#include <cstdio>
#include <functional>

using namespace Drivables::DrivingCameraHandoffPolicy;

static int failures = 0;

static void Check(bool pass, const char* name)
{
	std::printf("%s %s\n", pass ? "PASS" : "FAIL", name);
	if (!pass) failures++;
}

static float Length(Point p) { return std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z); }

struct Ride {
	float speed = 0, turn = 0;
	Point start{0, 0, 0}, vats{-430, 545, 90}, chase{0, -260, 80};

	Point Rider(float t) const { return start + Point{speed * t, 0, 0}; }

	Point Target(float t) const
	{
		float yaw = turn * t, c = std::cos(yaw), s = std::sin(yaw);
		return Rider(t) + Point{chase.x * c - chase.y * s, chase.x * s + chase.y * c, chase.z};
	}
};

struct Result {
	bool refused = false, firstCut = false, ended = false, bounded = true, back = false;
	float refusedAt = -1, arrivedAt = -1, wrongSide = 0, worstStep = 0, worstBound = 0, doneAt = -1;
};

//the wall is the plane x = wall, the query refuses any route that crosses it
static Result Run(const Ride& ride, float hz, const std::function<bool(unsigned, Point, Point)>& clear, float wall = 1e9f)
{
	float dt = 1 / hz;
	State state;
	Point source = ride.Rider(0) + ride.vats, output = source, rider = ride.Rider(0), target = ride.Target(0);
	float span = Length(source - target);
	Result result;
	unsigned frame = 0;
	for (float t = dt; t < 2.0f && !Done(state); t += dt, ++frame) {
		Point nextRider = ride.Rider(t), nextTarget = ride.Target(t), movement = nextRider - rider;
		source = source + movement;
		bool wasRefused = state.refused;
		Point next = Advance(state, dt, source, output, output + movement, nextTarget,
			[&](Point from, Point to) { return clear(frame, from, to); });
		span = std::fmax(span, Length(source - nextTarget));
		//rider-frame step against the chase placement's own rider-frame motion
		float step = Length(next - output - movement);
		float targetStep = Length(nextTarget - target - movement);
		float bound = 6 * span * dt + targetStep + 0.01f;
		if (frame == 0 && state.refused) result.firstCut = Length(next - nextTarget) < 0.001f;
		else {
			result.bounded &= step <= bound;
			if (step - targetStep > result.worstStep) {
				result.worstStep = step - targetStep;
				result.worstBound = bound - targetStep - 0.01f;
			}
		}
		if (state.refused && !wasRefused) result.refusedAt = t;
		result.back |= wasRefused && !state.refused;
		if (state.refused && result.arrivedAt < 0 && Length(next - nextTarget) < 0.001f) result.arrivedAt = t;
		if ((next.x < wall) != (nextTarget.x < wall)) result.wrongSide += dt;
		output = next;
		rider = nextRider;
		target = nextTarget;
		if (Done(state)) result.doneAt = t;
	}
	result.refused = state.refused;
	result.ended = Done(state) && Length(output - target) < 0.001f && Rotation(state) == 1;
	return result;
}

int main()
{
	Ride still, moving;
	moving.speed = 600;
	moving.turn = 1.5f;
	auto always = [](unsigned, Point, Point) {
		return true;
	};
	for (float hz : {30.0f, 60.0f, 144.0f}) {
		char name[160];
		float dt = 1 / hz;
		for (const Ride* ride : {&still, &moving}) {
			const char* kind = ride == &still ? "still" : "moving";
			Result clear = Run(*ride, hz, always);
			std::snprintf(name, sizeof name, "%s %.0f Hz: a clear route blends onto the chase placement inside the step bound", kind, hz);
			Check(!clear.refused && clear.ended && clear.bounded && clear.doneAt <= kDuration + dt, name);
			for (unsigned from : {1u, (unsigned)(0.3f * hz), (unsigned)(0.55f * hz)}) {
				Result blocked = Run(*ride, hz, [from](unsigned frame, Point, Point) { return frame < from; });
				std::snprintf(name, sizeof name,
					"%s %.0f Hz: refused from frame %u converges inside %.2f s, worst step %.1f against %.1f", kind, hz, from,
					kConverge, blocked.worstStep, blocked.worstBound);
				Check(blocked.refused && !blocked.firstCut && blocked.ended && blocked.bounded
						&& blocked.arrivedAt - blocked.refusedAt <= kConverge + 0.0001f,
					name);
			}
			Result again = Run(*ride, hz, [](unsigned frame, Point, Point) { return frame < 3 || frame > 5; });
			std::snprintf(name, sizeof name, "%s %.0f Hz: a route clear again after a refusal keeps converging", kind, hz);
			Check(again.refused && !again.back && again.ended && again.bounded
					&& again.arrivedAt - again.refusedAt <= kConverge + 0.0001f,
				name);
			Result stale = Run(*ride, hz, [](unsigned frame, Point, Point) { return frame < 4 || frame % 2; });
			std::snprintf(name, sizeof name, "%s %.0f Hz: a stale or flickering query is a refusal, never a snap", kind, hz);
			Check(stale.refused && stale.ended && stale.bounded, name);
			Result start = Run(*ride, hz, [](unsigned, Point, Point) { return false; });
			std::snprintf(name, sizeof name, "%s %.0f Hz: a refused start route takes the chase placement before any blended frame", kind, hz);
			Check(start.firstCut && start.ended && start.bounded, name);
		}
		//the chase placement swings behind a wall the start route does not cross
		Ride wallRide = still;
		wallRide.turn = 1.5f;
		wallRide.vats = {-300, 300, 40};
		const float wall = 100;
		auto crossing = [wall](unsigned, Point a, Point b) {
			return (a.x < wall) == (b.x < wall);
		};
		Result walled = Run(wallRide, hz, crossing, wall);
		std::snprintf(name, sizeof name, "%.0f Hz: a wall met mid-blend leaves the view on the far side %.3f s, at most %.2f s", hz,
			walled.wrongSide, kConverge);
		Check(walled.refused && !walled.firstCut && walled.ended && walled.bounded && walled.wrongSide <= kConverge + 0.0001f,
			name);
	}
	//a wall on x = 0 from y -50 to 50. the chase placement jumps mid-blend to where the way to it from the last output
	//is clear and the blend's own next step is not
	for (float hz : {30.0f, 60.0f, 144.0f}) {
		auto open = [](Point a, Point b) {
			if ((a.x < 0) == (b.x < 0)) return true;
			float y = a.y + (b.y - a.y) * (-a.x / (b.x - a.x));
			return y < -50 || y > 50;
		};
		float dt = 1 / hz;
		State state;
		Point source{-100, 100, 0}, last = source, target{500, 100, 0};
		bool crossed = false, direct = false;
		float refusedAt = -1;
		for (float t = dt; t < 2.0f && !Done(state); t += dt) {
			if (t > 0.3f && target.x == 500) {
				target = {50, -100, 0};
				direct = open(last, target);
			}
			Point next = Advance(state, dt, source, last, last, target, open);
			crossed |= !open(last, next);
			if (state.refused && refusedAt < 0) refusedAt = t;
			last = next;
		}
		char name[160];
		std::snprintf(name, sizeof name, "%.0f Hz: a blend step across a wall is refused though the way to the chase placement is clear", hz);
		Check(direct && !crossed && refusedAt > 0.3f && refusedAt <= 0.3f + 2 * dt && Done(state) && Length(last - target) < 0.001f, name);
	}
	{
		//the wall stands between the start and the chase placement, the first step alone would not reach it
		auto open = [](Point a, Point b) {
			return (a.x < 0) == (b.x < 0);
		};
		State state;
		Point source{-100, 0, 0}, target{300, 0, 0};
		Point next = Advance(state, 1 / 60.0f, source, source, source, target, open);
		Check(state.refused && Length(next - target) < 0.001f, "a way blocked from the start is refused on the first frame and takes the chase placement");
	}
	//the recorded vats return, 817 units from the chase placement, refused on the second handoff frame
	for (float hz : {30.0f, 144.0f}) {
		Ride recorded;
		recorded.vats = {-444.8f, 678.1f, -101.2f};
		recorded.chase = {0, 0, 0};
		Result result = Run(recorded, hz, [](unsigned frame, Point, Point) { return frame < 1; });
		char name[160];
		std::snprintf(name, sizeof name, "recorded 806-unit snap at %.0f Hz becomes at most %.1f units a frame", hz, result.worstStep);
		Check(result.refused && result.ended && result.bounded && result.worstStep < 806 * 0.25f, name);
	}
	for (float slope : {0.0f, 0.13f, 1.0f, 1.5f, 2.2f, kMaximumSlope}) {
		bool monotonic = Converge(0, slope) == 0 && std::fabs(Converge(1, slope) - 1) < 1e-6f;
		float previous = 0, steepest = 0;
		for (int i = 1; i <= 1000; i++) {
			float share = Converge(i / 1000.0f, slope);
			monotonic &= share >= previous - 1e-6f && share <= 1 + 1e-6f;
			steepest = std::fmax(steepest, (share - previous) * 1000);
			previous = share;
		}
		char name[96];
		std::snprintf(name, sizeof name, "converge ease at entry slope %.2f is monotonic, steepest %.2f", slope, steepest);
		Check(monotonic && steepest <= std::fmax(1.5f, slope) + 0.01f, name);
	}
	bool slopes = ClosingSlope(0) == 0 && ClosingSlope(kDuration) == kMaximumSlope;
	for (int i = 0; i <= 100; i++) slopes &= ClosingSlope(kDuration * i / 100) <= kMaximumSlope;
	Check(slopes, "the converge entry slope matches the blend's closing rate, capped at the monotonic limit");
	return failures ? 1 : 0;
}
