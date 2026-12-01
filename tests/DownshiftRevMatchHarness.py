"""A downshift rev-matches before its clutch closes, so it never brakes the car through the clutch."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
fixture = r'''
#define main FleetMain
#include "tests/FleetCalibration.cpp"
#undef main
#include "drivables/ProfileConfig.h"
#include "drivables/ConfigKeys.h"
#include <cassert>
#include <cstdio>
void Log(const char*,...) {}
static const float kMph = 2.23694f;
static int failures = 0;
static void Expect(bool ok, const char* what, const char* section, int hz, float value)
{
	if (ok) return;
	failures++;
	printf("FAIL %s %d Hz: %s (%.2f)\n", section, hz, what, value);
}
static Parameters Load(const char* section, Drivables::Config& c)
{
	bool found = false;
	for (const auto& profile : ReadProfiles("config/NewVegasDrivables.ini"))
		if (profile.section == section) {
			found = true;
			for (const auto& kv : profile.value) Drivables::ApplyKey(c, kv.first, kv.second, true);
		}
	assert(found);
	c = Drivables::FinishLoadedProfile(section, c);
	return Drivables::BuildDynamicsParameters(c);
}
static void Cruise(State& s, const Parameters& p, float mph, unsigned gear)
{
	Reset(s, p);
	float v = mph / kMph;
	s.forward = v; s.gear = s.pendingGear = s.shiftFromGear = gear; s.clutch = 1;
	s.engineOmega = RPMToOmega(RoadCoupledRPM(v, p.wheelRadiusR, TransmissionRatioForGear(p, gear)));
	for (int w = 0; w < kPatchCount; w++) s.patch[w].wheelOmega = v / (w < 2 ? p.wheelRadiusF : p.wheelRadiusR);
}
static FrameInput Input(const Parameters& p, const Drivables::Config& c, int hz, float throttle)
{
	FrameInput in; in.dt = 1.0f / hz;
	in.integrate = in.drivetrain = in.engineOn = true;
	in.positivePowerAllowed = throttle > 0;
	in.throttle = throttle; in.driveDirection = throttle > 0 ? 1.0f : 0; in.normalAcceleration = 9.81f;
	SetSupport(in, p, c.gripHard);
	return in;
}
static void Step(State& s, const Parameters& p, FrameInput& in)
{
	in.loadTargetLong = s.contactAccelerationLong;
	in.loadTargetLat = s.contactAccelerationLat;
	assert(StepFrame(s, p, in));
	assert(s.nanCount == 0);
}
//coasting from 50 mph every downshift stays within the lower gear's own engine braking
static void Coast(const char* section, int hz)
{
	Drivables::Config c; Parameters p = Load(section, c);
	State s; Cruise(s, p, 50, GearCount(p));
	FrameInput in = Input(p, c, hz, 0);
	unsigned gear = s.gear, downshifts = 0;
	int window = 0;
	float peak = 0;
	for (int f = 0; f < 80 * hz && s.forward > 1.0f; f++) {
		Step(s, p, in);
		if (s.gear < gear) { downshifts++; window = hz; }
		gear = s.gear;
		if (window > 0) { window--; if (-s.accelerationLong > peak) peak = -s.accelerationLong; }
	}
	Expect(downshifts >= 2, "coast downshifts", section, hz, (float)downshifts);
	Expect(peak < 2.5f, "coasting downshift decel m/s2", section, hz, peak);
}
//flooring it in top gear kicks down without the clutch dragging the car back
static void Kickdown(const char* section, int hz)
{
	Drivables::Config c; Parameters p = Load(section, c);
	unsigned n = GearCount(p);
	State s; Reset(s, p);
	FrameInput in = Input(p, c, hz, 0.7f);
	for (int f = 0; f < 60 * hz && s.gear < n; f++) Step(s, p, in);
	for (int f = 0; f < hz; f++) Step(s, p, in);
	float entry = s.forward;
	in.throttle = 0; in.positivePowerAllowed = false;
	for (int f = 0; f < 20 * hz && s.forward > entry - 8 / kMph; f++) Step(s, p, in);
	in.throttle = 1; in.positivePowerAllowed = true; in.driveDirection = 1;
	unsigned lowest = s.gear;
	float minDrive = 0;
	for (int f = 0; f < 3 * hz; f++) {
		Step(s, p, in);
		if (s.gear < lowest) lowest = s.gear;
		float drive = s.axleTorque / p.wheelRadiusR;
		if (drive < minDrive) minDrive = drive;
	}
	Expect(lowest < n, "kickdown happened", section, hz, (float)lowest);
	Expect(minDrive > -1000.0f, "kickdown drive force N", section, hz, minDrive);
}
//a rev-match that cannot finish still lets the clutch back in, a dead engine does not wait for one
static void Bounded(const char* section, int hz)
{
	Drivables::Config c; Parameters p = Load(section, c);
	for (int mode = 0; mode < 3; mode++) {
		State s; Cruise(s, p, 55, GearCount(p));
		FrameInput in = Input(p, c, hz, 0);
		if (mode == 1) in.engineOn = false;
		if (mode != 0) s.engineOmega = 0;
		BeginShift(s, 2, p.shiftDownTime, kShiftLowRPM, p.shiftCooldown);
		float closed = -1;
		for (int f = 0; f < 3 * hz && closed < 0; f++) {
			Step(s, p, in);
			if (s.shiftTimer <= 0 && s.clutch > 0.5f) closed = (f + 1) / (float)hz;
		}
		float limit = p.shiftDownTime + (mode == 1 ? 0.15f : 0.85f);
		Expect(closed > 0 && closed <= limit, mode == 1 ? "engine off clutch closes s" : "rev-match ends s",
			section, hz, closed);
	}
}
int main()
{
	const char* coast[] = { "Vehicle1", "Vehicle9", "Vehicle7", "Vehicle10", "Vehicle13" };
	const char* kick[] = { "Vehicle1", "Vehicle9", "Vehicle13" };
	for (int hz : { 30, 75, 144 }) {
		for (const char* section : coast) Coast(section, hz);
		for (const char* section : kick) Kickdown(section, hz);
		Bounded("Vehicle1", hz);
	}
	if (failures) { printf("downshift rev-match: %d checks failed\n", failures); return 1; }
	puts("downshift rev-match: coasting and kickdown downshifts close the clutch on matched revs, bounded at 30/75/144 Hz");
}
'''
with TemporaryDirectory(prefix='downshift-revmatch-') as tmp:
    cpp = Path(tmp)/'revmatch.cpp'; cpp.write_text(fixture); exe = Path(tmp)/'revmatch'
    subprocess.run(['g++', '-std=c++17', '-O2', '-I', str(root), '-include', 'tests/msvc_compat.h',
                    str(cpp), 'drivables/ProfileConfig.cpp', 'drivables/ConfigKeys.cpp', '-o', str(exe)],
                   cwd=root, check=True)
    subprocess.run([str(exe)], cwd=root, check=True)
