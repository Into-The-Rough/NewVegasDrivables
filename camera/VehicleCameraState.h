#pragma once

namespace VehicleCamera
{
	enum ExitReason
	{
		kNormalExit,
		kWorldReset,
		kDeath
	};

	struct RestorePolicy
	{
		bool restoreRotation;
		bool deferFirstPerson;
		bool restoreThirdPerson;
	};

	struct PlayerNodeVisibility
	{
		bool worldHidden;
		bool firstPersonHidden;
	};

	inline bool CancelTransitionOnStop(bool playerSession, unsigned mountPhase)
	{
		return playerSession && mountPhase != 2;
	}

	inline RestorePolicy PolicyFor(ExitReason reason, bool forcedThird, bool wasThird)
	{
		if (reason != kNormalExit) return { false, false, false };
		return { true, forcedThird && !wasThird, forcedThird && wasThird };
	}

	inline const char* ExitReasonName(ExitReason reason)
	{
		switch (reason) {
		case kNormalExit: return "normal";
		case kWorldReset: return "world-reset";
		case kDeath: return "death";
		default: return "unknown";
		}
	}

	inline bool RevealPlayerAfterTransition(unsigned completedPhase,
		bool controlsHeld, bool driving)
	{
		return (completedPhase == 2 && controlsHeld)
			|| (completedPhase == 1 && !driving);
	}

	inline PlayerNodeVisibility PlayerVisibilityFor(bool transitionCulled,
		bool thirdPerson)
	{
		if (transitionCulled) return { true, true };
		return { !thirdPerson, thirdPerson };
	}
}
