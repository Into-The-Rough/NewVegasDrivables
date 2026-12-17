#include "dynamics/GliderDynamics.h"
#include "dynamics/ThermalField.h"
#include <cassert>
#include <cmath>
#include <cstdio>

static void StepMany(GliderDynamics::State& s, const GliderDynamics::Params& p, GliderDynamics::Input in, float seconds)
{
	const float dt = 1.0f / 60.0f;
	int steps = (int)std::round(seconds / dt);
	for (int i = 0; i < steps; ++i) {
		in.dt = dt;
		in.heading = s.heading;
		in.measuredX = s.vx;
		in.measuredY = s.vy;
		in.measuredZ = s.vz;
		GliderDynamics::Step(s, p, in);
		in.launchPressed = false;
	}
}

int main()
{
	GliderDynamics::Params p;
	assert(GliderDynamics::Valid(p));

	//1. ThermalField landmarks, midday solar peak, ground fade, cloudbase cap, sink ring
	ThermalField::Sample heliosNoon = ThermalField::Evaluate(40500.0f, -35500.0f, 1500.0f, 13.5f, 0, 0, 0);
	ThermalField::Sample heliosNight = ThermalField::Evaluate(40500.0f, -35500.0f, 1500.0f, 2.0f, 0, 0, 0);
	ThermalField::Sample heliosGround = ThermalField::Evaluate(40500.0f, -35500.0f, 10.0f, 13.5f, 0, 0, 0);
	ThermalField::Sample heliosHigh = ThermalField::Evaluate(40500.0f, -35500.0f, 28000.0f, 13.5f, 0, 0, 0);
	assert(heliosNoon.liftMS > 5.0f && heliosNoon.coreShare > 0.8f);
	assert(heliosNoon.liftMS > heliosNight.liftMS * 1.5f);
	assert(heliosGround.liftMS == 0.0f);
	assert(heliosHigh.liftMS == 0.0f);
	//nearest thermal anywhere in the desert is close enough to hunt
	ThermalField::Sample desert = ThermalField::Evaluate(-28000.0f, -42000.0f, 1200.0f, 13.5f, 0, 0, 0);
	assert(desert.nearestDist < 9000.0f);
	std::printf("thermal helios noon: %+.2f m/s (night %+.2f), desert nearest: %.0f m\n",
		heliosNoon.liftMS, heliosNight.liftMS, desert.nearestDist / 70.0f);

	//2. Holding Space on flat ground lifts cleanly into full soaring altitude (> 8 m)
	GliderDynamics::State s;
	GliderDynamics::Begin(s, 0, false, NAN);
	assert(std::isfinite(s.airspeed) && s.airspeed == 0);
	GliderDynamics::Begin(s, 0, true, INFINITY);
	assert(std::isfinite(s.vy) && s.airspeed > 0);
	GliderDynamics::Begin(s, 0.0f, false, 0.0f);
	assert(s.grounded);
	GliderDynamics::Input in;
	in.launch = true;
	in.launchPressed = true;
	in.gapValid = false; //let Step integrate height
	in.grounded = true;
	StepMany(s, p, in, 2.2f);
	std::printf("space launch 2.2s: gap=%.0f (%.1f m) ias=%.1f m/s vz=%+.2f m/s\n",
		s.gap, s.gap / 70.0f, s.airspeed, s.vz);
	assert(!s.grounded && s.gap > 560.0f && s.vz > 1.2f && s.airspeed >= p.launchSpeed);

	const float launchHeight = s.gap;
	in.grounded = false;
	StepMany(s, p, in, 5.0f);
	assert(s.vz > 0 && s.gap > launchHeight && s.launchBoostTime == 0);
	in.launch = false;
	in.launchPressed = true;
	StepMany(s, p, in, 0.5f);
	assert(s.vz < 0 && s.launchBoostTime == 0);
	in.launchPressed = false;
	in.grounded = true;
	in.gapValid = true;
	in.gap = 0;
	StepMany(s, p, in, 0.5f);
	assert(s.grounded && s.vz == 0);
	in.launchPressed = false;
	in.launch = true;
	in.gapValid = false;
	StepMany(s, p, in, 2.2f);
	assert(!s.grounded && s.gap > 560 && s.vz > 1.2f);

	//3. Cliff drop auto-takeoff when ground falls away
	GliderDynamics::Begin(s, 0.0f, false, 2.0f);
	in = GliderDynamics::Input();
	in.gapValid = true;
	in.gap = 240.0f;
	in.grounded = false;
	StepMany(s, p, in, 0.5f);
	assert(!s.grounded && s.airspeed >= p.launchSpeed);

	//4. Calm-air cruise glide matches ~17.5:1 soaring polar
	GliderDynamics::Begin(s, 0.0f, true, p.trimSpeed);
	in = GliderDynamics::Input();
	in.gapValid = true;
	in.gap = 4000.0f;
	StepMany(s, p, in, 4.0f);
	float ld = s.airspeed / (-s.vz);
	assert(s.vz < -0.5f && s.vz > -1.2f);
	assert(ld > 13.0f && ld < 22.0f);
	std::printf("calm cruise: ias=%.2f m/s sink=%.2f m/s L/D=%.1f\n", s.airspeed, -s.vz, ld);

	//5. Zero-jitter S-hold stability test: holding Back for 5s settles smoothly with NO stall oscillation
	in.pitchInput = -1.0f;
	StepMany(s, p, in, 2.0f);
	float maxPitchDelta = 0.0f, maxVzDelta = 0.0f;
	for (int i = 0; i < 180; ++i) {
		float prevPitch = s.pitch, prevVz = s.vz;
		in.dt = 1.0f / 60.0f;
		in.heading = s.heading;
		in.measuredX = s.vx;
		in.measuredY = s.vy;
		in.measuredZ = s.vz;
		GliderDynamics::Step(s, p, in);
		maxPitchDelta = std::fmax(maxPitchDelta, std::fabs(s.pitch - prevPitch));
		maxVzDelta = std::fmax(maxVzDelta, std::fabs(s.vz - prevVz));
		assert(!s.stalled);
	}
	assert(maxPitchDelta < 0.01f && maxVzDelta < 0.1f);
	assert(std::fabs(s.airspeed - p.minSpeed) < 0.5f && s.vz > -0.8f);
	std::printf("S-hold 5s steady: ias=%.2f vz=%+.2f max_dpitch=%.4f max_dvz=%.4f\n",
		s.airspeed, s.vz, maxPitchDelta, maxVzDelta);

	//6. Pull in (W) accelerates into fast dive; pull back (S) zooms smoothly into positive climb
	in.pitchInput = 1.0f;
	StepMany(s, p, in, 3.0f);
	float diveSpeed = s.airspeed;
	assert(diveSpeed > 23.0f && s.pitch > 0.15f);
	in.pitchInput = -1.0f;
	StepMany(s, p, in, 0.7f);
	std::printf("dive=%.1f m/s -> flare ias=%.1f vz=%+.2f m/s pitch=%.2f\n", diveSpeed, s.airspeed, s.vz, s.pitch);
	assert(s.vz > 0.2f && s.pitch < 0.0f);

	//7. Coordinated bank turn: rollInput > 0 drops starboard wing (bank > 0) and turns clockwise (yawRate > 0)
	GliderDynamics::Begin(s, 0.0f, true, p.trimSpeed);
	in = GliderDynamics::Input();
	in.gapValid = true;
	in.gap = 4000.0f;
	in.rollInput = 1.0f;
	StepMany(s, p, in, 1.5f);
	assert(s.bank > 0.55f && s.yawRate > 0.35f && s.heading > 0.45f);
	std::printf("right bank: bank=%.2f rad yawRate=%+.2f rad/s heading=%.2f\n", s.bank, s.yawRate, s.heading);

	//8. Circling inside Helios thermal climbs steadily
	in.rollInput = 0.5f;
	in.thermalLift = heliosNoon.liftMS;
	in.thermalCore = heliosNoon.coreShare;
	StepMany(s, p, in, 4.0f);
	assert(s.vz > 3.0f && s.vario > 2.5f);
	std::printf("thermal climb: vz=%+.2f m/s vario=%+.2f m/s\n", s.vz, s.vario);

	//9. Airbrake steepens descent cleanly
	in.rollInput = 0.0f;
	in.thermalLift = 0.0f;
	in.thermalCore = 0.0f;
	in.brake = true;
	StepMany(s, p, in, 2.5f);
	assert(s.vz < -4.0f && !s.stalled);

	//10. Damaged sail degrades glide
	float sinkGood = GliderDynamics::PolarSink(p, p.trimSpeed, 1.0f);
	float sinkTorn = GliderDynamics::PolarSink(p, p.trimSpeed, 0.3f);
	assert(sinkTorn > sinkGood * 1.7f);

	//11. INI key parsing & validation
	GliderDynamics::Params parsed;
	assert(GliderDynamics::ApplyKey(parsed, "fGliderBestGlide", "18.0"));
	assert(std::fabs(parsed.bestGlide - 18.0f) < 1e-4f);
	assert(GliderDynamics::Valid(parsed));
	assert(!GliderDynamics::ApplyKey(parsed, "fGliderUnknown", "1.0"));

	std::printf("GliderDynamicsHarness: PASS\n");
	return 0;
}
