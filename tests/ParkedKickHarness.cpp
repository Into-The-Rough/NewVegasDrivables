#include "../drivables/ParkedKick.h"
#include <cassert>
#include <cstdio>
#include <limits>

static float Run(ParkedKick::State& s, float seconds, float* peakPitch = nullptr,
	float* peakRoll = nullptr)
{
	float t = 0;
	while (t < seconds) {
		ParkedKick::Update(s, 1.0f / 60.0f);
		if (peakPitch && s.pitch < *peakPitch) *peakPitch = s.pitch;
		if (peakRoll && s.roll < *peakRoll) *peakRoll = s.roll;
		t += 1.0f / 60.0f;
	}
	return t;
}

int main()
{
	using ParkedKick::State;
	State idle;
	assert(!ParkedKick::Active(idle));
	assert(!ParkedKick::Update(idle, 0.016f));

	//a full strength hit on the nose dips it a couple of degrees and settles inside two seconds
	State nose;
	ParkedKick::Hit(nose, 150.0f, 0, 1.0f, 150.0f, 70.0f);
	assert(nose.pitchRate < 0 && nose.rollRate == 0);
	float peakPitch = 0, peakRoll = 0;
	Run(nose, 0.5f, &peakPitch, &peakRoll);
	assert(peakPitch < -0.03f && peakPitch > -0.08f);
	assert(peakRoll == 0);
	Run(nose, 1.5f);
	assert(!ParkedKick::Active(nose) && nose.pitch == 0 && nose.pitchRate == 0);

	//a side hit rolls the body away from the shooter, a weak round barely moves it
	State side;
	ParkedKick::Hit(side, 0, 70.0f, 0.3f, 150.0f, 70.0f);
	assert(side.rollRate < 0 && side.pitchRate == 0);
	float sidePeak = 0;
	Run(side, 0.5f, nullptr, &sidePeak);
	assert(sidePeak < -0.008f && sidePeak > -0.03f);

	//repeated hits accumulate but never past the rate cap or the angle cap
	State hammered;
	for (int i = 0; i < 40; i++)
		ParkedKick::Hit(hammered, 150.0f, 70.0f, 1.0f, 150.0f, 70.0f);
	assert(hammered.pitchRate == -ParkedKick::kMaxRate);
	assert(hammered.rollRate == -ParkedKick::kMaxRate);
	float capPitch = 0;
	Run(hammered, 0.3f, &capPitch);
	assert(capPitch >= -ParkedKick::kMaxAngle);

	//bad inputs are ignored, a huge frame is clamped rather than exploding the spring
	State guarded;
	ParkedKick::Hit(guarded, std::numeric_limits<float>::quiet_NaN(), 0, 1.0f, 150.0f, 70.0f);
	ParkedKick::Hit(guarded, 10.0f, 0, 0, 150.0f, 70.0f);
	ParkedKick::Hit(guarded, 10.0f, 0, 1.0f, 0, 70.0f);
	assert(!ParkedKick::Active(guarded));
	ParkedKick::Hit(guarded, 150.0f, 0, 1.0f, 150.0f, 70.0f);
	assert(ParkedKick::Update(guarded, 5.0f));
	assert(std::fabs(guarded.pitch) <= ParkedKick::kMaxAngle);
	assert(ParkedKick::Update(guarded, std::numeric_limits<float>::quiet_NaN()));
	std::puts("parked kick passed");
}
