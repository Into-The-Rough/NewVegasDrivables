#include "TrafficFrustration.h"
#include <cmath>

namespace Drivables::TrafficFrustration {
	bool Equal(const Identity& a, const Identity& b)
	{
		return a.reference == b.reference && a.generation == b.generation && a.serial == b.serial;
	}

	void Reset(State& state)
	{
		uint64_t serial = state.serial + 1;
		state = {};
		state.serial = serial ? serial : 1;
	}

	static void EndAttempt(State& state, bool failure)
	{
		if (failure && state.failures < kFailedAttempts) ++state.failures;
		state.active = {};
		state.quiet = 0;
		state.retry = kRetryDelay;
		state.allowed = false;
	}

	Decision Update(State& state, const Input& input, float dt)
	{
		Decision out;
		if (!input.queueFront || !input.blocked || !input.requester.reference || !input.blocker.reference
			|| input.requester.reference == input.blocker.reference) {
			out.cancel = state.active;
			Reset(state);
			return out;
		}
		if (!Equal(state.requester, input.requester) || !Equal(state.blocker, input.blocker)) {
			out.cancel = state.active;
			Reset(state);
			state.requester = input.requester;
			state.blocker = input.blocker;
		}
		state.allowed = false;
		if (input.paused) return out;
		if (!std::isfinite(dt) || dt <= 0) return out;
		state.retry = std::fmax(0.0f, state.retry - dt);
		if (state.active.kind != Attempt::None) {
			state.quiet = input.progress ? 0 : state.quiet + dt;
			bool failed = state.quiet >= kAttemptQuiet;
			if (!input.eligible || failed) {
				out.cancel = state.active;
				EndAttempt(state, failed && input.eligible);
			}
		}
		out.frustrated = state.failures >= kFailedAttempts;
		if (out.frustrated && !state.alerted) {
			state.alerted = true;
			out.alert = true;
		}
		state.allowed = input.eligible && state.retry <= 0 && state.active.kind == Attempt::None
			&& !out.cancel.serial;
		out.requestYield = state.allowed && !out.frustrated;
		out.alternate = state.failures == 1;
		out.active = state.active;
		return out;
	}

	Ticket BeginAttempt(State& state, Attempt attempt)
	{
		if (!state.allowed || attempt == Attempt::None) return {};
		if (state.failures >= kFailedAttempts) return {};
		if (++state.serial == 0) ++state.serial;
		state.active = {state.requester, state.blocker, state.serial, attempt};
		state.quiet = 0;
		state.allowed = false;
		return state.active;
	}

	bool FinishAttempt(State& state, const Ticket& ticket, Result result)
	{
		if (!ticket.serial || ticket.serial != state.active.serial || ticket.kind != state.active.kind
			|| !Equal(ticket.requester, state.requester) || !Equal(ticket.blocker, state.blocker)) return false;
		if (result == Result::Cleared) Reset(state);
		else if (result != Result::Failed) EndAttempt(state, false);
		else if (state.quiet >= kAttemptQuiet) EndAttempt(state, true);
		return true;
	}
}
