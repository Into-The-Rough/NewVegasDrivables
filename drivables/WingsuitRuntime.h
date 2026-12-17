#pragma once

class OSInputGlobals;
class PlayerCharacter;
struct NiVector3;

namespace Drivables::WingsuitRuntime {
	constexpr UInt32 kWingsuitBaseLow = 0x000E77;

	void CaptureInput(OSInputGlobals* input);
	void Update(float dt);
	void UpdateHUD(float dt);
	void HideHUD();
	void Reset();
	bool Active();
	bool Equipped();
	bool FirstPersonView(PlayerCharacter* pc);
	bool HasFirstPersonOverride();
	void PrepareFirstPersonBody(PlayerCharacter* pc);
	bool FirstPersonCamera(PlayerCharacter* pc, NiVector3& outEye, float& outRoll);
	void ApplyFirstPersonVisibility(PlayerCharacter* pc);
	void EndFirstPersonView(PlayerCharacter* pc);
}
