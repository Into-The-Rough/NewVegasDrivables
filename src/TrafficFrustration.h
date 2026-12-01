#pragma once
#include <cstdint>

namespace Drivables::TrafficFrustration {
	constexpr uint8_t kFailedAttempts = 2;
	constexpr float kAttemptQuiet = 1.5f, kRetryDelay = .5f;

	struct Identity {
		uint32_t reference = 0, generation = 0, serial = 0;
	};

	enum class Attempt : uint8_t {
		None,
		MoveAside
	};
	enum class Result : uint8_t {
		Failed,
		Deferred,
		Interrupted,
		Cleared
	};

	struct Ticket {
		Identity requester, blocker;
		uint64_t serial = 0;
		Attempt kind = Attempt::None;
	};

	struct State {
		Identity requester, blocker;
		Ticket active;
		uint64_t serial = 0;
		float quiet = 0, retry = 0;
		uint8_t failures = 0;
		bool alerted = false, allowed = false;
	};

	struct Input {
		Identity requester, blocker;
		bool queueFront = false, blocked = false, eligible = false;
		bool progress = false, paused = false;
	};

	struct Decision {
		Ticket active, cancel;
		bool requestYield = false, alternate = false, frustrated = false, alert = false;
	};

	bool Equal(const Identity& a, const Identity& b);
	void Reset(State& state);
	Decision Update(State& state, const Input& input, float dt);
	//call only after the native movement is admitted
	Ticket BeginAttempt(State& state, Attempt attempt);
	bool FinishAttempt(State& state, const Ticket& ticket, Result result);
}
