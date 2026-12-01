#pragma once

class TESObjectREFR;
namespace Drivables { struct Config; }

namespace Drivables::DamageVisuals
{
	struct ImpactAccess
	{
		Config* (*profile)(TESObjectREFR*);
		float (*healthFraction)(TESObjectREFR*);
	};

	bool PlayFlames(TESObjectREFR* vehicle, float duration);
	bool PlayWreckFlames(TESObjectREFR* vehicle);
	void StopFlames(TESObjectREFR* vehicle);
	void UpdateSmoke(TESObjectREFR* vehicle, bool enabled, float healthFraction,
		bool engineOn, UInt32 frame);
	void StopSmoke(TESObjectREFR* vehicle);
	void ForgetSmoke(UInt32 refID);
	void StopAllSmoke();
	void QueueFlames(UInt32 refID);
	void UpdatePendingFlames();
	void ResetPendingFlames();
	void Impact(TESObjectREFR* vehicle, const NiVector3& position, float strength,
		UInt32 frame, const ImpactAccess& access);
	void ClearEngine(TESObjectREFR* vehicle);
	void UpdateEngines(float dt, UInt32 frame);
	void ResetEngines();
}
