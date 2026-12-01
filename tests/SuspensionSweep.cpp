//sweeps ride frequency, travel and damping against a one-sided bump and reports what the
//sprung body does. the buggy went dead at 2.5/14, flipped at 2.5/22 and pitched violently
//at 1.5/30, so the point is to find the setting offline instead of one drive per guess
#include "../dynamics/DynamicsCore.h"

#include <cmath>
#include <cstdio>

using namespace DrivingDynamics;

static const float kUnits = 70.0f;

struct Outcome
{
	float peakPitchDeg = 0;
	float peakPitchRate = 0;
	float settleSeconds = 0;
	float peakHeave = 0;
	bool hitStop = false;
	bool unhealthy = false;
};

static void SetBuggy(Parameters& p, float freqHz, float travelUnits, float zeta)
{
	p.mass = 1200.0f;
	p.frontDistance = 127.75f / kUnits;
	p.rearDistance = 80.0f / kUnits;
	p.halfTrack = 73.0f / kUnits;
	p.inertiaScale = 1.45f;
	p.rideFrequencyHz = freqHz;
	p.rideDampingRatio = zeta;
	p.springTravelF = travelUnits / kUnits;
	p.springTravelR = travelUnits / kUnits;
}

//drops a step of compression into the front axle only, which is the asymmetric input that
//throws pitch. the rear stays at rest so the moment is unopposed, the worst honest case
static Outcome BumpFrontAxle(const Parameters& p, float bumpMetres, int hz)
{
	const float step = 1.0f / hz;
	State s;
	FrameInput in;
	in.sprungMeasured = true;
	for (int w = 0; w < kPatchCount; w++) {
		in.supported[w] = true;
		s.patch[w].supported = true;
		in.springDeflection[w] = 0;
		in.springDeflectionRate[w] = 0;
	}
	//settle at rest so sprungRest is learned before the bump lands
	for (int i = 0; i < hz * 2; i++) AdvanceSprungBody(s, p, in, step);

	Outcome o;
	float prevPitch = s.sprungPitch;
	int quietFrames = 0;
	const int total = hz * 3;
	for (int i = 0; i < total; i++) {
		float t = i * step;
		//quarter-second ramp in and back out, a kerb rather than a cliff
		float shape = t < 0.25f ? (t / 0.25f) : (t < 0.5f ? (1.0f - (t - 0.25f) / 0.25f) : 0.0f);
		for (int w = 0; w < 2; w++) {
			float d = bumpMetres * shape;
			in.springDeflectionRate[w] = (d - in.springDeflection[w]) / step;
			in.springDeflection[w] = d;
		}
		AdvanceSprungBody(s, p, in, step);
		if (!s.sprungValid) { o.unhealthy = true; break; }

		float pitchDeg = s.sprungPitch * 57.29578f;
		float rate = (s.sprungPitch - prevPitch) / step * 57.29578f;
		prevPitch = s.sprungPitch;
		if (std::fabs(pitchDeg) > std::fabs(o.peakPitchDeg)) o.peakPitchDeg = pitchDeg;
		if (std::fabs(rate) > std::fabs(o.peakPitchRate)) o.peakPitchRate = rate;
		if (std::fabs(s.sprungHeave) > std::fabs(o.peakHeave)) o.peakHeave = s.sprungHeave;

		//the model turns the stop on past 85% of travel, which is where harshness lives
		for (int w = 0; w < 2; w++) {
			float px = p.frontDistance;
			float bodyZ = s.sprungHeave + px * s.sprungPitch;
			if (in.springDeflection[w] - s.sprungRest[w] - bodyZ > p.springTravelF * 0.85f)
				o.hitStop = true;
		}
		if (t > 0.5f) {
			if (std::fabs(pitchDeg) < 0.5f) { if (++quietFrames >= hz / 10) { o.settleSeconds = t - 0.5f; break; } }
			else quietFrames = 0;
		}
	}
	if (o.settleSeconds == 0 && !o.unhealthy) o.settleSeconds = 2.5f;
	return o;
}

int main()
{
	const float freqs[] = { 1.5f, 1.8f, 2.0f, 2.2f, 2.5f };
	const float travels[] = { 14.0f, 18.0f, 22.0f, 26.0f, 30.0f };
	const float zetas[] = { 0.35f, 0.45f, 0.55f, 0.70f };
	const float bump = 0.12f;

	printf("buggy 1200kg, front-axle bump %.0f mm, 75 Hz\n", bump * 1000.0f);
	printf("%5s %7s %6s | %9s %10s %8s %8s %s\n",
		"freq", "travel", "zeta", "peakPitch", "peakRate", "settle", "heave", "stop");

	for (float f : freqs)
		for (float tr : travels)
			for (float z : zetas) {
				Parameters p;
				SetBuggy(p, f, tr, z);
				Outcome o = BumpFrontAxle(p, bump, 75);
				printf("%5.1f %7.0f %6.2f | %8.1fd %9.0f/s %7.2fs %7.3fm %s%s\n",
					f, tr, z, o.peakPitchDeg, o.peakPitchRate, o.settleSeconds,
					o.peakHeave, o.hitStop ? "STOP" : "-", o.unhealthy ? " UNHEALTHY" : "");
			}
	return 0;
}
