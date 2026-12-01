"""A full-throttle kickdown is only taken when it leaves the car faster than staying in gear would."""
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
static int failures = 0, kickdowns = 0;
static void Expect(bool ok, const char* what, const char* section, int hz, unsigned gear, float mph, float value)
{
	if (ok) return;
	failures++;
	printf("FAIL %s %d Hz gear %u at %.0f mph: %s (%.2f)\n", section, hz, gear, mph, what, value);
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
	float rpm = RoadCoupledRPM(v, p.wheelRadiusR, TransmissionRatioForGear(p, gear));
	s.engineOmega = RPMToOmega(rpm > p.engineIdleRPM ? rpm : p.engineIdleRPM);
	for (int w = 0; w < kPatchCount; w++) s.patch[w].wheelOmega = v / (w < 2 ? p.wheelRadiusF : p.wheelRadiusR);
}
static FrameInput Floor(const Parameters& p, const Drivables::Config& c, int hz, float pitch)
{
	FrameInput in; in.dt = 1.0f / hz;
	in.integrate = in.drivetrain = in.engineOn = in.positivePowerAllowed = true;
	in.throttle = 1; in.driveDirection = 1;
	in.gradeAcceleration = RoadPitchGradeAcceleration(pitch);
	in.normalAcceleration = 9.81f * std::cos(pitch);
	SetSupport(in, p, c.gripHard);
	return in;
}
//held: a frame that would start a downshift is replayed with the box refusing to shift
static void Step(State& s, const Parameters& p, FrameInput& in, bool held)
{
	in.loadTargetLong = s.contactAccelerationLong;
	in.loadTargetLat = s.contactAccelerationLat;
	State before = s;
	assert(StepFrame(s, p, in));
	if (held && s.shiftTimer > 0 && s.pendingGear < before.pendingGear) {
		s = before;
		s.shiftCooldown = in.dt + 0.001f;
		assert(StepFrame(s, p, in));
	}
	assert(s.nanCount == 0);
}
//every stamp the box answers with a kickdown is ahead of the same car held in gear, and stays down a while
static void Payback(const char* section, int hz)
{
	Drivables::Config c; Parameters p = Load(section, c);
	unsigned n = GearCount(p);
	float top = c.topSpeed / 70.0f * kMph;
	for (unsigned gear = 2; gear <= n; gear++) {
		float ratio = TransmissionRatioForGear(p, gear);
		float low = RPMToOmega(p.shiftDownRPM) * p.wheelRadiusR / ratio * kMph;
		float high = RPMToOmega(p.engineMaxRPM) * p.wheelRadiusR / ratio * kMph * 0.95f;
		if (high > top) high = top;
		for (float mph = std::ceil(low); mph <= high; mph += 1) {
			State s; Cruise(s, p, mph, gear);
			FrameInput in = Floor(p, c, hz, 0);
			float down = -1, back = -1, compare = 3.0f;
			for (int f = 0; f < 8 * hz; f++) {
				float t = f / (float)hz;
				bool shifting = s.shiftTimer > 0;
				Step(s, p, in, false);
				if (!shifting && s.shiftTimer > 0) {
					if (down < 0 && s.pendingGear < gear) down = t;
					else if (down >= 0 && back < 0 && s.pendingGear == gear) back = t;
				}
				if (back >= 0) { compare = back + p.shiftUpTime + 0.5f; break; }
				if (down < 0 && t > 1.0f) break;
			}
			if (down < 0) continue;
			kickdowns++;
			if (back >= 0) Expect(back - down >= 0.8f, "back in the starting gear after s", section, hz, gear, mph, back - down);
			float kicked = 0, kept = 0;
			for (int held = 0; held < 2; held++) {
				State r; Cruise(r, p, mph, gear);
				FrameInput run = Floor(p, c, hz, 0);
				int frames = (int)(compare * hz + 0.5f);
				for (int f = 0; f < frames; f++) Step(r, p, run, held != 0);
				(held ? kept : kicked) = r.forward;
			}
			Expect(kicked >= kept - 0.05f, "kickdown behind staying in gear by mph", section, hz, gear, mph, (kept - kicked) * kMph);
		}
	}
}
static unsigned Lowest(const char* section, int hz, unsigned gear, float mph, float pitch, bool stamp, float seconds, float* at)
{
	Drivables::Config c; Parameters p = Load(section, c);
	State s; Cruise(s, p, mph, gear);
	if (!stamp) { s.kickdownArmed = false; s.previousThrottle = 1; }
	FrameInput in = Floor(p, c, hz, pitch);
	unsigned lowest = gear;
	for (int f = 0; f < (int)(seconds * hz); f++) {
		Step(s, p, in, false);
		if (s.pendingGear < lowest) { lowest = s.pendingGear; *at = s.forward * kMph; }
	}
	return lowest;
}
int main()
{
	const char* cars[] = { "Vehicle1", "Vehicle2", "Vehicle7", "Vehicle9", "Vehicle10", "Vehicle13", "Vehicle14",
		"Vehicle16", "Vehicle34", "Vehicle43", "Vehicle44", "Vehicle57", "Vehicle58" };
	for (int hz : { 30, 75, 144 }) {
		for (const char* section : cars) Payback(section, hz);
		float at = 0;
		Expect(Lowest("Vehicle13", hz, 3, 15, 0, true, 0.5f, &at) == 2, "3rd at 15 mph stamp changes down", "Vehicle13", hz, 3, 15, 0);
		Expect(Lowest("Vehicle13", hz, 4, 38, 0.16f, true, 0.5f, &at) == 3, "4th at 38 mph up a 16% grade stamp changes down", "Vehicle13", hz, 4, 38, 0);
		at = 0;
		Expect(Lowest("Vehicle13", hz, 4, 45, 0.16f, false, 15, &at) < 4 && at > 25, "4th lugging up a 16% grade changes down", "Vehicle13", hz, 4, 45, at);
		at = 0;
		Expect(Lowest("Vehicle7", hz, 3, 40, 0.14f, false, 15, &at) < 3 && at > 20, "3rd lugging up a 14% grade changes down", "Vehicle7", hz, 3, 40, at);
	}
	if (failures || kickdowns < 50) { printf("kickdown payback: %d checks failed, %d kickdowns seen\n", failures, kickdowns); return 1; }
	printf("kickdown payback: %d kickdowns all ahead of staying in gear and held at least 0.8 s, climbs still change down at 30/75/144 Hz\n", kickdowns);
}
'''
with TemporaryDirectory(prefix='kickdown-payback-') as tmp:
    cpp = Path(tmp)/'payback.cpp'; cpp.write_text(fixture); exe = Path(tmp)/'payback'
    subprocess.run(['g++', '-std=c++17', '-O2', '-I', str(root), '-include', 'tests/msvc_compat.h',
                    str(cpp), 'drivables/ProfileConfig.cpp', 'drivables/ConfigKeys.cpp', '-o', str(exe)],
                   cwd=root, check=True)
    subprocess.run([str(exe)], cwd=root, check=True)
