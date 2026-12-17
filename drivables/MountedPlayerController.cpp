#include "nvse/GameObjects.h"
#include "internal/havok.h"
#include "MountedPlayerController.h"
#include "HorseResumeTrace.h"
#include "ActorAnimationApi.h"
#include "ActorVelocity.h"
#include "ParachuteRuntime.h"
#include "Log.h"
#include <cmath>

namespace Drivables::MountedPlayerController
{
	static bool s_owned = false;
	static bool s_reassertLogged = false;
	static float s_savedGravityMult = 1.0f;

	void Log(const char* phase, PlayerCharacter* pc)
	{
		if (!pc) {
			::Log("playerctrl: %s no player", phase);
			return;
		}
		bhkCharacterController* cc = (bhkCharacterController*)GetCharCtrl(pc);
		if (!cc) {
			::Log("playerctrl: %s ref %08X z %.1f no controller owned %u",
				phase, pc->refID, pc->position.z, s_owned ? 1 : 0);
			return;
		}
		hkpCharacterProxy* proxy = (hkpCharacterProxy*)cc->refObject;
		::Log("playerctrl: %s ref %08X z/start %.1f/%.1f support %u gravity %.3f fall %.3f ccV %.2f/%.2f/%.2f proxyV %.2f/%.2f/%.2f cc/proxy %p/%p owned %u",
			phase, pc->refID, pc->position.z, cc->startingHeight,
			cc->surfaceInfo.supportedState, cc->gravityMult, cc->fallTimeElapsed,
			cc->velocity.x, cc->velocity.y, cc->velocity.z,
			proxy ? proxy->velocity.x : 0, proxy ? proxy->velocity.y : 0,
			proxy ? proxy->velocity.z : 0, cc, proxy,
			s_owned ? 1 : 0);
	}

	void Hold(PlayerCharacter* pc, const char* phase)
	{
		if (!pc) return;
		bhkCharacterController* cc = (bhkCharacterController*)GetCharCtrl(pc);
		if (!cc) {
			if (phase) Log(phase, pc);
			return;
		}
#if defined(DRIVABLES_BUILD_MODE) && DRIVABLES_BUILD_MODE == 0
		HorseResumeTrace::Controller(pc->refID, cc);
#endif
		if (!s_owned) {
			Log("acquire-pre", pc);
			s_savedGravityMult = std::isfinite(cc->gravityMult)
				? cc->gravityMult : 1.0f;
			s_owned = true;
			s_reassertLogged = false;
		}
		else if (cc->gravityMult != 0) {
			if (!s_reassertLogged) {
				Log("gravity-reassert-pre", pc);
				s_reassertLogged = true;
			}
			if (std::isfinite(cc->gravityMult))
				s_savedGravityMult = cc->gravityMult;
		}
		cc->gravityMult = 0;
		ClearWalkerVelocity(pc);
		ResetFallTime(pc, (UInt8*)cc);
		ClearChutePeak();
		if (phase) Log(phase, pc);
	}

	void Restore(PlayerCharacter* pc, const char* phase)
	{
		Log("release-pre", pc);
		bhkCharacterController* cc = pc
			? (bhkCharacterController*)GetCharCtrl(pc) : nullptr;
		if (cc && s_owned)
			cc->gravityMult = s_savedGravityMult;
		if (pc) {
			ClearWalkerVelocity(pc);
			ResetFallTime(pc, (UInt8*)cc);
		}
		s_owned = false;
		s_reassertLogged = false;
		s_savedGravityMult = 1.0f;
		ClearChutePeak();
		Log(phase, pc);
	}

	bool Owned() { return s_owned; }
}
