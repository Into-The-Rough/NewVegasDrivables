#include "../dynamics/WanderSteer.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

using namespace WanderSteer;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static bool Near(float a, float b, float tol = 0.001f)
{
	return std::fabs(a - b) <= tol;
}

static bool Empty(const Command& c)
{
	return c.throttle == 0 && c.brake == 0 && c.steer == 0 && !c.reverse;
}

static bool SameCommand(const Command& a, const Command& b)
{
	return a.throttle == b.throttle && a.brake == b.brake
		&& a.steer == b.steer && a.reverse == b.reverse;
}

static bool SameState(const State& a, const State& b)
{
	return a.phase == b.phase && a.wanderHeading == b.wanderHeading
		&& a.wanderSeeded == b.wanderSeeded && a.stuckTime == b.stuckTime
		&& a.reverseTime == b.reverseTime && a.lastSteer == b.lastSteer
		&& a.strikes == b.strikes && a.rng == b.rng
		&& a.escapeSide == b.escapeSide && a.escapeHeading == b.escapeHeading
		&& a.escapeTime == b.escapeTime && a.anchorX == b.anchorX && a.anchorY == b.anchorY
		&& a.abortReason == b.abortReason;
}

static Probe Feel(float frac)
{
	Probe p;
	p.valid = true;
	p.obstacleFrac = frac;
	return p;
}

static Probe Ground(bool road, float z = 0)
{
	Probe p;
	p.valid = true;
	p.roadLike = road;
	p.groundZ = z;
	return p;
}

static Inputs Base()
{
	Inputs in;
	in.speedMS = 8.0f;
	in.dt = 1.0f / 60.0f;
	in.cruise = 12.0f;
	in.feelerLeft = Feel(1.0f);
	in.feelerCentre = Feel(1.0f);
	in.feelerRight = Feel(1.0f);
	in.groundLeft = Ground(true);
	in.groundCentre = Ground(true);
	in.groundRight = Ground(true);
	return in;
}

struct ObstacleRun
{
	bool sighted = false;
	bool brakedOnSight = false;
	bool contact = false;
	float contactSpeed = 0;
	float stopGap = 0;
	bool reversedOut = false;
};

//straight-line rider closing on a static obstacle it cannot steer round, the brakes
//deliver exactly the planned deceleration and no more
static ObstacleRun DriveAtObstacle(float decel, float accel, float cruise, float v0,
	float obstacleAhead, float halfWidth, bool passRange)
{
	ObstacleRun run;
	State s;
	float y = 0, v = v0;
	const float dt = 1.0f / 60.0f;
	static const float kSpread[3] = { -0.35f, 0.0f, 0.35f };
	for (int tick = 0; tick < 60 * 40; tick++) {
		Inputs in = Base();
		in.speedMS = v;
		in.cruise = cruise;
		in.dt = dt;
		in.y = y;
		in.brakeDecel = decel;
		in.feelerRange = passRange ? FeelerRange(std::fmax(v, cruise), decel) : 0;
		float range = FeelerRange(std::fmax(v, cruise), decel);
		Probe* feelers[3] = { &in.feelerLeft, &in.feelerCentre, &in.feelerRight };
		float gap = obstacleAhead - y;
		for (int i = 0; i < 3; i++) {
			float along = gap / std::cos(kSpread[i]);
			bool hit = std::fabs(gap * std::tan(kSpread[i])) <= halfWidth && along <= range;
			*feelers[i] = Feel(hit ? along / range : 1.0f);
		}
		Command c = Step(s, in);
		if (!run.sighted && in.feelerCentre.obstacleFrac < 1.0f) {
			run.sighted = true;
			run.brakedOnSight = c.brake > 0 && c.throttle == 0;
		}
		if (c.reverse) {
			run.reversedOut = true;
			break;
		}
		float a = c.throttle * accel - c.brake * decel;
		v += a * dt;
		if (v < 0) v = 0;
		y += v * dt * kUnitsPerMetre;
		if (y >= obstacleAhead) {
			run.contact = true;
			run.contactSpeed = v;
			break;
		}
		run.stopGap = obstacleAhead - y;
	}
	return run;
}


//a ride heading up +y past people on foot: one standing person ahead or alongside, an optional
//person behind, and an optional wall. the rider reverses with the throttle as drive strength
struct PeopleRun
{
	State s;
	float y = 0, v = 0;
	float cruise = 8.0f, accel = 3.0f, decel = 5.0f;
	float nose = 120.0f, tail = 90.0f, halfWidth = 40.0f;
	bool person = false; float personY = 0, personX = 0, personSpeed = 0;
	bool behind = false; float behindGap = 0;
	bool wall = false; float wallY = 0;
	bool reversed = false, contact = false, braked = false;
	int reverseTicks = 0;
	float minSpeedAlongside = 1e9f;
	Command last;
	void Tick(float dt = 1.0f / 60.0f)
	{
		Inputs in = Base();
		in.dt = dt;
		in.speedMS = v;
		in.cruise = cruise;
		in.y = y;
		in.brakeDecel = decel;
		in.feelerRange = FeelerRange(std::fmax(std::fabs(v), cruise), decel);
		if (wall) {
			float gap = wallY - y - nose;
			in.feelerCentre = Feel(gap < in.feelerRange ? std::fmax(gap, 0.0f) / in.feelerRange : 1.0f);
		}
		if (person) {
			personY -= personSpeed * kUnitsPerMetre * dt;
			FoldPerson(in, personY - y, personX, nose, tail, halfWidth);
		}
		if (behind) FoldPerson(in, -(tail + kPersonRadius + behindGap), 0, nose, tail, halfWidth);
		Command c = Step(s, in);
		last = c;
		if (c.reverse) {
			reversed = true;
			reverseTicks++;
			v -= c.throttle * accel * dt;
			if (v < -2.5f) v = -2.5f;
		}
		else {
			if (c.brake > 0.5f) braked = true;
			if (v >= 0) v = std::fmax(v + (c.throttle * accel - c.brake * decel) * dt, 0.0f);
			else v = std::fmin(v + (c.throttle * accel + c.brake * decel) * dt, 0.0f);
		}
		y += v * dt * kUnitsPerMetre;
		if (person && std::fabs(personX) < halfWidth + kPersonRadius && personY - y < nose + kPersonRadius)
			contact = true;
		if (behind && v < 0) behindGap += v * dt * kUnitsPerMetre;
		if (behind && behindGap < 0) contact = true;
	}
};

