#include "camera/LookRecentrePolicy.h"
#include "drivables/HorseLook.h"

#include <cmath>
#include <cstdio>
#include <vector>

using namespace LookRecentrePolicy;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

struct Sample {
	float yaw, pitch;
};

struct Run {
	std::vector<Sample> samples;
	float peakRate = 0, firstStep = -1, startTime = -1, endTime = -1, oneDegree = -1;
	bool overshoot = false;
};

//samples every 1/12 s, a whole number of frames at 24, 60 and 144 fps
static Run Simulate(float fps, float yaw, float pitch, float seconds, float speed,
	const Tuning& t = Tuning())
{
	Run run;
	State s;
	s.holdOpen = true;
	int frames = (int)std::lround(seconds * fps);
	int every = (int)std::lround(fps / 12.0f);
	float dt = 1.0f / fps;
	float yaw0 = yaw;
	run.samples.push_back({yaw, pitch});
	for (int i = 1; i <= frames; ++i) {
		float before = std::sqrt(yaw * yaw + pitch * pitch);
		Event e = Advance(s, t, Input::None, true, speed, dt, yaw, pitch);
		float after = std::sqrt(yaw * yaw + pitch * pitch);
		float rate = (before - after) / dt;
		if (rate > run.peakRate) run.peakRate = rate;
		if (e == Event::Started) run.startTime = i * dt;
		if (run.firstStep < 0 && before != after) run.firstStep = before - after;
		if (run.oneDegree < 0 && run.startTime >= 0 && after <= kDegrees) run.oneDegree = i * dt;
		if (e == Event::Settled) run.endTime = i * dt;
		if (yaw * yaw0 < 0) run.overshoot = true;
		if (i % every == 0) run.samples.push_back({yaw, pitch});
	}
	return run;
}

static float MaxDifference(const Run& a, const Run& b)
{
	float worst = 0;
	for (size_t i = 0; i < a.samples.size() && i < b.samples.size(); ++i) {
		float d = std::fabs(a.samples[i].yaw - b.samples[i].yaw) + std::fabs(a.samples[i].pitch - b.samples[i].pitch);
		if (d > worst) worst = d;
	}
	return a.samples.size() == b.samples.size() ? worst : 1e9f;
}

