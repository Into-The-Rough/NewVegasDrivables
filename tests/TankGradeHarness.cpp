//full throttle launches of the tank profile on a grade through the real drivetrain and tyre
//law, so a gearing or stiffness change is judged here before the ini ships
//g++ -std=c++20 -O2 -I. tests/TankGradeHarness.cpp -o /tmp/tank-grade && /tmp/tank-grade
#include "../dynamics/DynamicsCore.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>

using namespace DrivingDynamics;

struct Variant
{
	const char* name;
	float torque;
	float gears[6];
	unsigned gearCount;
	float finalDrive;
	float longStiffness;
	float lowSpeedStiffness;
	float clutchEngage;
	float engineInertia;
	bool tractionControl;
	bool allWheelDrive = false;
};

static Parameters Tank(const Variant& v)
{
	Parameters p;
	p.differentialSteering = true;
	p.mass = 42000.0f;
	p.frontDistance = 147.7f / 70.0f;
	p.rearDistance = 125.1f / 70.0f;
	p.halfTrack = 99.5f / 70.0f;
	p.cgHeight = 80.0f / 70.0f;
	p.inertiaScale = 2.4f;
	p.wheelRadiusF = 28.3f / 70.0f;
	p.wheelRadiusR = 26.8f / 70.0f;
	p.loadSensitivity = 0.75f;
	p.friction = 1.15f;
	p.longitudinalStiffness = v.longStiffness;
	p.lowSpeedStiffness = v.lowSpeedStiffness;
	//a track loop and thirteen road wheels per side, split over the two patches of that side
	p.wheelInertiaF = p.wheelInertiaR = 300.0f;
	p.cornerStiffnessF = p.cornerStiffnessR = 200000.0f;
	p.suspensionLoadBlend = 0.24f;
	p.tractionControl = v.tractionControl;
	p.allWheelDrive = v.allWheelDrive;
	p.springTravelF = p.springTravelR = 6.0f / 70.0f;
	p.gearCount = v.gearCount;
	for (unsigned i = 0; i < 6; i++) p.gearRatio[i] = v.gears[i];
	p.finalDrive = v.finalDrive;
	p.reverseRatio = 9.0f;
	p.differentialLock = 1.0f;
	p.engineIdleRPM = 600.0f;
	p.engineMaxRPM = 2800.0f;
	p.engineTorque = v.torque;
	p.engineInertia = v.engineInertia > 0 ? v.engineInertia : 0.32f + v.torque * 0.0002f;
	p.clutchCapacity = v.torque * 1.65f;
	p.clutchEngage = v.clutchEngage;
	p.shiftUpLightRPM = 1500.0f;
	p.shiftUpFullRPM = 2600.0f;
	p.shiftDownRPM = 700.0f;
	p.shiftUpTime = 0.2f;
	p.shiftDownTime = 0.15f;
	p.shiftCooldown = 0.3f;
	p.limiterShiftDwell = 0.2f;
	p.reverseMaxSpeed = 250.0f / 70.0f;
	p.brakeTorque = 60000.0f;
	p.rideFrequencyHz = 1.4f;
	p.rideDampingRatio = 0.5f;
	p.differentialYawRateLow = 36.0f * 0.0174533f;
	p.differentialYawRateHigh = 16.0f * 0.0174533f;
	p.differentialYawFadeSpeed = 6.0f;
	p.differentialYawResponse = 3.0f;
	p.differentialYawAcceleration = 60.0f * 0.0174533f;
	p.differentialRearCasterSpeed = 1.5f;
	p.aeroDrag = CalibrateAeroDrag(p, 740.0f / 70.0f);
	return p;
}

