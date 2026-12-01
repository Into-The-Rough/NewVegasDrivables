#include "../dynamics/CarTransitionPlayback.h"
#include "../drivables/DoorAnimation.h"
#include <cfloat>
#include <cstdio>
#include <initializer_list>
#include <limits>

static int s_failures = 0;
static void Check(bool ok, const char* what)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok) s_failures++;
}

int main()
{
	using namespace CarTransitionPlayback;
	State state;
	state.Begin(false, true);
	Check(state.Rate() == 1, "ordinary entry starts at normal speed");
	Check(!state.Update(false, true) && state.Rate() == 1,
		"holding the initial activation press cannot hurry the clip");
	Check(!state.Update(false, false), "releasing E only rearms it");
	Check(state.Update(false, true) && state.Rate() == 1.5f,
		"a fresh E press switches the current clip to 1.5x");
	Check(!state.Update(false, true) && !state.Update(false, false) && state.Rate() == 1.5f,
		"fast stays latched after release without repeated requests");
	Check(!state.Update(false, true) && state.Rate() == 1.5f,
		"another E press cannot compound or toggle the rate");
	state.Begin(false, false);
	Check(state.Rate() == 1, "the next transition resets manual hurry");
	state.Begin(true, true);
	Check(state.Rate() == 1.5f, "combat starts fast even with activation held");
	Check(!state.Update(false, false) && state.Rate() == 1.5f,
		"combat ending cannot slow a partly played transition");
	state.Begin(false, false);
	Check(state.Update(true, false) && state.Rate() == 1.5f,
		"combat beginning mid-animation accelerates it");
	state = State();
	Check(state.Rate() == 1 && !state.Update(false, true),
		"session reset cannot inherit fast speed or a held key edge");

	const float nan = std::numeric_limits<float>::quiet_NaN();
	Check(!SeatTransferReached(nan,true) && !SeatTransferReached(-FLT_MAX,false),
		"unavailable animation samples cannot trigger boarding");
	Check(!SeatTransferReached(1.64f,true) && SeatTransferReached(1.65f,true),
		"get-in cue follows the sampled drop onto the seat");
	Check(!SeatTransferReached(.89f,false) && SeatTransferReached(.90f,false),
		"get-out cue follows the sampled lift from the seat");
	for(float rate:{1.f,1.5f}) {
		Check(!SeatTransferReached((1.65f/rate-.01f)*rate,true)
			&& SeatTransferReached((1.65f/rate+.01f)*rate,true),
			"seat cue follows normal and accelerated animation time");
	}
	Check(!ReachedEnd(-FLT_MAX, 0, 3), "unsampled engine sentinel is not completion");
	Check(!ReachedEnd(nan, 0, 3) && !ReachedEnd(3, nan, 3) && !ReachedEnd(3, 0, nan),
		"invalid sampled times cannot release the player");
	Check(!ReachedEnd(3, 3, 3) && !ReachedEnd(3, 4, 3), "invalid clip bounds cannot finish");
	Check(!ReachedEnd(2.999f, 0, 3) && ReachedEnd(3, 0, 3),
		"release waits for the sampled final frame, not a shortened wall timer");

	for (int hz : {30, 60, 144}) {
		for (int mode = 0; mode < 3; mode++) {
			state.Begin(mode == 1, false);
			float sample = 0, clock = 0, camera = 0;
			const float dt = 1.0f / hz;
			bool continuous = true, doors = true;
			int frames = 0;
			while (!ReachedEnd(sample, 0, 3) && frames < hz * 4) {
				float before = sample;
				state.Update(false, mode == 2 && frames >= hz);
				//ida 0xa30970: weightedLastTime += frequency * (clock - lastTime)
				float delta = dt * state.Rate();
				sample = std::fmin(3.0f, sample + delta);
				camera = std::fmin(3.0f, camera + delta);
				clock += dt;
				frames++;
				continuous = continuous && sample >= before && sample <= before + delta + 0.00001f
					&& std::fabs(camera - sample) < 0.00001f;
				for (bool mounting : {false, true}) {
					float open = Drivables::DoorAnimation::ClipOpenFraction(sample, mounting);
					doors = doors && std::isfinite(open) && open >= 0 && open <= 1;
				}
			}
			float expected = mode == 0 ? 3 : mode == 1 ? 2 : 1 + 2 / 1.5f;
			Check(std::fabs(clock - expected) <= dt + 0.0001f && continuous && doors,
				"normal/combat/mid-clip hurry stays continuous at 30/60/144 Hz");
		}
	}
	std::printf("car transition playback: %s\n", s_failures ? "FAIL" : "PASS");
	return s_failures ? 1 : 0;
}
