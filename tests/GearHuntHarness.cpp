//shipped profiles through the production solver, a stand-in for the havok body owns the speed,
//hides the grade from the solver and reports what the body lost against the last command.
//the game takes the same reading before each solver step, the last command against this frame's readback
#define main FleetMain
#include "tests/FleetCalibration.cpp"
#undef main
#include "drivables/ProfileConfig.h"
#include "drivables/ConfigKeys.h"
#include "dynamics/PatchDynamicsStep.h"
#include <cstdio>

void Log(const char*, ...) {}

struct Vehicle {
	std::string section;
	Drivables::Config c;
	Parameters p;
};

struct Scenario {
	int hz = 75;
	float throttle = 1.0f;
	float gradeDeg = 0;
	float gradeEnd = 1.0e9f;
	float shiftLoss = 0; //hidden deceleration while a shift timer runs, m/s2
	float duration = 60.0f;
	float liftAt = 1.0e9f; //the pedal is released for one second from here
	unsigned gearCap = 0;
};

struct Stats {
	float dist = 0, vFinal = 0, hidden = 0, refusedAt = -1.0f;
	int gearFinal = 1, failed = 0, tailFailed = 0, refusedAfterLift = 0;
};

struct Event {
	float t;
	int from, to;
};

static std::vector<Vehicle> LoadFleet()
{
	std::vector<Vehicle> fleet;
	for (const auto& profile : ReadProfiles("config/NewVegasDrivables.ini")) {
		Vehicle v;
		v.section = profile.section;
		for (const auto& kv : profile.value) Drivables::ApplyKey(v.c, kv.first, kv.second, true);
		v.c = Drivables::FinishLoadedProfile(profile.section.c_str(), v.c);
		v.p = Drivables::BuildDynamicsParameters(v.c);
		//engine-driven ground vehicles the automatic box drives through havok, pedal bicycles have their own rule
		if (v.p.directDrive || GearCount(v.p) < 2 || !v.c.havokDrive || v.p.bicycle || v.p.motorcycle
			|| v.section == "Vehicle47" || v.section == "Vehicle48")
			continue;
		fleet.push_back(v);
	}
	return fleet;
}

static Stats Run(const Vehicle& veh, const Scenario& sc)
{
	Parameters p = veh.p;
	if (sc.gearCap && sc.gearCap < GearCount(p)) p.gearCount = sc.gearCap;
	State s;
	Reset(s, p);
	Stats st;
	std::vector<Event> events;
	float v = 0, lastFx = 0, observed = 0;
	float dt = 1.0f / sc.hz;
	int frames = (int)(sc.duration * sc.hz + 0.5f);
	int prevGear = s.gear;
	float tailStart = sc.duration - 15.0f;
	for (int f = 0; f < frames; f++) {
		float t = f * dt;
		float grade = t < sc.gradeEnd ? sc.gradeDeg * 0.0174532925f : 0;
		s.forward = v;
		s.left = s.yawRate = s.heading = s.positionX = s.positionY = 0;
		FrameInput in;
		in.dt = dt;
		in.integrate = in.drivetrain = in.engineOn = true;
		in.positivePowerAllowed = true;
		bool lifted = t >= sc.liftAt && t < sc.liftAt + 1.0f;
		in.throttle = lifted ? 0 : sc.throttle;
		in.driveDirection = 1.0f;
		in.normalAcceleration = 9.81f * std::cos(grade);
		in.loadTargetLong = lastFx;
		in.observedAccelerationLong = observed;
		SetSupport(in, p, veh.c.gripHard);
		if (!StepPatchFrame(s, p, in).valid) st.failed += 1000;
		lastFx = s.contactAccelerationLong;
		v = s.forward - 9.81f * std::sin(grade) * dt;
		if (s.shiftTimer > 0 && v > 0) v = (std::max)(0.0f, v - sc.shiftLoss * dt);
		observed = (v - s.forward) / dt;
		st.dist += v * dt;
		if (s.refusedGear && st.refusedAt < 0) st.refusedAt = t;
		if (lifted) st.refusedAfterLift = s.refusedGear;
		if ((int)s.gear != prevGear) {
			events.push_back({t, prevGear, (int)s.gear});
			prevGear = s.gear;
		}
	}
	st.vFinal = v;
	st.gearFinal = s.gear;
	st.hidden = s.hiddenAccel;
	//an upshift handed back within four seconds failed
	for (std::size_t i = 0; i < events.size(); i++) {
		if (events[i].to < events[i].from) continue;
		for (std::size_t j = i + 1; j < events.size() && events[j].t - events[i].t <= 4.0f; j++) {
			if (events[j].to < events[i].to) {
				st.failed++;
				if (events[i].t >= tailStart) st.tailFailed++;
				break;
			}
			if (events[j].to > events[i].to) break;
		}
	}
	return st;
}

