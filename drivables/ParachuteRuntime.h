#pragma once

namespace Drivables
{
	void ArmChuteFall(bool airborne, const char* why);
	void ClearChuteFall(const char* why, bool landing = false);
	void ClearChutePeak();
	void TumbleChuteFall();
	bool ChuteFallActive();
	bool ChuteCanopyOpen();
	bool ChuteStocked();
	bool ChuteCutAway();
	void ResetParachute();
	void UpdateParachute(float dt);
	void UpdateParachuteHUD(float dt);
	namespace ChuteInput { void Capture(OSInputGlobals* input); }
	namespace ParachuteHUD { void Hide(); }
}