static void People()
{
	//the lane split: ahead of the nose bounds the pace, alongside only leans, behind bounds a back off
	{
		Inputs in = Base();
		in.feelerRange = 1000.0f;
		FoldPerson(in, 120.0f + 25.0f + 500.0f, 30.0f, 120.0f, 90.0f, 40.0f);
		Check(Near(in.personAheadFrac, 0.5f) && Near(in.feelerRight.obstacleFrac, 0.5f)
			&& in.feelerCentre.obstacleFrac == 1.0f && in.feelerLeft.obstacleFrac == 1.0f,
			"a person ahead bounds the pace and leans through their side feeler, the centre feeler stays the world's");
		Inputs side = Base();
		side.feelerRange = 1000.0f;
		FoldPerson(side, 60.0f, -70.0f, 120.0f, 90.0f, 40.0f);
		FoldPerson(side, -80.0f, 70.0f, 120.0f, 90.0f, 40.0f);
		Check(side.personAheadFrac == 1.0f && side.feelerCentre.obstacleFrac == 1.0f
			&& side.feelerLeft.obstacleFrac == 0 && side.feelerRight.obstacleFrac == 0
			&& side.personBehind == kNobodyBehind,
			"a person alongside the bonnet or the flank folds only into the side feeler");
		Inputs back = Base();
		back.feelerRange = 1000.0f;
		FoldPerson(back, -(90.0f + 25.0f + 60.0f), 10.0f, 120.0f, 90.0f, 40.0f);
		FoldPerson(back, -(90.0f + 25.0f + 300.0f), -10.0f, 120.0f, 90.0f, 40.0f);
		Check(Near(back.personBehind, 60.0f) && back.personAheadFrac == 1.0f
			&& back.feelerLeft.obstacleFrac == 1.0f && back.feelerRight.obstacleFrac == 1.0f,
			"a person behind the tail is measured from the tail, the nearest one counts");
		Inputs wide = Base();
		wide.feelerRange = 1000.0f;
		FoldPerson(wide, 400.0f, 40.0f + kPersonRadius + kPersonClearance + 1.0f, 120.0f, 90.0f, 40.0f);
		FoldPerson(wide, 120.0f + 25.0f + 1001.0f, 0, 120.0f, 90.0f, 40.0f);
		Check(wide.personAheadFrac == 1.0f && wide.feelerRight.obstacleFrac == 1.0f,
			"people outside the lane or past the feeler range are ignored");
	}
	//stalled by a person it could not steer past: the ride stops short, waits its patience with no stuck time, then backs off to go round
	{
		PeopleRun r;
		r.v = 8.0f;
		r.person = true; r.personY = 1500.0f;
		int stoppedAt = -1, tick = 0;
		bool reversedEarly = false, struck = false;
		float maxStuck = 0;
		for (; tick < 60 * 40 && !r.reversed; tick++) {
			r.Tick();
			if (stoppedAt < 0 && std::fabs(r.v) < 1.0f) stoppedAt = tick;
			if (r.s.strikes) struck = true;
			if (r.s.stuckTime > maxStuck) maxStuck = r.s.stuckTime;
			if (r.reversed && stoppedAt >= 0 && tick - stoppedAt < (int)(kPersonPatience * 60) - 5) reversedEarly = true;
		}
		char name[200];
		snprintf(name, sizeof(name), "stalled by a person: stopped %.0f short, waited %.1fs, no strike, stuck clock %.2f, then backed off to go round",
			r.personY - r.y - r.nose - kPersonRadius, stoppedAt >= 0 ? (tick - stoppedAt) / 60.0f : -1.0f, maxStuck);
		Check(stoppedAt >= 0 && !r.contact && !reversedEarly && !struck && maxStuck < 2.2f
				&& r.reversed && r.s.goRounds >= 2 && r.s.phase == kDriving,
			name);
		for (int i = 0; i < 60 * 4; i++) r.Tick();
		Check(r.s.escapeTime > 0 || r.s.reverseTime == 0, "the go round backs off then holds the escape heading");
		Check(std::fabs(WrapPi(r.s.escapeHeading)) > 0.9f, "the escape heading turns well off the person's lane");
		//a person who never moves is gone round again after another patience, never aborted as wedged
		PeopleRun again;
		again.v = 0; again.person = true; again.personY = again.nose + kPersonRadius + 80.0f;
		int backOffs = 0;
		float longestHalt = 0, halt = 0;
		for (int i = 0; i < 60 * 60; i++) {
			bool backing = again.last.reverse;
			again.Tick();
			if (again.last.reverse && !backing) backOffs++;
			halt = std::fabs(again.v) < 0.05f ? halt + 1.0f / 60.0f : 0;
			if (halt > longestHalt) longestHalt = halt;
		}
		char stood[160];
		snprintf(stood, sizeof(stood), "a person standing in the way for a minute is gone round repeatedly, never a wedge: %d back offs, longest halt %.1fs",
			backOffs, longestHalt);
		Check(again.s.phase == kDriving && again.s.strikes == 0 && backOffs >= 2 && longestHalt < kPersonPatience + 1.5f && !again.contact, stood);
	}
	//the player walking up to a traffic horse: it stops for him and waits while he reaches for it,
	//it never backs away inside its patience
	{
		PeopleRun r;
		r.cruise = 4.0f; r.v = 4.0f; r.nose = 110.0f; r.tail = 110.0f;
		r.person = true; r.personY = 900.0f; r.personSpeed = 1.6f;
		bool backedAway = false;
		float waited = 0;
		for (int tick = 0; tick < 60 * 6.5f && r.s.goRounds == 0; tick++) {
			if (r.personY - r.y < r.nose + kPersonRadius + 40.0f) r.personSpeed = 0;
			r.Tick();
			if (r.last.reverse) backedAway = true;
			if (r.s.personWait > waited) waited = r.s.personWait;
		}
		char name[160];
		snprintf(name, sizeof(name), "the player walking up to a traffic horse: stands %.0f off its nose, no back off, no strike, waited %.1fs",
			r.personY - r.y - r.nose - kPersonRadius, waited);
		Check(!backedAway && !r.contact && r.s.strikes == 0 && (r.s.goRounds > 0 || waited > kPersonPatience - 0.1f), name);
	}
	//a person walking beside the bonnet never halts the ride
	{
		PeopleRun r;
		r.v = 8.0f; r.person = true; r.personX = 40.0f + 30.0f;
		float minSpeed = 1e9f;
		for (int tick = 0; tick < 60 * 5; tick++) {
			r.personY = r.y + 60.0f;
			r.Tick();
			if (r.v < minSpeed) minSpeed = r.v;
		}
		char name[120];
		snprintf(name, sizeof(name), "a person alongside the bonnet: slowest %.1f m/s, no hard brake", minSpeed);
		Check(minSpeed > 6.5f && !r.braked && r.s.personWait == 0 && !r.reversed, name);
	}
	//nobody reversed into: a wedged ride with a person behind turns off without backing, and a person
	//stepping in behind a back off ends it on the spot
	{
		PeopleRun r;
		r.v = 0; r.wall = true; r.wallY = r.nose + 60.0f;
		r.behind = true; r.behindGap = 40.0f;
		for (int tick = 0; tick < 60 * 3; tick++) r.Tick();
		Check(r.s.strikes == 1 && !r.reversed && r.s.escapeTime > 0 && !r.contact,
			"wedged with a person behind: no back off, the escape heading holds instead");
		PeopleRun b;
		b.v = 0; b.wall = true; b.wallY = b.nose + 60.0f;
		int tick = 0;
		for (; tick < 60 * 4 && !b.reversed; tick++) b.Tick();
		bool backing = b.reversed && b.s.reverseTime > 0;
		b.behind = true; b.behindGap = 80.0f;
		b.Tick();
		Check(backing && !b.last.reverse && b.last.brake == 1.0f && b.s.reverseTime == 0 && b.s.escapeTime > 0,
			"a person stepping in behind a back off ends it with the brakes");
		PeopleRun c;
		c.v = 0; c.wall = true; c.wallY = c.nose + 60.0f;
		for (int i = 0; i < 60 * 4 && !c.reversed; i++) c.Tick();
		Check(c.reversed && c.s.strikes == 1, "with nobody behind a wedged ride still backs off as before");
	}
}


