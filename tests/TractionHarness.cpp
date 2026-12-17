//shipped profiles through the production solver on slopes and broken ground, a stand-in for the havok body
//owns the speed and takes gravity along the slope whether or not a tyre is down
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
	Profile profile;
	Drivables::Config c;
	Parameters p;
	bool measured = false;
};

struct Scenario {
	float gradeDeg = 0;
	float duration = 20.0f;
	//wheels in liftMask have no ground from liftStart to liftEnd
	unsigned liftMask = 0;
	float liftStart = 1.0e9f, liftEnd = 1.0e9f;
	//every roughEvery seconds the next wheel in turn leaves the ground for roughGap
	float roughEvery = 0, roughGap = 0;
	//share of its load each wheel keeps, front left, front right, rear left, rear right
	float support[4] = {1, 1, 1, 1};
};

struct Stats {
	float dist = 0, back = 0, vEnd = 0, taken = 0;
	int bad = 0;
};

static int s_failures = 0;

static void Check(bool ok, const char* section, const char* what, float value, float bound)
{
	printf("%s %-10s %-34s %9.2f against %9.2f\n", ok ? "ok  " : "FAIL", section, what, value, bound);
	if (!ok) s_failures++;
}

static std::vector<Vehicle> LoadFleet()
{
	std::vector<Vehicle> fleet;
	for (const auto& profile : ReadProfiles("config/NewVegasDrivables.ini")) {
		if (profile.section.compare(0, 7, "Vehicle") || !profile.value.count("fMass")) continue;
		Vehicle v;
		v.section = profile.section;
		v.profile = profile;
		for (const auto& kv : profile.value) Drivables::ApplyKey(v.c, kv.first, kv.second, true);
		v.c = Drivables::FinishLoadedProfile(profile.section.c_str(), v.c);
		v.p = Drivables::BuildDynamicsParameters(v.c, true);
		v.measured = Integer(profile, "bSupportRide") && Integer(profile, "bHavokDrive")
			&& !Integer(profile, "bNativeTyreCollision");
		fleet.push_back(v);
	}
	return fleet;
}

static const Vehicle& Find(const std::vector<Vehicle>& fleet, const char* section)
{
	for (const Vehicle& v : fleet)
		if (v.section == section) return v;
	printf("FAIL %s is not in the shipped profiles\n", section);
	std::exit(1);
}

static Stats Run(const Vehicle& veh, const Scenario& sc)
{
	const Parameters& p = veh.p;
	State s;
	Reset(s, p);
	Stats st;
	const float dt = 1.0f / 75.0f;
	int frames = (int)(sc.duration * 75.0f + 0.5f), tailFrames = 0;
	float grade = sc.gradeDeg * 0.0174532925f;
	float v = 0, observed = 0, lastFx = 0, tail = 0;
	for (int f = 0; f < frames; f++) {
		float t = f * dt;
		unsigned lift = t >= sc.liftStart && t < sc.liftEnd ? sc.liftMask : 0;
		if (sc.roughEvery > 0) {
			int n = (int)(t / sc.roughEvery);
			static const int order[4] = {3, 0, 2, 1};
			if (t - n * sc.roughEvery < sc.roughGap) lift |= 1u << order[n & 3];
		}
		s.forward = v;
		s.left = s.yawRate = s.heading = s.positionX = s.positionY = 0;
		FrameInput in;
		in.dt = dt;
		in.integrate = in.drivetrain = in.engineOn = in.positivePowerAllowed = true;
		in.throttle = in.driveDirection = 1.0f;
		in.gradeAcceleration = 0;
		in.normalAcceleration = 9.81f * std::cos(grade);
		in.loadTargetLong = lastFx;
		int grounded = 0;
		for (int w = 0; w < kPatchCount; w++) {
			bool down = PatchActive(p, w) && !(lift & (1u << w));
			in.hit[w] = in.supported[w] = down;
			in.support[w] = down ? sc.support[w] : 0;
			in.surfaceFriction[w] = veh.c.gripHard;
			in.freeRolling[w] = true;
			if (down) grounded++;
		}
		if (veh.measured) {
			in.suspensionLoadMeasured = in.suspensionLoadAuthority = true;
			for (int w = 0; w < kPatchCount; w++)
				in.suspensionLoad[w] = in.supported[w] ? p.mass * in.normalAcceleration / (grounded ? grounded : 1) : 0;
		}
		in.observedAccelerationLong = observed;
		if (!StepPatchFrame(s, p, in).valid) st.bad++;
		lastFx = s.contactAccelerationLong;
		v = s.forward - 9.81f * std::sin(grade) * dt;
		observed = (v - s.forward) / dt;
		st.dist += v * dt;
		if (v < -0.05f) st.back += dt;
		if (t >= sc.duration - 3.0f) {
			tail += v;
			tailFrames++;
		}
		//drive torque the differential sent to the rear axle and the brake kept from the tyres
		if (!AllWheelDrive::Enabled(p) && !p.bicycle) {
			float taken = std::fabs(s.axleTorque) - std::fabs(s.driveTorque[2] + s.driveTorque[3]);
			if (taken > st.taken) st.taken = taken;
		}
	}
	st.vEnd = tailFrames ? tail / tailFrames : v;
	st.bad += s.nanCount;
	return st;
}

