#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameUI.h"
#include "CrashSite.h"
#include "WorldDistributionPolicy.h"
#include "OneBody.h"
#include "Log.h"

namespace Drivables::CrashSite {
	using namespace WorldDistributionPolicy;
	constexpr float kRetrySeconds = 30.0f;
	constexpr unsigned kRecoverTries = 2;
	static float s_wait;
	static unsigned s_centre, s_cursor;

	void Reset()
	{
		s_wait = 0;
		s_centre = s_cursor = 0;
	}

	void Update(TESObjectREFR* aircraft, TESObjectREFR* wreck, float dt)
	{
		s_wait -= dt;
		if (s_wait > 0) return;
		s_wait = 1.0f;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		if (!aircraft || !player || !player->parentCell || !ui || ui->currentMode != 1) return;
		if (aircraft->GetDisabled() || !aircraft->GetRefNiNode()
			|| !AtVertibirdCrash(aircraft->position.x, aircraft->position.y, aircraft->position.z)) return;
		float land = 0;
		bool moved = wreck && !AtCrashWreck(wreck->position.x, wreck->position.y, wreck->position.z);
		bool reshaped = OneBody::LandHeight(aircraft, kCrashPose[0], kCrashPose[1], &land) && !OnCrashLand(land);
		if (!moved && !reshaped) {
			s_centre = s_cursor = 0;
			return;
		}
		//one site a second: where the wreck stands, then the pad
		NiVector3 centre = s_centre ? NiVector3(kCrashPad[0], kCrashPad[1], kCrashPad[2])
			: moved                 ? wreck->position
									: NiVector3(kCrashPose[0], kCrashPose[1], kCrashPose[2]);
		NiVector3 site;
		if (!OneBody::LevelGroundNear(aircraft, centre, s_cursor, site)) {
			s_cursor = 0;
			if (++s_centre > 1) {
				s_centre = 0;
				s_wait = kRetrySeconds;
				Log("crash site: no level ground for %08X near the wreck or the pad", aircraft->refID);
			}
			return;
		}
		if (!OneBody::RecoverParkedAircraft(aircraft, site, true)) return;
		Log("crash site: %s, aircraft %08X stood at %.1f/%.1f/%.1f", moved ? "the wreck stands elsewhere" : "the land differs",
			aircraft->refID, aircraft->position.x, aircraft->position.y, aircraft->position.z);
		s_centre = s_cursor = 0;
	}

	bool Recover(TESObjectREFR* aircraft, bool commit, bool* onPad)
	{
		NiVector3 pad(kCrashPad[0], kCrashPad[1], kCrashPad[2]);
		bool stood = OneBody::RecoverParkedAircraft(aircraft, pad, commit);
		if (onPad) *onPad = stood;
		//the check and the commit walk the same ring, so they settle on the same site
		unsigned cursor = 1;
		NiVector3 site;
		for (unsigned tries = 0; !stood && tries < kRecoverTries && OneBody::LevelGroundNear(aircraft, pad, cursor, site); ++tries)
			stood = OneBody::RecoverParkedAircraft(aircraft, site, commit);
		return stood;
	}
}