static int s_failures = 0;

static void Check(bool pass, const Vehicle& veh, const Scenario& sc, const Stats& st, const char* what)
{
	if (pass) return;
	s_failures++;
	std::printf("FAIL %s: %s grade %.0f throttle %.2f loss %.1f %d Hz: %.0f m, %.2f m/s, gear %d, failed %d (%d late)\n",
		what, veh.section.c_str(), sc.gradeDeg, sc.throttle, sc.shiftLoss, sc.hz,
		st.dist, st.vFinal, st.gearFinal, st.failed, st.tailFailed);
}

int main()
{
	std::vector<Vehicle> fleet = LoadFleet();
	if (fleet.size() < 16) {
		std::printf("FAIL fleet: %zu geared profiles\n", fleet.size());
		return 1;
	}
	int runs = 0, failed = 0, lifts = 0;
	for (const Vehicle& veh : fleet) {
		for (int hz : {30, 75}) {
			for (float grade : {6.0f, 12.0f, 18.0f, 26.0f})
				for (float throttle : {1.0f, 0.5f}) {
					Scenario sc;
					sc.hz = hz;
					sc.gradeDeg = grade;
					sc.throttle = throttle;
					Stats st = Run(veh, sc);
					runs++;
					failed += st.failed;
					Check(st.failed <= 2 && st.tailFailed < 2, veh, sc, st, "climb hunts");
					if (st.refusedAt < 0) continue;
					//a released pedal forgets the failed gear whatever the clutch is doing
					Scenario lift = sc;
					lift.liftAt = st.refusedAt + 1.0f / hz;
					Stats released = Run(veh, lift);
					runs++;
					lifts++;
					Check(!released.refusedAfterLift, veh, lift, released, "failed gear outlives a released pedal");
				}
			Scenario level;
			level.hz = hz;
			level.duration = 20.0f;
			Stats flat = Run(veh, level);
			runs++;
			Check(flat.failed == 0 && flat.gearFinal > 1, veh, level, flat, "level launch");
			//the same time on the flat after a climb, with the speed the climb left, is no slower than a standing start
			Scenario crest = level;
			crest.duration = 40.0f;
			crest.gradeDeg = 12.0f;
			crest.gradeEnd = 20.0f;
			Stats over = Run(veh, crest);
			runs++;
			Check(over.vFinal > flat.vFinal * 0.95f, veh, crest, over, "held low after the crest");
		}
		for (float throttle : {0.15f, 0.26f, 0.35f})
			for (float loss : {0.0f, 2.5f}) {
				Scenario sc;
				sc.throttle = throttle;
				sc.shiftLoss = loss;
				Stats st = Run(veh, sc);
				runs++;
				failed += st.failed;
				Check(st.failed < 2, veh, sc, st, "light pedal hunts");
				//stranded is settling slower, in a lower gear, than the box does when held to fewer gears
				float best = 0;
				int bestGear = 1;
				for (unsigned cap = 1; cap < GearCount(veh.p); cap++) {
					Scenario held = sc;
					held.gearCap = cap;
					Stats capped = Run(veh, held);
					runs++;
					if (capped.vFinal <= best) continue;
					best = capped.vFinal;
					bestGear = capped.gearFinal;
				}
				Check(st.vFinal > best * 0.95f || st.gearFinal >= bestGear, veh, sc, st, "light pedal stranded");
			}
		Scenario steady;
		steady.gradeDeg = 6.0f;
		steady.duration = 20.0f;
		Stats st = Run(veh, steady);
		runs++;
		float slope = -9.81f * std::sin(6.0f * 0.0174532925f);
		Check(std::fabs(st.hidden - slope) < 0.15f, veh, steady, st, "measured load misses the slope");
	}
	if (!lifts) {
		std::printf("FAIL no climb left a failed gear to release\n");
		s_failures++;
	}
	std::printf("gear hunt: %zu profiles, %d runs, %d released pedals, %d failed upshifts, %d contract failures\n",
		fleet.size(), runs, lifts, failed, s_failures);
	return s_failures ? 1 : 0;
}