//the solver integrates its own body on a level road: a full-pedal run, then a full stop
static void Stop(const Vehicle& veh, float& fromSpeed, float& distance)
{
	const Parameters& p = veh.p;
	State s;
	Reset(s, p);
	float x0 = 0;
	fromSpeed = 0;
	for (int f = 0; f < 25 * 75; f++) {
		bool braking = f >= 15 * 75;
		FrameInput in;
		in.dt = 1.0f / 75.0f;
		in.integrate = in.drivetrain = in.engineOn = true;
		in.positivePowerAllowed = !braking;
		in.throttle = in.driveDirection = braking ? 0 : 1.0f;
		in.brake = braking ? 1.0f : 0;
		in.loadTargetLong = s.contactAccelerationLong;
		in.loadTargetLat = s.contactAccelerationLat;
		SetSupport(in, p, veh.c.gripHard);
		if (braking && fromSpeed == 0) {
			fromSpeed = s.forward;
			x0 = s.positionX;
		}
		StepFrame(s, p, in);
	}
	distance = s.positionX - x0;
}

static void RunningGear(const std::vector<Vehicle>& fleet)
{
	Parameters reference;
	float perLoad = reference.longitudinalStiffness / kReferenceWheelLoad;
	int soft = 0, moved = 0, occupancy = 0, light = 0;
	for (const Vehicle& v : fleet) {
		Parameters empty = Drivables::BuildDynamicsParameters(v.c, false);
		if (empty.longitudinalStiffness != v.p.longitudinalStiffness || empty.wheelInertiaR != v.p.wheelInertiaR)
			occupancy++;
		float load = empty.mass * 9.81f / (empty.bicycle ? 2.0f : 4.0f);
		if (v.profile.value.count("fTireLongitudinalStiffness")) {
			if (v.p.longitudinalStiffness != Number(v.profile, "fTireLongitudinalStiffness")) moved++;
			continue;
		}
		if (load > kReferenceWheelLoad && v.p.longitudinalStiffness < perLoad * load * 0.999f) {
			printf("     %s carries %.0f N a wheel on a %.0f tyre\n", v.section.c_str(), load, v.p.longitudinalStiffness);
			soft++;
		}
		if (load <= kReferenceWheelLoad && v.p.longitudinalStiffness != reference.longitudinalStiffness) light++;
	}
	Check(soft == 0, "fleet", "tyres softer than their weight", (float)soft, 0);
	Check(moved == 0, "fleet", "hand-set tyres changed", (float)moved, 0);
	Check(light == 0, "fleet", "light vehicles off the reference", (float)light, 0);
	Check(occupancy == 0, "fleet", "tyres that change with a rider", (float)occupancy, 0);
}