//a polyline road of some half width, the rider drives a kinematic bicycle model over it
struct RoadLine
{
	float x[8], y[8];
	int n = 0;
	float half = 250.0f;
	float Distance(float px, float py) const
	{
		float best = 1e30f;
		for (int i = 0; i + 1 < n; i++) {
			float ax = x[i], ay = y[i], bx = x[i + 1] - ax, by = y[i + 1] - ay;
			float t = ((px - ax) * bx + (py - ay) * by) / (bx * bx + by * by);
			t = t < 0 ? 0 : t > 1 ? 1 : t;
			float dx = px - ax - bx * t, dy = py - ay - by * t;
			float d = std::sqrt(dx * dx + dy * dy);
			if (d < best) best = d;
		}
		return best;
	}
};

struct RoadWorld
{
	RoadLine lines[3];
	int count = 0;
	bool Road(float px, float py) const
	{
		for (int i = 0; i < count; i++)
			if (lines[i].Distance(px, py) <= lines[i].half) return true;
		return false;
	}
};

struct RoadRun
{
	State s;
	float x = 0, y = 0, h = 0, v = 6.0f;
	float cruise = 7.0f, yawRate = 0.9f, nose = 70.0f;
	bool dest = false, fan = true;
	float destX = 0, destY = 0;
	int ticks = 0, onRoadTicks = 0;
	Command last;
	void Tick(const RoadWorld& w, float dt = 1.0f / 60.0f)
	{
		Inputs in = Base();
		in.x = x; in.y = y; in.heading = h; in.speedMS = v; in.dt = dt; in.cruise = cruise;
		in.steerBand = 0.8f;
		static const float kSpread[3] = { -0.45f, 0.0f, 0.45f };
		Probe* ground[3] = { &in.groundLeft, &in.groundCentre, &in.groundRight };
		for (int i = 0; i < 3; i++)
			*ground[i] = Ground(w.Road(x + std::sin(h + kSpread[i]) * 420.0f, y + std::cos(h + kSpread[i]) * 420.0f));
		in.onRoad = fan && w.Road(x + std::sin(h) * (nose + 70.0f), y + std::cos(h) * (nose + 70.0f));
		float bearing = RoadFanBearing(s, h), reach = RoadFanDistance(v);
		in.roadSample.valid = fan;
		in.roadSample.slot = RoadFanSlot(s);
		in.roadSample.bearing = bearing;
		in.roadSample.roadLike = w.Road(x + std::sin(bearing) * reach, y + std::cos(bearing) * reach);
		if (dest) {
			in.destValid = true;
			in.destX = destX;
			in.destY = destY;
			in.arriveRadius = 300.0f;
		}
		Command c = Step(s, in);
		last = c;
		float target = c.pace > 0 ? c.pace : 0;
		v += Clamp(target - v, -5.0f * dt, 3.0f * dt);
		h = WrapPi(h + c.steer * yawRate * dt);
		x += std::sin(h) * v * kUnitsPerMetre * dt;
		y += std::cos(h) * v * kUnitsPerMetre * dt;
		ticks++;
		if (w.Road(x, y)) onRoadTicks++;
	}
	float Share() const { return ticks ? (float)onRoadTicks / ticks : 0; }
};

