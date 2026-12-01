#pragma once
#include <cstdint>

namespace Drivables::Hints {
	struct Inputs;
}

namespace Drivables::HorseIntroduction {
	void Update(const Hints::Inputs& inputs, float dt);
	void CommandsUsed();
	bool Pending();
	const char* Open();
	bool Active();
	enum class Reason : uint8_t {
		Acknowledged,
		Postponed,
		Interrupted
	};
	void Dismiss(Reason reason);
	void StableRegistered();
}
