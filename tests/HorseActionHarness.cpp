#include <initializer_list>
#include "../drivables/HorseAction.h"

#include <cstdio>
#include <limits>

static int failures = 0;

static void Check(bool pass, const char* name)
{
	std::printf("%s %s\n", pass ? "PASS" : "FAIL", name);
	if (!pass) failures++;
}

int main()
{
	HorseAction::Spec rear = { 20, 1.733333f, 1.0f, false, false, true, false };
	HorseAction::State state;
	Check(!HorseAction::Start(state, 0, rear, false),
		"stationary rear requires ground support");
	Check(HorseAction::Start(state, 0, rear, true),
		"grounded rear latches");
	Check(HorseAction::Step(state, rear, true, false, true, false, 0.5f)
		== HorseAction::kWaiting && !state.started,
		"pair waits for both sequences");
	Check(HorseAction::Step(state, rear, true, true, true, false, 0.5f)
		== HorseAction::kPlaying && state.started && state.elapsed == 0.5f,
		"pair starts from the shared active edge");
	Check(HorseAction::Step(state, rear, true, true, true, false, 1.233332f)
		== HorseAction::kPlaying,
		"rear remains latched before its authored duration");
	Check(HorseAction::Step(state, rear, true, true, true, false, 0.000002f)
		== HorseAction::kComplete,
		"rear yields after its authored duration");

	HorseAction::Clear(state);
	HorseAction::Spec low = { 5, 1.0f, 1.0f, false, true, false, false };
	HorseAction::Spec high = { 10, 1.0f, 1.0f, false, false, false, false };
	Check(HorseAction::Start(state, 1, low, true)
		&& !HorseAction::CanStart(state, 2, low, true)
		&& HorseAction::CanStart(state, 2, high, true)
		&& !HorseAction::Start(state, 2, high, true),
		"replacement requires a higher priority and engine teardown");

	HorseAction::PairStart pair;
	for (bool horseFirst : {true, false}) {
		HorseAction::BeginPair(pair);
		for (unsigned tick = 0; tick < 70; ++tick)
			Check(HorseAction::StepPair(pair, horseFirst, !horseFirst, .016f, .08f, 13, true)
						== HorseAction::kPairWaiting
					&& pair.attempts == 1,
				"a queued partner spends no retries");
		Check(HorseAction::StepPair(pair, true, true, .016f) == HorseAction::kPairReady, "asynchronous pair joins");
		Check(HorseAction::StepPair(pair, false, false, .2f, .08f, 13, true) == HorseAction::kPairTimeout,
			"blocked pair keeps its deadline");
	}
	HorseAction::BeginPair(pair);
	Check(HorseAction::StepPair(pair, true, false, 0.01f)
		== HorseAction::kPairWaiting,
		"pair permits one update of start skew");
	Check(HorseAction::StepPair(pair, true, true, 0.01f)
		== HorseAction::kPairReady,
		"adjacent-frame starts can latch");

	HorseAction::BeginPair(pair);
	HorseAction::StepPair(pair, true, false, 0.01f);
	Check(HorseAction::StepPair(pair, true, false, 0.01f)
		== HorseAction::kPairRequest && pair.attempts == 2,
		"persistent one-sided start retries the whole pair");
	Check(HorseAction::StepPair(pair, true, true, 0.01f)
		== HorseAction::kPairReady,
		"a shared retry can latch");

	HorseAction::BeginPair(pair);
	HorseAction::PairResult pairResult = HorseAction::kPairWaiting;
	for (unsigned i = 0; i < 8 && pairResult != HorseAction::kPairTimeout; ++i) {
		pairResult = HorseAction::StepPair(pair, false, false, 0.25f);
	}
	Check(pairResult == HorseAction::kPairTimeout && pair.attempts == 4,
		"paired start retries are bounded");

	//non-jump pairs still start when both clips become ready at 0.60s
	HorseAction::BeginPair(pair);
	pairResult = HorseAction::kPairWaiting;
	for (unsigned i = 0; i < 6; ++i)
		pairResult = HorseAction::StepPair(pair, false, false, 0.10f);
	Check(pairResult != HorseAction::kPairTimeout
			&& HorseAction::StepPair(pair, true, true, 0.01f) == HorseAction::kPairReady,
		"non-jump pair still latches when clips become ready at 0.60s");

	//fast-gait jumps retry on 0.08s cadence while preserving the full start window
	HorseAction::BeginPair(pair, 0.08f);
	Check(HorseAction::StepPair(pair, false, false, 0.08f, 0.08f, 13u) == HorseAction::kPairRequest
			&& pair.attempts == 2,
		"fast-gait jump retries after 0.08s");
	for (unsigned i = 0; i < 6; ++i)
		pairResult = HorseAction::StepPair(pair, false, false, 0.08f, 0.08f, 13u);
	Check(pairResult != HorseAction::kPairTimeout
			&& HorseAction::StepPair(pair, true, true, 0.01f, 0.08f, 13u) == HorseAction::kPairReady,
		"fast-gait jump preserves start window past 0.60s");

	HorseAction::Clear(state);
	HorseAction::Spec jump = { 30, 3.0f, 1.0f, false, false, false, true };
	HorseAction::Start(state, 3, jump, true);
	HorseAction::Step(state, jump, true, true, false, true, 0.1f);
	Check(HorseAction::Step(state, jump, true, true, true, false, 0.1f)
		== HorseAction::kComplete,
		"landing event can finish a future paired action");

	HorseAction::Clear(state);
	HorseAction::Spec leap = { 30, 2.5f, 1.0f, false, false, false, true, 1.4f, true };
	HorseAction::Start(state, 4, leap, true);
	HorseAction::Step(state, leap, true, true, false, true, 0.4f);
	Check(HorseAction::Step(state, leap, true, true, true, false, 0.4f)
		== HorseAction::kPlaying
		&& HorseAction::Step(state, leap, true, true, true, false, 0.4f)
		== HorseAction::kPlaying,
		"a landing before the authored landing frame keeps the pair playing");
	Check(HorseAction::Step(state, leap, true, true, true, false, 0.4f)
		== HorseAction::kComplete,
		"a landing after the authored landing frame finishes the pair");

	HorseAction::Clear(state);
	HorseAction::Start(state, 0, rear, true);
	HorseAction::Step(state, rear, true, true, true, false, 0.1f);
	Check(HorseAction::Step(state, rear, true, true, false, true, 0.1f)
		== HorseAction::kAbort,
		"ground action aborts if support is lost");

	HorseAction::Clear(state);
	HorseAction::Start(state, 0, rear, true);
	Check(HorseAction::Step(state, rear, true, true, false, false, 0.1f)
		== HorseAction::kAbort,
		"ground action rejects an unsupported controller state");

	HorseAction::Clear(state);
	HorseAction::Start(state, 0, rear, true);
	float nan = std::numeric_limits<float>::quiet_NaN();
	HorseAction::Step(state, rear, true, true, true, false, nan);
	Check(state.elapsed == 0, "non-finite frame time cannot advance an action");
	return failures ? 1 : 0;
}