static void Roads()
{
	//a straight road that bends 60 degrees right, the rider starts on it 0.4 rad askew
	RoadWorld bend;
	bend.count = 1;
	bend.lines[0].n = 3;
	bend.lines[0].x[0] = 0; bend.lines[0].y[0] = -500;
	bend.lines[0].x[1] = 0; bend.lines[0].y[1] = 3000;
	bend.lines[0].x[2] = 40000 * std::sin(1.05f); bend.lines[0].y[2] = 3000 + 40000 * std::cos(1.05f);
	{
		RoadRun r;
		r.h = 0.4f;
		for (int i = 0; i < 60 * 45; i++) r.Tick(bend);
		float past = bend.lines[0].Distance(r.x, r.y);
		char name[200];
		snprintf(name, sizeof(name), "a road with a 60 degree bend: %.0f%% of the run on the road, ends %.0f off its centre at %.0f/%.0f",
			r.Share() * 100.0f, past, r.x, r.y);
		Check(r.Share() > 0.95f && past < 250.0f && r.x > 1200.0f, name);
	}
	//the same bend with only the old three-probe nudge
	{
		RoadRun r, f;
		r.h = f.h = 0.4f;
		r.fan = false;
		for (int i = 0; i < 60 * 45; i++) { r.Tick(bend); f.Tick(bend); }
		char name[160];
		snprintf(name, sizeof(name), "the bend without the fan: %.0f%% on the road, with it %.0f%%", r.Share() * 100.0f, f.Share() * 100.0f);
		Check(f.Share() > r.Share(), name);
	}
	//a narrow road turning 90 degrees, where three fixed probes 420 out lose it
	{
		RoadWorld sharp;
		sharp.count = 1;
		sharp.lines[0].half = 150.0f;
		sharp.lines[0].n = 3;
		sharp.lines[0].x[0] = 0; sharp.lines[0].y[0] = -500;
		sharp.lines[0].x[1] = 0; sharp.lines[0].y[1] = 2500;
		sharp.lines[0].x[2] = 40000; sharp.lines[0].y[2] = 2500;
		RoadRun r, f;
		r.fan = false;
		for (int i = 0; i < 60 * 40; i++) { r.Tick(sharp); f.Tick(sharp); }
		float dOld = sharp.lines[0].Distance(r.x, r.y), dNew = sharp.lines[0].Distance(f.x, f.y);
		char name[200];
		snprintf(name, sizeof(name), "a narrow road turning 90 degrees: without the fan %.0f%% on it, ends %.0f off; with it %.0f%%, ends %.0f off",
			r.Share() * 100.0f, dOld, f.Share() * 100.0f, dNew);
		Check(f.Share() > 0.9f && dNew < 150.0f, name);
	}
	//carried 1500 off the road and pointed away, out of the fan's sight, the memory turns it back
	{
		RoadRun r;
		for (int i = 0; i < 60 * 4; i++) r.Tick(bend);
		r.x += 1500.0f;
		r.h = 1.57f;
		int back = -1;
		bool sought = false;
		for (int i = 0; i < 60 * 40 && back < 0; i++) {
			r.Tick(bend);
			sought = sought || r.s.rejoining;
			if (bend.Road(r.x, r.y) && i > 30) back = i;
		}
		char name[160];
		snprintf(name, sizeof(name), "1500 off the road pointed away: rejoin sought %d, back on it after %.1fs", sought ? 1 : 0, back / 60.0f);
		Check(sought && back > 0 && back < 60 * 30, name);
	}
	//knocked off the road by a detour, the memory brings it back
	{
		RoadRun r;
		for (int i = 0; i < 60 * 4; i++) r.Tick(bend);
		r.x += 700.0f;
		r.h = 0.9f;
		int back = -1;
		for (int i = 0; i < 60 * 30 && back < 0; i++) {
			r.Tick(bend);
			if (bend.Road(r.x, r.y) && i > 30) back = i;
		}
		char name[160];
		snprintf(name, sizeof(name), "700 units off the road heading away: back on it after %.1fs, rejoin %d",
			back / 60.0f, r.s.rejoining ? 1 : 0);
		Check(back > 0 && back < 60 * 15, name);
	}
	//a y junction: the straight road and a branch 45 degrees right, both are taken across seeds
	//and a chosen branch is followed to its end, never flipping back
	RoadWorld fork = bend;
	fork.lines[0].n = 2;
	fork.lines[0].y[1] = 40000;
	fork.count = 2;
	fork.lines[1].n = 2;
	fork.lines[1].x[0] = 0; fork.lines[1].y[0] = 2500;
	fork.lines[1].x[1] = 40000 * std::sin(0.8f); fork.lines[1].y[1] = 2500 + 40000 * std::cos(0.8f);
	{
		int straight = 0, branch = 0, lost = 0;
		for (int seed = 0; seed < 40; seed++) {
			RoadRun r;
			r.s.rng = 0x1234567u + seed * 7919u;
			for (int i = 0; i < 60 * 40; i++) r.Tick(fork);
			float dStraight = fork.lines[0].Distance(r.x, r.y);
			float dBranch = fork.lines[1].Distance(r.x, r.y);
			if (r.y < 4500.0f && r.x < 1500.0f) lost++;
			else if (dStraight < dBranch && dStraight < 250.0f) straight++;
			else if (dBranch < 250.0f) branch++;
			else lost++;
		}
		char name[160];
		snprintf(name, sizeof(name), "a y junction over 40 seeds: %d straight, %d branch, %d lost", straight, branch, lost);
		Check(straight > 15 && branch > 4 && lost == 0, name);
	}
	//a junction whose branch slots flicker in and out at one spot keeps the branch it chose, it rolls again only once left
	{
		int flips = 0, rerolled = 0;
		for (int seed = 0; seed < 40; seed++) {
			State s;
			s.rng = 0x2345671u + seed * 7919u;
			Inputs in;
			in.heading = 0;
			auto fan = [&](bool both) {
				for (auto& f : s.fan) f = {0, 0, false};
				s.fan[2] = {-0.5f, 0, true};
				s.fan[3] = {-0.4f, 0, true};
				if (both) {
					s.fan[6] = {0.5f, 0, true};
					s.fan[7] = {0.6f, 0, true};
				}
			};
			float first = 0, now = 0;
			fan(true);
			PickRoad(s, in, 0, &first);
			for (int k = 0; k < 20; k++) {
				fan(k % 2 == 1);
				PickRoad(s, in, 0, &now);
				if (k % 2 == 1 && std::fabs(WrapPi(now - first)) > .01f) flips++;
			}
			in.y = kJunctionClear + 1;
			fan(true);
			PickRoad(s, in, 0, &now);
			rerolled += s.junction && std::hypot(s.junctionX, s.junctionY - in.y) < 1;
		}
		char name[160];
		snprintf(name, sizeof(name), "a flickering junction over 40 seeds: %d branch flips, %d fresh rolls once left", flips, rerolled);
		Check(flips == 0 && rerolled == 40, name);
	}
	//a destination ahead takes the road while it runs that way, then leaves it for the point
	{
		RoadRun r;
		r.dest = true;
		r.destX = 600.0f;
		r.destY = 8000.0f;
		RoadWorld straightRoad = fork;
		straightRoad.count = 1;
		int onEarly = 0, early = 0;
		bool arrived = false;
		for (int i = 0; i < 60 * 60 && !arrived; i++) {
			r.Tick(straightRoad);
			if (r.y < 5000.0f) { early++; if (straightRoad.Road(r.x, r.y)) onEarly++; }
			arrived = r.s.phase == kDone;
		}
		char name[160];
		snprintf(name, sizeof(name), "a destination down the road: %.0f%% on the road while far, arrived %d",
			early ? onEarly * 100.0f / early : 0.0f, arrived ? 1 : 0);
		Check(early && onEarly > early * 0.95f && arrived, name);
	}
	//no road anywhere: no bands, no rejoin, the wander is the old one
	{
		RoadWorld none;
		RoadRun r;
		for (int i = 0; i < 60 * 10; i++) r.Tick(none);
		Check(r.s.roadBands == 0 && !r.s.rejoining && !r.s.roadKnown, "no road anywhere: no bands, no memory, plain wander");
	}
}

//a dip whose north wall is too steep to ride straight up, easing to a climbable grade east of x 1500
static float DipZ(float x, float y)
{
	float wall = y > 300.0f ? y - 300.0f : y < -300.0f ? -300.0f - y : 0;
	float grade = x < 800.0f ? 0.6f : x > 1600.0f ? 0.15f : 0.6f - (x - 800.0f) / 800.0f * 0.45f;
	float z = wall * grade;
	return z > 320.0f ? 320.0f : z;
}

struct SlopeRun
{
	State s;
	float x = 0, y = 0, h = 0, v = 0;
	float destX = 0, destY = 0;
	bool dest = true, leash = false;
	int strikes = 0, ticks = 0;
	float maxClimb = 0;
	void Tick(float dt = 1.0f / 60.0f)
	{
		Inputs in = Base();
		in.x = x; in.y = y; in.z = DipZ(x, y); in.heading = h; in.speedMS = v; in.dt = dt;
		in.cruise = 7.0f;
		in.steerBand = 0.8f;
		in.brakeDecel = 4.0f;
		in.feelerRange = FeelerRange(std::fmax(std::fabs(v), in.cruise), in.brakeDecel);
		//level feelers from the nose at z+45, as the game casts them, so rising ground is a hit
		static const float kFeel[3] = { -0.35f, 0.0f, 0.35f };
		Probe* feelers[3] = { &in.feelerLeft, &in.feelerCentre, &in.feelerRight };
		for (int i = 0; i < 3; i++) {
			float fh = h + kFeel[i], frac = 1.0f;
			for (float d = 0; d <= in.feelerRange; d += 10.0f) {
				float along = 70.0f + d;
				if (DipZ(x + std::sin(fh) * along, y + std::cos(fh) * along) > in.z + 45.0f) {
					frac = d / in.feelerRange;
					break;
				}
			}
			*feelers[i] = Feel(frac);
		}
		static const float kSpread[3] = { -0.45f, 0.0f, 0.45f };
		Probe* ground[3] = { &in.groundLeft, &in.groundCentre, &in.groundRight };
		Probe* nearRow[3] = { &in.nearLeft, &in.nearCentre, &in.nearRight };
		for (int i = 0; i < 3; i++) {
			float gh = h + kSpread[i];
			*ground[i] = Ground(false, DipZ(x + std::sin(gh) * 420.0f, y + std::cos(gh) * 420.0f));
			*nearRow[i] = Ground(false, DipZ(x + std::sin(gh) * 140.0f, y + std::cos(gh) * 140.0f));
		}
		in.destValid = dest;
		in.destX = destX;
		in.destY = destY;
		in.arriveRadius = 300.0f;
		int before = s.strikes;
		Command c = Step(s, in);
		if (s.strikes > before) strikes++;
		float target = c.reverse ? -2.0f * c.throttle : c.pace > 0 ? c.pace : 0;
		v += Clamp(target - v, -5.0f * dt, 3.0f * dt);
		h = WrapPi(h + c.steer * 0.9f * dt * Clamp(v / 2.0f, -1.0f, 1.0f));
		float nx = x + std::sin(h) * v * kUnitsPerMetre * dt;
		float ny = y + std::cos(h) * v * kUnitsPerMetre * dt;
		float step = std::sqrt((nx - x) * (nx - x) + (ny - y) * (ny - y));
		if (step > 0.01f) {
			float climb = (DipZ(nx, ny) - DipZ(x, y)) / step;
			if (climb > maxClimb) maxClimb = climb;
		}
		x = nx;
		y = ny;
		ticks++;
	}
};

