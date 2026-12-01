#include "internal/prefix.h"
#include "nvse/PluginAPI.h"
#include "internal/havok.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/CoreState.h"
#include "drivables/HavokPhysics.h"
#include "drivables/DeckAir.h"
#include "drivables/DeckGrabRuntime.h"
#include "drivables/DeckGrindRuntime.h"
#include "drivables/DeckTricksRuntime.h"
#include "drivables/Hints.h"
#include "dynamics/DeckGrab.h"

namespace Drivables::DeckGrabRuntime {
	static DeckGrab::State s_state;
	static bool s_held = false;

	void Update(float dt, bool key)
	{
		//other banks step through here between the player's frames
		if (s_cur != &s_playerSession) return;
		if (!s_cfg.deckPropulsion || !HkActive() || !s_driving || s_aiDriving || s_cur->passiveMotion || s_mountPhase
			|| s_cur->flightAuthority || s_rollover || s_hkRollover.active || s_impactBailoutPending || s_balanceBailoutPending) {
			s_state = DeckGrab::State();
			s_held = false;
			return;
		}
		DeckGrab::Input in;
		in.key = key;
		in.dt = dt;
		//a rail has the board, a grab ends there as on the ground
		in.aloft = DeckAir::Aloft() && !DeckGrindRuntime::Active();
		in.flipping = s_cur->deckRide.flipTime > 0;
		bool held = DeckGrab::Advance(s_state, in).held;
		if (held && !s_held) Hints::Used("deck.grab");
		s_held = held;
		DeckTricksRuntime::Grab(dt, held);
	}

	float Reach() { return s_state.reach; }

	void Reset() { s_state = DeckGrab::State(); }
}