static void Climb(const Variant& v, float gradeDeg, bool verbose)
{
	Parameters p = Tank(v);
	State state;
	Reset(state, p);
	FrameInput input;
	input.drivetrain = true;
	input.integrate = true;
	input.engineOn = true;
	input.positivePowerAllowed = true;
	input.throttle = 1.0f;
	input.driveDirection = 1.0f;
	input.gradeAcceleration = -9.81f * std::sin(gradeDeg * 0.0174533f);
	input.normalAcceleration = 9.81f * std::cos(gradeDeg * 0.0174533f);
	for (int w = 0; w < kPatchCount; w++) {
		input.hit[w] = input.supported[w] = true;
		input.support[w] = 1.0f;
		input.surfaceFriction[w] = 1.15f;
		input.freeRolling[w] = false;
		input.longitudinalEnabled[w] = true;
	}
	float time = 0, peak = 0, lastAccel = 0;
	unsigned shifts = 0, lastGear = 1;
	while (time < 25.0f) {
		input.dt = 1.0f / 60.0f;
		input.loadTargetLong = lastAccel;
		StepFrame(state, p, input);
		lastAccel = state.contactAccelerationLong;
		if (state.gear != lastGear) { shifts++; lastGear = state.gear; }
		if (state.forward > peak) peak = state.forward;
		if (verbose && std::fmod(time, 2.0f) < input.dt)
			std::printf("    t %4.1f v %5.2f rpm %4.0f g %u cl %.2f engT %6.0f axle %7.0f F %6.0f/%6.0f drag %7.0f sum %7.0f lim %u aero %.3f\n",
				time, state.forward, OmegaToRPM(state.engineOmega), state.gear, state.clutch,
				state.engineOutputTorque, state.axleTorque, state.patch[2].forceLong, state.patch[3].forceLong,
				state.dragForce, state.sumForward, state.limiterActive ? 1u : 0u, p.aeroDrag);
		time += input.dt;
	}
	std::printf("  grade %4.1f deg: final %5.2f m/s peak %5.2f gear %u shifts %u rpm %4.0f slip %.2f/%.2f util %.2f/%.2f\n",
		gradeDeg, state.forward, peak, state.gear, shifts, OmegaToRPM(state.engineOmega),
		state.patch[0].slipRatio, state.patch[2].slipRatio, state.patch[0].utilization, state.patch[2].utilization);
}

int main()
{
	const Variant variants[] = {
		{"2500 Nm 20/11/6.5/4.2/3, clutch 6.5, inertia auto, tc on", 2500, {20, 11, 6.5f, 4.2f, 3, 3}, 5, 3.0f, 1500000, 140000, 6.5f, 0, true},
		{"same, tc off", 2500, {20, 11, 6.5f, 4.2f, 3, 3}, 5, 3.0f, 1500000, 140000, 6.5f, 0, false},
		{"same, clutch 2", 2500, {20, 11, 6.5f, 4.2f, 3, 3}, 5, 3.0f, 1500000, 140000, 2.0f, 0, true},
		{"same, clutch 14", 2500, {20, 11, 6.5f, 4.2f, 3, 3}, 5, 3.0f, 1500000, 140000, 14.0f, 0, true},
		{"same, engine inertia 6", 2500, {20, 11, 6.5f, 4.2f, 3, 3}, 5, 3.0f, 1500000, 140000, 6.5f, 6.0f, true},
		{"same, inertia 6, clutch 14", 2500, {20, 11, 6.5f, 4.2f, 3, 3}, 5, 3.0f, 1500000, 140000, 14.0f, 6.0f, true},
		{"same, inertia 6, clutch 14, tc off", 2500, {20, 11, 6.5f, 4.2f, 3, 3}, 5, 3.0f, 1500000, 140000, 14.0f, 6.0f, false},
		{"2500 Nm, clutch 6.5, tc on, all-wheel drive", 2500, {20, 11, 6.5f, 4.2f, 3, 3}, 5, 3.0f, 1500000, 140000, 6.5f, 0, true, true},
		{"same, tc off, all-wheel drive", 2500, {20, 11, 6.5f, 4.2f, 3, 3}, 5, 3.0f, 1500000, 140000, 6.5f, 0, false, true},
	};
	for (const Variant& v : variants) {
		std::printf("%s\n", v.name);
		for (float grade : { 0.0f, 10.0f, 20.0f, 30.0f }) Climb(v, grade, false);
	}
	return 0;
}
