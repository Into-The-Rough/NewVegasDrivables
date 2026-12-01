#pragma once

namespace Drivables::CompanionHoldPolicy {
	struct Facts {
		bool actor = false, dead = false, teammate = false, originKept = false, playerDead = false, seated = false;
	};
	enum class Step {
		Release,
		Wait,
		Install
	};

	struct Verdict {
		Step step;
		const char* why;
	};

	//a seated passenger waits for the ride to let it out, anything ending the trip or the companionship lets go
	constexpr Verdict Decide(const Facts& f)
	{
		if (!f.actor) return {Step::Release, "actor gone"};
		if (f.dead) return {Step::Release, "dead"};
		if (!f.teammate) return {Step::Release, "no longer a teammate"};
		if (f.playerDead) return {Step::Release, "player dead"};
		if (!f.originKept) return {Step::Release, "trip over"};
		return {f.seated ? Step::Wait : Step::Install, ""};
	}
}
