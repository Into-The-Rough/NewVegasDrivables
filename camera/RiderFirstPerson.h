#pragma once

class NiAVObject;
class PlayerCharacter;
struct NiVector3;

namespace Drivables::RiderFirstPerson
{
	struct FirstPersonBone
	{
		NiAVObject* node = nullptr;
		float scale = 1;
	};
	constexpr float kFirstPersonHiddenScale = 0.001f;
	void SetFirstPersonBone(FirstPersonBone& bone, NiAVObject* node, bool hidden);
	//the scale a bone has when no first-person hide is on it
	float VisibleScale(const NiAVObject* node);
	bool EyePosition(const NiAVObject* head, const NiAVObject* body, float yaw, NiVector3& out);
	bool CameraPosition(PlayerCharacter* pc, NiVector3& out);
	bool BodyEyePosition(PlayerCharacter* pc, NiVector3& out);
	void Apply(PlayerCharacter* pc, bool enabled);
	bool Hidden();
	void Reset();
}