static void Slopes()
{
	//the target lies up the steep wall, only the eased end of the dip climbs out
	{
		SlopeRun r;
		r.destX = 600.0f;
		r.destY = 3500.0f;
		while (r.s.phase == kDriving && r.ticks < 60 * 240) r.Tick();
		char name[220];
		snprintf(name, sizeof(name), "a target up a wall too steep to ride: %s after %.0fs at %.0f/%.0f, %d strikes, steepest grade ridden %.2f",
			r.s.phase == kDone ? "arrived" : r.s.phase == kAborted ? "wedged" : "still going",
			r.ticks / 60.0f, r.x, r.y, r.strikes, r.maxClimb);
		Check(r.s.phase == kDone && r.maxClimb < 0.45f, name);
	}
	//a refusal deflects a target inside its arc to the edge and lets one outside through
	{
		State s;
		Inputs in = Base();
		in.speedMS = 0;
		Refuse(s, in, 1.0f);
		float inside = RideRefusal(s, in, 0.2f);
		float outside = RideRefusal(s, in, -1.0f);
		Check(Near(inside, kRefusedHalf) && Near(outside, -1.0f), "a refused heading rides the arc's edge, others pass");
		in.heading = kRefusedHalf;
		Refuse(s, in, 1.0f);
		Check(Near(s.refusedHalf, kRefusedHalf * 1.5f) && Near(RideRefusal(s, in, 0.2f), kRefusedHalf * 2.0f),
			"a second refusal along the edge widens the arc the same way");
		in.y = kRefusedPass + 50.0f;
		Check(Near(RideRefusal(s, in, 0.2f), 0.2f) && !s.refused, "riding past the refusal clears it");
		State far;
		Inputs fi = Base();
		Refuse(far, fi, -1.0f);
		fi.x = kRefusedRadius + 10.0f;
		Check(Near(RideRefusal(far, fi, 0), 0) && !far.refused, "riding well away from the refusal clears it");
	}
	//a destination leaves a road running well off its bearing
	{
		State a;
		Inputs in = Base();
		in.speedMS = 7.0f;
		in.destValid = true;
		in.destX = 4000.0f * std::sin(1.0f);
		in.destY = 4000.0f * std::cos(1.0f);
		in.arriveRadius = 300.0f;
		in.onRoad = true;
		for (int slot = 0; slot < kRoadFan; slot++) {
			in.roadSample = { true, slot, RoadFanOffset(slot), std::fabs(RoadFanOffset(slot)) < 0.3f };
			Step(a, in);
		}
		Command dc = Step(a, in);
		Check(std::fabs(dc.steer) > 0.5f, "a road 1 rad off the bearing: a destination leaves it");
	}
}

//a ranged wander with nothing under it to steer by, flown as a point at a steady speed with a bounded turn rate
static void Home()
{
	auto fly = [](float range, float seconds, float& farthest, bool& homed) {
		State s;
		Inputs in = Base();
		in.groundLeft = in.groundCentre = in.groundRight = Probe();
		in.speedMS = in.cruise = 22.0f;
		in.homeRange = range;
		in.x = 4000.0f;
		in.y = -2500.0f;
		in.heading = 4.0f;
		farthest = 0;
		homed = false;
		for (float t = 0; t < seconds; t += in.dt) {
			Command c = Step(s, in);
			in.heading = WrapPi(in.heading + c.steer * 0.8f * in.dt);
			in.x += std::sin(in.heading) * in.speedMS * 70.0f * in.dt;
			in.y += std::cos(in.heading) * in.speedMS * 70.0f * in.dt;
			float dx = in.x - 4000.0f, dy = in.y + 2500.0f;
			float out = std::sqrt(dx * dx + dy * dy);
			if (out > farthest) farthest = out;
			homed = homed || s.homing;
		}
		return s.homeSeeded;
	};
	float farthest = 0;
	bool homed = false;
	bool seeded = fly(8000.0f, 300.0f, farthest, homed);
	//past the range it still has its turning circle to fly
	Check(seeded && homed && farthest > 8000.0f && farthest < 8000.0f + 4500.0f, "a ranged wander turns back where it strays and stays about its start");
	seeded = fly(0, 300.0f, farthest, homed);
	Check(!seeded && !homed && farthest > 100000.0f, "a wander with no range roams on as it always did");
	//a destination outranks the range
	State s;
	Inputs in = Base();
	in.homeRange = 500.0f;
	in.destValid = true;
	in.destX = 0;
	in.destY = 20000.0f;
	in.arriveRadius = 300.0f;
	Step(s, in);
	in.y = 9000.0f;
	Command c = Step(s, in);
	Check(!s.homing && !s.homeSeeded && std::fabs(c.steer) < 0.05f, "a destination beyond the range is still driven to");
}

