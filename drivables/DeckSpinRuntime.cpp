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
#include "drivables/DeckGrindRuntime.h"
#include "drivables/DeckSpinRuntime.h"
#include "drivables/DeckSlopeRuntime.h"
#include "drivables/DeckTricksRuntime.h"
#include "drivables/RideControls.h"
#include "drivables/Hints.h"
#include "drivables/Log.h"
#include "dynamics/DeckSpin.h"
#include <cmath>

namespace Drivables::DeckSpinRuntime {
	static DeckSpin::State s_state;

	void Update(float dt)
	{
		//other banks step through here between the player's frames
		if (s_cur != &s_playerSession) return;
		if (!s_cfg.deckPropulsion || !HkActive() || !s_driving || s_aiDriving || s_cur->passiveMotion || s_mountPhase
			|| s_cur->flightAuthority || s_rollover || s_hkRollover.active || s_impactBailoutPending || s_balanceBailoutPending) {
			s_state = DeckSpin::State();
			return;
		}
		DeckSpin::Input in;
		in.steer = (RideControls::Held(RideControls::Action::MoveRight) ? 1.0f : 0.0f)
			- (RideControls::Held(RideControls::Action::MoveLeft) ? 1.0f : 0.0f);
		in.dt = dt;
		//a rail has the board, its spin ends there as on the ground. a board turning round on a ramp is turned already
		in.aloft = DeckAir::Aloft() && !DeckGrindRuntime::Active() && !DeckSlopeRuntime::Turning();
		float before = s_state.angle - s_state.origin;
		DeckSpin::Output out = DeckSpin::Advance(s_state, in);
		if (!out.landed) return;
		if (out.halves) {
			DeckTricksRuntime::Spun(out.halves);
			Hints::Used("deck.spin");
		}
		if (std::fabs(before) > 0.2f)
			Log("deck spin: down after %.0f deg, %u half turns, swinging on %.0f deg, riding %s", before * 57.2958f, out.halves,
				(s_state.target - s_state.angle) * 57.2958f, DeckSpin::Switched(s_state) ? "switch" : "the right way round");
	}

	float Yaw() { return s_state.angle; }

	bool Switch() { return DeckSpin::Switched(s_state); }

	float Stance() { return std::cos(s_state.angle); }

	void Reset() { s_state = DeckSpin::State(); }
}