int main()
{
	const float deg = kDegrees;
	Tuning t;
	float full = t.speedFull * 2;

	{
		Run a = Simulate(60, 180 * deg, 0, 12, full), b = Simulate(144, 180 * deg, 0, 12, full);
		float d = MaxDifference(a, b);
		std::printf("  180 deg return: 60 fps vs 144 fps worst %.6f deg, end %.3f s / %.3f s\n", d / deg, a.endTime, b.endTime);
		Check(d < 0.01f * deg, "capped 180 degree return matches at 60 and 144 fps");
	}
	{
		Run a = Simulate(60, 30 * deg, -10 * deg, 8, full), b = Simulate(144, 30 * deg, -10 * deg, 8, full);
		float d = MaxDifference(a, b);
		std::printf("  30 deg return: 60 fps vs 144 fps worst %.6f deg\n", d / deg);
		Check(d < 0.01f * deg, "uncapped return matches at 60 and 144 fps");
	}
	{
		float half = 0.5f * (t.speedMin + t.speedFull);
		Run a = Simulate(60, 120 * deg, 0, 10, half), b = Simulate(144, 120 * deg, 0, 10, half);
		Run c = Simulate(24, 120 * deg, 0, 10, half);
		float d = (std::max)(MaxDifference(a, b), MaxDifference(a, c));
		std::printf("  half-speed return: 24/60/144 fps worst %.6f deg\n", d / deg);
		Check(d < 0.01f * deg, "speed-scaled return matches at 24, 60 and 144 fps");
	}

	{
		Run r = Simulate(144, 90 * deg, 0, 12, full);
		size_t holdSample = (size_t)std::floor((t.delay - 0.05f) * 12);
		bool held = true;
		for (size_t i = 0; i <= holdSample; ++i)
			if (r.samples[i].yaw != 90 * deg) held = false;
		Check(held, "offset is held untouched for the whole delay");
		Check(std::fabs(r.startTime - t.delay) <= 1.0f / 144 + 1e-4f, "return starts once input has been idle for the delay");
		Check(r.firstStep >= 0 && r.firstStep < 0.05f * deg, "return starts from zero speed");
		Check(r.endTime > 0 && r.samples.back().yaw == 0, "return settles exactly on forward");
		Check(!r.overshoot, "return never swings past forward");
	}

	{
		float cap = t.maxRate;
		bool within = true;
		for (float fps : {24.0f, 60.0f, 144.0f, 240.0f}) {
			Run r = Simulate(fps, 180 * deg, 0, 12, full);
			if (r.peakRate > cap * 1.0005f) within = false;
			std::printf("  %3.0f fps 180 deg: peak %.2f deg/s, within 1 deg %.2f s and settled %.2f s after start\n",
				fps, r.peakRate / deg, r.oneDegree - r.startTime, r.endTime - r.startTime);
		}
		Run r = Simulate(144, 180 * deg, 0, 8, full);
		Check(within, "return speed never exceeds the cap at any frame rate");
		Check(r.peakRate > cap * 0.99f, "a 180 degree return reaches the cap");
		Run small = Simulate(144, 20 * deg, 0, 8, full);
		Check(small.peakRate < cap * 0.5f, "a small return stays on the spring, well under the cap");
		Tuning slow = t;
		slow.maxRate = 30 * deg;
		Run capped = Simulate(144, 180 * deg, 0, 12, full, slow);
		Check(capped.peakRate <= slow.maxRate * 1.0005f && capped.peakRate > slow.maxRate * 0.99f,
			"a lower cap is honoured");
	}

	{
		State s;
		s.holdOpen = true;
		float yaw = 120 * deg, pitch = 15 * deg;
		float dt = 1.0f / 60;
		Event started = Event::None;
		for (int i = 0; i < 60 * 3; ++i) {
			Event e = Advance(s, t, Input::None, true, full, dt, yaw, pitch);
			if (e == Event::Started) started = e;
		}
		float yawBefore = yaw, pitchBefore = pitch;
		Check(started == Event::Started && s.returning && s.closing > 0 && yaw < 120 * deg, "return under way before the input");
		Event e = Advance(s, t, Input::Stick, true, full, dt, yaw, pitch);
		Check(e == Event::Cancelled && !s.returning && s.closing == 0 && s.idle == 0, "input cancels the return and clears its speed");
		Check(yaw == yawBefore && pitch == pitchBefore, "the cancelling frame leaves the view where the player has it");
		bool still = true;
		for (int i = 0; i < (int)(t.delay * 60) - 2; ++i) {
			Advance(s, t, Input::None, true, full, dt, yaw, pitch);
			if (yaw != yawBefore || pitch != pitchBefore) still = false;
		}
		Check(still, "after input the full delay runs again before any return");
		float startMove = 0;
		for (int i = 0; i < 6; ++i) {
			float before = yaw;
			Advance(s, t, Input::None, true, full, dt, yaw, pitch);
			if (before != yaw && startMove == 0) startMove = before - yaw;
		}
		Check(startMove > 0 && startMove < 0.05f * deg, "the second return also starts from zero speed");
		Check(std::fabs(yaw / pitch - yawBefore / pitchBefore) < 1e-3f, "yaw and pitch return together on a straight line");
	}

	{
		State s;
		s.holdOpen = true;
		float yaw = 90 * deg, pitch = 0;
		for (int i = 0; i < 600; ++i) Advance(s, t, Input::None, true, 0, 1.0f / 60, yaw, pitch);
		Check(yaw == 90 * deg, "a parked view stays put");
		float creep = 90 * deg;
		State m;
		m.holdOpen = true;
		float mp = 0;
		for (int i = 0; i < 600; ++i) Advance(m, t, Input::None, true, 0.5f * (t.speedMin + t.speedFull), 1.0f / 60, creep, mp);
		Run fast = Simulate(60, 90 * deg, 0, 10, full);
		Check(creep < 90 * deg && creep > fast.samples[12 * 10].yaw, "a slow ride returns more slowly than a fast one");
	}

	{
		State s;
		s.holdOpen = true;
		float yaw = 90 * deg, pitch = 0;
		for (int i = 0; i < 600; ++i) Advance(s, t, Input::None, false, full, 1.0f / 60, yaw, pitch);
		Check(yaw == 90 * deg && !Holding(s, t), "recentre off leaves the view but the hold still expires");
		State fresh;
		Check(!Holding(fresh, t), "no hold before any look input");
		float y = 0, p = 0;
		Advance(fresh, t, Input::Stick, true, full, 1.0f / 60, y, p);
		Check(Holding(fresh, t), "stick input opens the hold");
	}

	{
		float dt = 1.0f / 60;
		float y = 60 * deg, p = 0;
		State pointer;
		Advance(pointer, t, Input::Pointer, true, full, dt, y, p);
		Check(!Holding(pointer, t), "mouse movement alone never opens the hold");

		State aim;
		for (int i = 0; i < 30; ++i) Advance(aim, t, Input::Aim, true, full, dt, y, p);
		Check(!Holding(aim, t), "aim held is no hold, the pilot has the mouse the frame aim releases");
		State stickThenAim;
		Advance(stickThenAim, t, Input::Stick, true, full, dt, y, p);
		Advance(stickThenAim, t, Input::Aim, true, full, dt, y, p);
		Check(!Holding(stickThenAim, t), "aim closes a stick hold");
		bool still = true, started = false;
		float released = y;
		for (int i = 0; i < (int)(t.delay * 60) - 1; ++i) {
			Advance(aim, t, Input::None, true, full, dt, y, p);
			if (y != released) still = false;
		}
		for (int i = 0; i < 120; ++i)
			if (Advance(aim, t, Input::None, true, full, dt, y, p) == Event::Started) started = true;
		Check(still && started && y < released, "the offset left by aim waits the delay then springs back");

		State stick;
		Advance(stick, t, Input::Stick, true, full, dt, y, p);
		for (int i = 0; i < 90; ++i) Advance(stick, t, Input::None, true, full, dt, y, p);
		Advance(stick, t, Input::Pointer, true, full, dt, y, p);
		for (int i = 0; i < 90; ++i) Advance(stick, t, Input::None, true, full, dt, y, p);
		Check(Holding(stick, t), "mouse movement inside a stick hold keeps it open");
		for (int i = 0; i < 40; ++i) Advance(stick, t, Input::None, true, full, dt, y, p);
		Check(!Holding(stick, t), "the stick hold closes once input idles for the delay");
	}

	{
		Stick st;
		bool a = false;
		a = StickActive(a, 0.12f, st);
		bool rest = !a;
		a = StickActive(a, 0.16f, st);
		bool on = a;
		a = StickActive(a, 0.12f, st);
		bool kept = a;
		a = StickActive(a, 0.09f, st);
		Check(rest && on && kept && !a, "stick hysteresis: on past the dead zone, off below the release");
		Check(StickMagnitude(-0.3f, 0.1f) == 0.3f, "stick magnitude is the larger axis");
	}

	{
		Tuning bad;
		bad.rate = NAN;
		bad.maxRate = -1;
		bad.delay = INFINITY;
		Tuning fixed = Sanitise(bad);
		Check(fixed.rate == Tuning().rate && fixed.maxRate == Tuning().maxRate && fixed.delay == Tuning().delay,
			"bad tuning falls back to the defaults");
		State s;
		float y = NAN, p = 0;
		Check(Advance(s, t, Input::None, true, full, 1.0f / 60, y, p) == Event::None, "non-finite angles are ignored");
	}

	{
		//a horse free look eases back at once and lands without a swing
		Tuning horse = Drivables::HorseLook::ReturnTuning();
		bool clean = true;
		for (float fps : {30.0f, 60.0f, 144.0f})
			for (float speed : {1.0f, full}) {
				Run r = Simulate(fps, 150 * deg, 0, 10, speed, horse);
				clean = clean && std::fabs(r.startTime - 1.0f / fps) < 1e-4f && !r.overshoot
					&& r.endTime > 0 && r.samples.back().yaw == 0 && r.peakRate <= horse.maxRate * 1.0005f;
				if (fps == 60.0f && speed == 1.0f)
					std::printf("  horse free look 150 deg: within 1 deg %.2f s, settled %.2f s\n", r.oneDegree, r.endTime);
			}
		Check(clean, "a horse free look return starts on the first idle frame, never overshoots and settles");
	}

	std::printf("%s (%d failure%s)\n", failures ? "FAIL" : "PASS", failures, failures == 1 ? "" : "s");
	return failures ? 1 : 0;
}