int main()
{
	//the module owns the sign convention, read it off destination mode rather than
	//assuming which way positive steer points
	float rightSign = 0;
	{
		State s;
		Inputs in = Base();
		in.destValid = true;
		in.destX = 300.0f;
		in.destY = 1000.0f;
		in.arriveRadius = 100.0f;
		Command c = Step(s, in);
		Check(std::fabs(c.steer) > 0.2f, "destination off to one side steers");
		rightSign = c.steer < 0 ? -1.0f : 1.0f;

		State mirror;
		in.destX = -300.0f;
		Command mc = Step(mirror, in);
		Check(mc.steer * c.steer < 0, "mirrored destination steers the other way");
	}
	//clear road drives straight at cruise
	{
		State s;
		Inputs in = Base();
		Command c = Step(s, in);
		Check(Near(c.throttle, 1.0f) && c.brake == 0 && !c.reverse
			&& std::fabs(c.steer) < 0.05f && s.phase == kDriving,
			"clear road pulls up to cruise in a straight line");

		State fast;
		in.speedMS = 20.0f;
		Command hot = Step(fast, in);
		Check(hot.throttle == 0 && hot.brake > 0.5f, "over cruise brakes back down");

		State bare;
		Inputs off = Base();
		off.groundLeft = Ground(false);
		off.groundCentre = Ground(false);
		off.groundRight = Ground(false);
		Command oc = Step(bare, off);
		Check(Near(oc.throttle, 1.0f) && oc.brake == 0 && std::fabs(oc.steer) < 0.05f,
			"fully off road keeps driving with no fuss");

		State blind;
		Inputs noGround = Base();
		noGround.groundLeft.valid = false;
		noGround.groundCentre.valid = false;
		noGround.groundRight.valid = false;
		Command nc = Step(blind, noGround);
		Check(Near(nc.throttle, 1.0f) && nc.brake == 0,
			"no ground probes at all is not a cliff");
	}
	//road bias when the road is off to one side
	{
		State s;
		Inputs in = Base();
		in.groundLeft = Ground(false);
		in.groundCentre = Ground(false);
		Command c = Step(s, in);
		Check(c.steer * rightSign > 0.25f && c.steer * rightSign < 0.6f,
			"road on the right leans right");

		State mirror;
		Inputs mi = Base();
		mi.groundCentre = Ground(false);
		mi.groundRight = Ground(false);
		Command mc = Step(mirror, mi);
		Check(mc.steer * rightSign < -0.25f, "road on the left leans left");

		State split;
		Inputs si = Base();
		si.groundCentre = Ground(false);
		Command sc = Step(split, si);
		Check(std::fabs(sc.steer) < 0.1f, "road both sides cancels the lean");

		//the lean also settles into the wander target so it persists
		State held;
		Inputs hi = Base();
		hi.groundLeft = Ground(false);
		hi.groundCentre = Ground(false);
		for (int i = 0; i < 300; i++) Step(held, hi);
		Check(held.wanderHeading * rightSign > 0.3f,
			"a sustained side road pulls the wander target over");
	}
	//wander drift
	{
		State s;
		Inputs in = Base();
		in.groundLeft = Ground(false);
		in.groundCentre = Ground(false);
		in.groundRight = Ground(false);
		float maxDrift = 0;
		for (int i = 0; i < 900; i++) {
			Step(s, in);
			float d = std::fabs(WrapPi(s.wanderHeading));
			if (d > maxDrift) maxDrift = d;
		}
		Check(maxDrift > 0.03f, "off road the heading target drifts");

		State onRoad;
		float roadDrift = 0;
		Inputs ri = Base();
		for (int i = 0; i < 900; i++) {
			Step(onRoad, ri);
			float d = std::fabs(WrapPi(onRoad.wanderHeading));
			if (d > roadDrift) roadDrift = d;
		}
		Check(roadDrift < 0.08f && roadDrift > 0, "on road the drift is damped, not dead");

		State a, b;
		a.rng = 77;
		b.rng = 77;
		bool identical = true;
		for (int i = 0; i < 50; i++)
			if (!SameCommand(Step(a, in), Step(b, in)) || !SameState(a, b))
				identical = false;
		Check(identical, "the same seed replays the same wander");

		State other;
		other.rng = 78;
		for (int i = 0; i < 50; i++) Step(other, in);
		Check(other.wanderHeading != a.wanderHeading, "a different seed wanders differently");
	}
	//obstacle avoidance
	{
		State s;
		Inputs in = Base();
		in.speedMS = 12.0f;
		in.feelerLeft = Feel(0.9f);
		in.feelerCentre = Feel(0.15f);
		in.feelerRight = Feel(0.3f);
		Command c = Step(s, in);
		Check(c.brake > 0.5f && c.throttle == 0 && !c.reverse,
			"a close centre obstacle brakes hard");
		Check(c.steer * rightSign < -0.3f, "and steers for the clearer side");

		State gap;
		Inputs gi = Base();
		gi.feelerLeft = Feel(0.1f);
		gi.feelerCentre = Feel(0.1f);
		gi.feelerRight = Feel(0.8f);
		Command gc = Step(gap, gi);
		Check(!gc.reverse && gc.steer * rightSign > 0.3f,
			"one open feeler steers for the gap instead of boxing in");

		State blind;
		State sighted;
		blind.rng = 5;
		sighted.rng = 5;
		Inputs ni = Base();
		ni.feelerLeft.valid = false;
		ni.feelerCentre.valid = false;
		ni.feelerRight.valid = false;
		bool identical = true;
		for (int i = 0; i < 30; i++)
			if (!SameCommand(Step(blind, ni), Step(sighted, Base())) || !SameState(blind, sighted))
				identical = false;
		Check(identical, "invalid feelers read as clear");
	}
	//boxed in takes strikes, reverses out, and eventually gives up
	{
		State s;
		Inputs in = Base();
		in.dt = 0.1f;
		in.speedMS = 0.2f;
		in.feelerLeft = Feel(0.1f);
		in.feelerCentre = Feel(0.1f);
		in.feelerRight = Feel(0.25f);
		in.groundLeft.valid = false;
		in.groundCentre.valid = false;
		in.groundRight.valid = false;
		Command boxed = Step(s, in);
		Check(boxed.brake == 0 && boxed.throttle > 0
			&& Near(boxed.throttle, (kObstacleCreep - in.speedMS) * 0.6f)
			&& boxed.steer * rightSign > 0.05f,
			"boxed in creeps no faster than the obstacle allows and leans to the clearest side");
		int steps = 1;
		while (s.strikes == 0 && steps < 400) {
			Step(s, in);
			steps++;
		}
		Check(s.strikes == 1 && steps >= 21 && steps <= 25, "stuck under demand takes a strike");
		Check(std::fabs(WrapPi(s.wanderHeading - in.heading)) > 1.0f,
			"the strike swings the wander target away");
		float aimed = s.lastSteer;
		Command rc = Step(s, in);
		Check(rc.reverse && Near(rc.throttle, 0.8f) && rc.brake == 0,
			"recovery backs out under power");
		Check(Near(rc.steer, -s.escapeSide) && s.escapeSide * rightSign > 0 && rc.steer * aimed < 0,
			"recovery backs toward the clearer side");
		Check(WrapPi(s.escapeHeading - in.heading) * s.escapeSide > 1.0f,
			"the escape heading lies on the side the reverse swings the nose to");
		int back = 1;
		while (s.reverseTime > 0 && back < 400) {
			Step(s, in);
			back++;
		}
		Check(s.phase == kDriving && s.stuckTime == 0 && back >= 24 && back <= 27,
			"recovery hands back to driving");
		Check(s.escapeTime > 0, "the escape heading holds after backing off");
		float firstSide = s.escapeSide;
		int retry = 0;
		while (s.strikes == 1 && retry < 400) {
			Step(s, in);
			retry++;
		}
		Check(s.strikes == 2 && s.escapeSide == -firstSide,
			"a retry from the same spot tries the other side");
		while (s.phase == kDriving && steps < 900) {
			Step(s, in);
			steps++;
		}
		Check(s.phase == kAborted && strcmp(s.abortReason, "wedged") == 0
			&& s.strikes == kMaxStrikes + 1, "repeated strikes from one spot give up");
		Check(Empty(Step(s, in)), "an aborted wanderer commands nothing");

		//backing off ends once the ride has moved far enough
		State early;
		Inputs ei = in;
		int es = 0;
		while (early.strikes == 0 && es < 400) {
			Step(early, ei);
			es++;
		}
		ei.x = early.backX + kBackOffDistance + 1.0f;
		Command ec = Step(early, ei);
		Check(ec.reverse && early.reverseTime == 0 && early.escapeTime > 0,
			"reversing stops after the back-off distance");

		//getting clear of the first stuck point starts the count afresh
		State freed;
		Inputs fi = in;
		int fs = 0;
		while (freed.strikes < 3 && fs < 900) {
			Step(freed, fi);
			fs++;
		}
		fi.x += kEscapeProgress + 50.0f;
		while (freed.strikes == 3 && fs < 1800) {
			Step(freed, fi);
			fs++;
		}
		Check(freed.phase == kDriving && freed.strikes == 1 && Near(freed.anchorX, fi.x),
			"escaping the stuck point forgives the strikes");

		//moving again drains the stuck clock instead of banking it
		State moving;
		for (int i = 0; i < 15; i++) Step(moving, in);
		float banked = moving.stuckTime;
		Inputs rolling = in;
		rolling.speedMS = 9.0f;
		for (int i = 0; i < 10; i++) Step(moving, rolling);
		Check(moving.phase == kDriving && moving.stuckTime < banked && moving.strikes == 0,
			"driving off drains the stuck clock");
	}
	//cliffs
	{
		State s;
		Inputs in = Base();
		in.groundLeft = Ground(false, 0);
		in.groundCentre = Ground(false, -400.0f);
		in.groundRight = Ground(false, 0);
		Command c = Step(s, in);
		Check(Near(c.brake, 1.0f) && c.throttle == 0, "a drop ahead brakes hard");

		State edge;
		Inputs ei = Base();
		ei.groundLeft = Ground(false, -400.0f);
		ei.groundCentre = Ground(false, -400.0f);
		ei.groundRight = Ground(false, 0);
		Command ec = Step(edge, ei);
		Check(Near(ec.brake, 1.0f) && ec.steer * rightSign > 0.5f,
			"a drop ahead and left brakes and steers right");

		State hole;
		Inputs hi = Base();
		hi.groundCentre.valid = false;
		Command hc = Step(hole, hi);
		Check(Near(hc.brake, 1.0f) && hc.throttle == 0,
			"no ground under the centre probe reads as a cliff");

		State gentle;
		Inputs gi = Base();
		gi.groundCentre = Ground(true, -120.0f);
		Command gc = Step(gentle, gi);
		Check(gc.brake == 0 && Near(gc.throttle, 1.0f), "a mild slope is not a cliff");

		State wall;
		Inputs wi = Base();
		wi.groundCentre = Ground(false, 300.0f);
		Command wc = Step(wall, wi);
		Check(Near(wc.brake, 1.0f) && wc.throttle == 0, "a steep rise ahead brakes hard");

		State bank;
		Inputs bi = Base();
		bi.groundLeft = Ground(false, 300.0f);
		bi.groundCentre = Ground(false, 300.0f);
		Command bc = Step(bank, bi);
		Check(Near(bc.brake, 1.0f) && bc.steer * rightSign > 0.5f,
			"a steep rise ahead and left brakes and steers right");

		State climb;
		Inputs ci2 = Base();
		ci2.groundCentre = Ground(true, 150.0f);
		Command cc2 = Step(climb, ci2);
		Check(cc2.brake == 0 && Near(cc2.throttle, 1.0f), "a climbable rise is not a wall");

		State kerb;
		Inputs ki = Base();
		ki.nearCentre = Ground(false, 60.0f);
		Command kc = Step(kerb, ki);
		Check(Near(kc.brake, 1.0f) && kc.throttle == 0, "a kerb step at the nose brakes hard");

		State kerbSide;
		Inputs ksi = Base();
		ksi.nearLeft = Ground(false, 60.0f);
		ksi.nearCentre = Ground(false, 60.0f);
		Command ksc = Step(kerbSide, ksi);
		Check(Near(ksc.brake, 1.0f) && ksc.steer * rightSign > 0.5f,
			"a kerb ahead and left brakes and steers right");

		State lip;
		Inputs li = Base();
		li.nearCentre = Ground(false, 30.0f);
		Command lc = Step(lip, li);
		Check(lc.brake == 0 && Near(lc.throttle, 1.0f), "a drivable lip is not a ledge");

		State forgiven;
		forgiven.strikes = 3;
		Inputs fi = Base();
		fi.speedMS = 8.0f;
		fi.dt = 0.1f;
		for (int t = 0; t < 110; t++) Step(forgiven, fi);
		Check(forgiven.strikes == 0, "sustained driving forgives old strikes");

		State creep;
		Inputs cri = Base();
		cri.groundCentre.valid = false;
		cri.nearCentre = Ground(false, 5.0f);
		cri.speedMS = 4.0f;
		Command crc = Step(creep, cri);
		Check(crc.brake == 0 && crc.throttle > 0,
			"a blind far probe over good near ground creeps, not brakes");

		State creepCap;
		Inputs cci = Base();
		cci.groundCentre.valid = false;
		cci.nearCentre = Ground(false, 5.0f);
		cci.speedMS = 12.0f;
		Command ccc = Step(creepCap, cci);
		Check(ccc.brake > 0 && ccc.throttle == 0,
			"creep mode slows a fast car instead of hard-braking");

		State bridge;
		Inputs bri = Base();
		bri.groundLeft.valid = false;
		bri.groundRight.valid = false;
		bri.nearLeft = Ground(false, 2.0f);
		bri.nearRight = Ground(false, 2.0f);
		Command brc = Step(bridge, bri);
		Check(brc.brake == 0 && std::fabs(brc.steer) < 0.4f,
			"a narrow deck with good near ground holds the line");

		State stillVoid;
		Inputs svi = Base();
		svi.groundCentre.valid = false;
		Command svc = Step(stillVoid, svi);
		Check(Near(svc.brake, 1.0f) && svc.throttle == 0,
			"an unconfirmed far void still brakes hard");

		State grudge;
		grudge.strikes = 3;
		Inputs gi2 = Base();
		gi2.speedMS = 0.5f;
		gi2.dt = 0.1f;
		for (int t = 0; t < 110; t++) Step(grudge, gi2);
		Check(grudge.strikes >= 3, "strikes never heal while stationary");

		//a stopped car at the edge still accrues strikes and reverses away
		State parked;
		Inputs pi = in;
		pi.dt = 0.1f;
		pi.speedMS = 0.2f;
		int steps = 0;
		while (parked.strikes == 0 && steps < 400) {
			Step(parked, pi);
			steps++;
		}
		Check(parked.strikes == 1 && Step(parked, pi).reverse,
			"stopped at the edge reverses out");
	}
	//destination mode
	{
		State s;
		Inputs in = Base();
		in.destValid = true;
		in.destX = 0;
		in.destY = 2000.0f;
		in.arriveRadius = 150.0f;
		Command c = Step(s, in);
		Check(Near(c.throttle, 1.0f) && Near(c.steer, 0) && s.phase == kDriving,
			"destination dead ahead drives straight");
		Check(!s.wanderSeeded, "destination mode never touches the wander target");

		in.destY = 300.0f;
		in.speedMS = 12.0f;
		State rushing;
		Command rc = Step(rushing, in);
		Check(rc.brake > 0.5f, "closing fast on the destination sheds speed");
		State creeping;
		in.speedMS = 4.0f;
		Command cc = Step(creeping, in);
		Check(cc.throttle > 0.5f && cc.brake == 0, "the approach still drives when slow");

		in.destY = 100.0f;
		in.speedMS = 8.0f;
		State arriving;
		Command ac = Step(arriving, in);
		Check(Near(ac.brake, 1.0f) && arriving.phase == kDriving,
			"inside the radius brakes to a stop");
		in.speedMS = 0.3f;
		Command done = Step(arriving, in);
		Check(Empty(done) && arriving.phase == kDone, "at rest inside the radius is done");
		Check(Empty(Step(arriving, in)), "a finished run commands nothing");

		State blockedS;
		Inputs bi = Base();
		bi.destValid = true;
		bi.destX = 0;
		bi.destY = 4000.0f;
		bi.arriveRadius = 150.0f;
		bi.dt = 0.1f;
		bi.speedMS = 0.2f;
		bi.feelerLeft = Feel(0.1f);
		bi.feelerCentre = Feel(0.1f);
		bi.feelerRight = Feel(0.1f);
		int steps = 0;
		while (blockedS.phase == kDriving && steps < 600) {
			Step(blockedS, bi);
			steps++;
		}
		Check(blockedS.phase == kAborted && strcmp(blockedS.abortReason, "wedged") == 0
			&& blockedS.strikes == kMaxStrikes + 1, "a blocked destination run aborts");
	}
	//guards
	{
		float nan = std::nanf("");
		float inf = std::numeric_limits<float>::infinity();
		bool guarded = true;
		for (int pass = 0; pass < 2; pass++) {
			float bad = pass ? inf : nan;
			for (int field = 0; field < 15; field++) {
				State s;
				s.wanderHeading = 0.3f;
				s.wanderSeeded = true;
				s.stuckTime = 0.4f;
				s.lastSteer = 0.5f;
				s.strikes = 1;
				State before = s;
				Inputs in = Base();
				in.destValid = true;
				in.destX = 100.0f;
				in.destY = 900.0f;
				in.arriveRadius = 80.0f;
				switch (field) {
				case 0: in.x = bad; break;
				case 1: in.y = bad; break;
				case 2: in.heading = bad; break;
				case 3: in.speedMS = bad; break;
				case 4: in.dt = bad; break;
				case 5: in.cruise = bad; break;
				case 6: in.destX = bad; break;
				case 7: in.destY = bad; break;
				case 8: in.arriveRadius = bad; break;
				case 9: in.feelerLeft.obstacleFrac = bad; break;
				case 10: in.feelerCentre.obstacleFrac = bad; break;
				case 11: in.feelerRight.obstacleFrac = bad; break;
				case 12: in.groundLeft.groundZ = bad; break;
				case 13: in.groundCentre.groundZ = bad; break;
				case 14: in.groundRight.groundZ = bad; break;
				}
				Command c = Step(s, in);
				if (!Empty(c) || !SameState(s, before)) {
					guarded = false;
					printf("  unguarded pass %d field %d\n", pass, field);
				}
			}
		}
		Check(guarded, "non-finite inputs command nothing and leave state alone");

		State s;
		State before = s;
		Inputs in = Base();
		in.dt = 0;
		Check(Empty(Step(s, in)) && SameState(s, before), "zero dt rejected");
		in.dt = -0.02f;
		Check(Empty(Step(s, in)) && SameState(s, before), "negative dt rejected");
		in.dt = 0.25f;
		Check(Empty(Step(s, in)) && SameState(s, before), "long frame rejected");

		State done;
		done.phase = kDone;
		Check(Empty(Step(done, Base())) && done.phase == kDone,
			"a done state commands nothing");
		{
			//the same 0.3 rad heading error saturates a car's band and stays
			//proportional inside a bicycle's wider one
			State car;
			Inputs in = Base();
			in.destValid = true;
			in.arriveRadius = 100.0f;
			in.destX = std::sin(0.3f) * 2000.0f;
			in.destY = std::cos(0.3f) * 2000.0f;
			Command cc = Step(car, in);
			State bike;
			in.steerBand = 0.8f;
			Command bc = Step(bike, in);
			Check(std::fabs(cc.steer) > 0.8f && std::fabs(bc.steer) > 0.3f
				&& std::fabs(bc.steer) < 0.45f && cc.steer * bc.steer > 0,
				"the steer band scales one heading error");
		}
		State aborted;
		aborted.phase = kAborted;
		Check(Empty(Step(aborted, Base())) && aborted.phase == kAborted,
			"an aborted state commands nothing");
	}
	//feeler reach follows stopping distance
	{
		Check(FeelerRange(7.0f, 3.0f) > 900.0f,
			"a bicycle at 7 m/s sees past the 730 units the road wreck was first missed at");
		Check(Near(FeelerRange(0, 3.0f), kFeelerRangeMin), "at rest the reach floors");
		Check(Near(FeelerRange(60.0f, 5.0f), kFeelerRangeMax), "at speed the reach is capped");
		Check(FeelerRange(12.0f, 5.0f) > FeelerRange(7.0f, 5.0f)
			&& FeelerRange(7.0f, 3.0f) > FeelerRange(7.0f, 5.0f),
			"reach grows with speed and with weaker brakes");
		bool inverse = true;
		for (float v = 2.0f; v < 15.0f; v += 0.5f)
			if (!Near(StoppableSpeed(FeelerRange(v, 4.0f), 4.0f), v, 0.01f)) inverse = false;
		Check(inverse, "the stoppable speed at the reach is the speed it was sized for");
		Check(StoppableSpeed(kObstacleStandoff, 3.0f) == 0, "inside the standoff nothing is stoppable");

		State car;
		Inputs fast = Base();
		fast.cruise = 40.0f;
		fast.speedMS = 30.0f;
		Command fc = Step(car, fast);
		Check(fc.throttle == 0 && fc.brake > 0,
			"no faster than the longest feeler can stop from");
	}
	//the first centre sighting brakes on that tick, with the wreck where the log had it
	{
		State s;
		Inputs in = Base();
		in.speedMS = 7.0f;
		in.cruise = 7.0f;
		in.brakeDecel = 3.0f;
		in.feelerRange = FeelerRange(7.0f, 3.0f);
		in.feelerCentre = Feel(730.0f / in.feelerRange);
		Command c = Step(s, in);
		Check(c.brake > 0 && c.throttle == 0, "a wreck first seen at 730 units brakes at once");
		State far;
		in.feelerCentre = Feel(0.99f);
		Command fc = Step(far, in);
		Check(fc.throttle == 0, "an obstacle at the edge of reach stops the throttle");
	}
	//static obstacle at speed, no room to steer round
	{
		struct Case { const char* name; float decel, accel, cruise, v0; };
		static const Case cases[] = {
			{ "bicycle 7 m/s", 3.0f, 1.5f, 7.0f, 7.0f },
			{ "car 12 m/s", 5.0f, 3.0f, 12.0f, 12.0f },
			{ "horse 4 m/s", 2.67f, 2.0f, 4.0f, 4.0f },
			{ "fast car at the sight limit", 5.0f, 3.0f, 40.0f, 22.0f },
		};
		for (const Case& k : cases) {
			for (int pass = 0; pass < 2; pass++) {
				ObstacleRun run = DriveAtObstacle(k.decel, k.accel, k.cruise, k.v0,
					6000.0f, 90.0f, pass == 0);
				char name[160];
				snprintf(name, sizeof(name), "%s%s: sighted %d braked on sight %d contact %d at %.2f, stop gap %.0f, reversed out %d",
					k.name, pass ? " (default reach)" : "", run.sighted, run.brakedOnSight,
					run.contact, run.contactSpeed, run.stopGap, run.reversedOut);
				Check(run.sighted && run.brakedOnSight && !run.contact && run.stopGap > 0
					&& run.reversedOut, name);
			}
		}
	}
	People();
	Roads();
	Slopes();
	Home();
	printf(failures ? "HARNESS FAIL (%d)\n" : "HARNESS PASS\n", failures);
	return failures ? 1 : 0;
}
