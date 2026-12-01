#include "../audio/TyreAudioState.h"

#include <cmath>
#include <cstdio>
#include <limits>

static int failures = 0;

static void Check(bool okay, const char* name)
{
	printf("%s %s\n", okay ? "PASS" : "FAIL", name);
	if (!okay) failures++;
}

static TyreAudio::Output Settle(TyreAudio::State& state, const TyreAudio::Input& input)
{
	TyreAudio::Output output;
	for (int frame = 0; frame < 120; frame++) output = TyreAudio::Step(state, input);
	return output;
}

static float Linear(float db)
{
	return db <= -60.0f ? 0 : std::pow(10.0f, db / 20.0f);
}

int main()
{
	using namespace TyreAudio;
	Check(SelectBank(true, false, 300.0f, 0, kNone) == kMotorcycle,
		"motorcycle gets the narrow tyre bank");
	Check(SelectBank(false, false, 6000.0f, 0, kNone) == kTruck,
		"heavy vehicle gets the truck bank");
	Check(SelectBank(false, true, 42000.0f, 0, kNone) == kTracked,
		"tracked running gear gets the track bank whatever it weighs");
	Bank first = SelectBank(false, false, 1500.0f, 1, kNone);
	Bank second = SelectBank(false, false, 1500.0f, 1, first);
	Check(first == kPassengerA && second == kPassengerB,
		"passenger bank avoids an immediate repeat");

	State state;
	Begin(state, kPassengerA, 17);
	Input input;
	input.dt = 1.0f / 60.0f;
	input.active = true;
	input.roadDb = -18.0f;
	input.speed = 2.0f;
	auto entry = Step(state, input);
	Check(entry.slowDb < -60.0f && entry.detailDb < -60.0f, "rolling enters from silence");
	auto slow = Settle(state, input);
	Check(slow.slowDb > -19.0f && slow.fastDb < -60.0f && std::fabs(slow.detailDb + 21.0f) < 0.01f,
		"slow road speed uses slow and detail layers");
	input.speed = 25.0f;
	auto fast = Settle(state, input);
	Check(fast.fastDb > -19.0f && fast.slowDb < -60.0f,
		"high road speed uses the fast layer");
	input.speed = 11.0f;
	auto blend = Settle(state, input);
	float slowPower = std::pow(10.0f, (blend.slowDb - input.roadDb) / 10.0f);
	float fastPower = std::pow(10.0f, (blend.fastDb - input.roadDb) / 10.0f);
	Check(std::fabs(slowPower + fastPower - 1.0f) < 0.001f,
		"speed crossfade keeps constant power");

	input.hardSlipKW = 4.0f;
	auto hardStart = Step(state, input);
	unsigned firstTake = hardStart.hardTake;
	Check(hardStart.startHard && state.hardEpisode,
		"hard skid starts once at the slip edge");
	Check(!Step(state, input).startHard, "held skid does not restart");
	input.hardSlipKW = 0;
	bool hardStopped = false;
	for (int frame = 0; frame < 180 && !hardStopped; frame++)
		hardStopped = Step(state, input).stopHard;
	Check(hardStopped && !state.hardEpisode, "hard skid fades before stopping");
	input.hardSlipKW = 4.0f;
	auto hardAgain = Step(state, input);
	Check(hardAgain.startHard && hardAgain.hardTake != firstTake,
		"successive hard skids alternate takes");

	Settle(state, input);
	input.active = false;
	auto lifted = Step(state, input);
	float worstStep = 0;
	TyreAudio::State air;
	Begin(air, kPassengerA, 5);
	input.active = true;
	input.hardSlipKW = 4.0f;
	TyreAudio::Output last = Settle(air, input);
	input.active = false;
	bool stopped = false, silentAtStop = false;
	for (int frame = 0; frame < 120 && !stopped; frame++) {
		TyreAudio::Output now = Step(air, input);
		float drop = Linear(last.detailDb) - Linear(now.detailDb);
		if (drop > worstStep) worstStep = drop;
		if (now.stopHard) {
			stopped = true;
			silentAtStop = last.hardSkidDb <= -60.0f;
		}
		last = now;
	}
	Check(lifted.slowDb > -60.0f && !lifted.stopHard && worstStep < 0.25f,
		"leaving the ground fades the rolling layers instead of muting them");
	Check(stopped && silentAtStop && last.slowDb <= -100.0f && last.detailDb <= -100.0f,
		"a skid in progress fades out and stops only once silent");
	input.hardSlipKW = 0;

	TyreAudio::State surface;
	Begin(surface, kPassengerA, 9);
	input.active = true;
	input.speed = 11.0f;
	input.roadDb = -12.0f;
	Settle(surface, input);
	BeginSurfaceSwap(surface, false);
	auto swapStart = Step(surface, input);
	bool incomingSilent = swapStart.slowDb <= -60.0f && swapStart.detailDb <= -60.0f;
	bool powerHeld = true, retired = false, outgoingSilent = false;
	TyreAudio::Output swapLast = swapStart;
	for (int frame = 0; frame < 60 && !retired; frame++) {
		TyreAudio::Output now = Step(surface, input);
		if (now.retireOutgoing) {
			retired = true;
			outgoingSilent = swapLast.detailOutDb <= -60.0f && swapLast.slowOutDb <= -60.0f;
			break;
		}
		float power = Linear(now.detailDb) * Linear(now.detailDb) + Linear(now.detailOutDb) * Linear(now.detailOutDb);
		float settled = Linear(input.roadDb - 3.0f) * Linear(input.roadDb - 3.0f);
		if (std::fabs(power / settled - 1.0f) > 0.02f) powerHeld = false;
		swapLast = now;
	}
	Check(incomingSilent && powerHeld && retired && outgoingSilent,
		"surface change crossfades at constant power and retires the old loops after a silent frame");
	Settle(surface, input);
	BeginSurfaceSwap(surface, false);
	for (int frame = 0; frame < 3; frame++) Step(surface, input);
	float before = surface.surfaceBlend;
	BeginSurfaceSwap(surface, true);
	Check(std::fabs(surface.surfaceBlend - (1.0f - before)) < 0.0001f && surface.surfaceFading,
		"a surface change back mid-fade reverses the crossfade");

	input.dt = std::numeric_limits<float>::quiet_NaN();
	input.speed = std::numeric_limits<float>::infinity();
	input.roadDb = std::numeric_limits<float>::quiet_NaN();
	auto invalid = Step(state, input);
	Check(std::isfinite(invalid.slowDb) && std::isfinite(invalid.hardSkidDb),
		"invalid input remains finite");

	printf("%s\n", failures ? "HARNESS FAIL" : "HARNESS PASS");
	return failures ? 1 : 0;
}