int main()
{
	std::vector<Vehicle> fleet = LoadFleet();
	RunningGear(fleet);

	Scenario hill25, hill30, lift15, cross15, cross20, rough20, launch;
	hill25.gradeDeg = 25;
	hill30.gradeDeg = 30;
	lift15.gradeDeg = 15;
	lift15.liftMask = 1u << 3;
	lift15.liftStart = 4.0f;
	lift15.liftEnd = 9.0f;
	cross15.gradeDeg = 15;
	cross15.support[1] = cross15.support[2] = 0.15f;
	cross20 = cross15;
	cross20.gradeDeg = 20;
	rough20.gradeDeg = 20;
	rough20.roughEvery = 1.2f;
	rough20.roughGap = 0.5f;

	const Vehicle& army = Find(fleet, "Vehicle55");
	const Vehicle& engine = Find(fleet, "Vehicle56");
	const Vehicle& flatbed = Find(fleet, "Vehicle11");
	const Vehicle& chariot = Find(fleet, "Vehicle33");
	int bad = 0;

	//even ground, the tyre calibration alone
	for (const Vehicle* v : {&army, &engine, &flatbed}) {
		Stats st = Run(*v, hill25);
		Check(st.dist > 28.0f && st.vEnd > 1.5f, v->section.c_str(), "metres up an even 25 degrees", st.dist, 28.0f);
		bad += st.bad;
	}
	for (const Vehicle* v : {&army, &flatbed}) {
		Stats st = Run(*v, hill30);
		Check(st.dist > 25.0f, v->section.c_str(), "metres up an even 30 degrees", st.dist, 25.0f);
		bad += st.bad;
	}

	//a rear-drive axle with traction control keeps driving the tyre that still has ground
	Check(!AllWheelDrive::Enabled(engine.p) && engine.p.tractionControl, "Vehicle56", "rear drive with traction control", 1, 1);
	Stats st = Run(engine, lift15);
	Check(st.dist > 15.0f, "Vehicle56", "metres, a rear wheel in the air", st.dist, 15.0f);
	bad += st.bad;
	st = Run(engine, cross15);
	Check(st.dist > 12.0f && st.back < 2.0f, "Vehicle56", "metres cross-axled on 15 degrees", st.dist, 12.0f);
	bad += st.bad;

	//on even ground the brake takes nothing, the throttle governor owns common wheelspin
	for (const Vehicle* v : {&engine, &chariot}) {
		for (const Scenario* sc : {&launch, &hill25}) {
			st = Run(*v, *sc);
			Check(st.taken < 1.0f, v->section.c_str(), "brake torque on even ground", st.taken, 1.0f);
			bad += st.bad;
		}
	}

	Check(AllWheelDrive::Enabled(army.p), "Vehicle55", "drives all its wheels", AllWheelDrive::Enabled(army.p) ? 1.0f : 0, 1);
	st = Run(army, cross20);
	Check(st.dist > 25.0f && st.back < 2.0f, "Vehicle55", "metres cross-axled on 20 degrees", st.dist, 25.0f);
	bad += st.bad;
	st = Run(army, rough20);
	Check(st.dist > 22.0f && st.back < 2.0f, "Vehicle55", "metres up broken 20 degrees", st.dist, 22.0f);
	bad += st.bad;

	//a full stop uses the brakes' whole capacity, a tyre that chatters between lock and release gives some away
	for (const Vehicle* v : {&army, &engine, &flatbed}) {
		float from = 0, distance = 0;
		Stop(*v, from, distance);
		float capacity = v->p.brakeTorque / (0.5f * (v->p.wheelRadiusF + v->p.wheelRadiusR) * v->p.mass);
		float achieved = distance > 0 ? from * from / (2.0f * distance) : 0;
		Check(achieved > 0.96f * capacity, v->section.c_str(), "stopping m/s2 against brake capacity", achieved, 0.96f * capacity);
	}

	Check(bad == 0, "fleet", "solver faults", (float)bad, 0);
	printf(s_failures ? "TRACTION FAIL %d\n" : "TRACTION PASS\n", s_failures);
	return s_failures ? 1 : 0;
}
