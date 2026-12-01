#pragma once

class TESObjectREFR;
struct NiVector3;

//flir view for the flight shell: the world through a cold desaturated image
//space modifier, every warm body drawn through the engine's vats highlight
//list, and a missile lock on whatever hostile the reticle holds
namespace ThermalView
{
	void Init();
	bool Active();
	const char* ModeLabel();
	void UpdateAudio(bool allowed, float realDt);
	void Toggle(TESObjectREFR* veh);
	void UpdateSensor(TESObjectREFR* veh, float dt);
	void Off(const char* why);
	//aim is the reticle direction from the gun muzzle, unit length when valid
	void Update(TESObjectREFR* veh, const float* aim, bool aimValid, float dt);
	UInt32 LockTargetID();
	//the gun lead circle is on the hud this frame
	bool LeadPipShown();
	//a shot from the ship washes the picture white for a moment
	void NoteFire(float strength);
	//unit direction from the muzzle to the locked target, false with no lock
	bool LockAim(TESObjectREFR* veh, float* outDir);
	//screen fraction from the top left, false behind the camera
	bool WorldToScreen(const NiVector3& p, float* outX, float* outY);
	//screen fraction from the top left off the edges as well, a point behind mirrored through the camera so its side holds
	bool WorldToView(const NiVector3& p, float* outX, float* outY, bool* ahead);
}
