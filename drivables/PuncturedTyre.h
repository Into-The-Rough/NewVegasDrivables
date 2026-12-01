#pragma once

class NiAVObject;
class NiNode;
struct NiVector3;
class TESObjectREFR;

namespace Drivables { struct Config; }

namespace Drivables::PuncturedTyre
{
	NiNode* Find(NiAVObject* wheel);
	NiNode* FindOnVehicle(NiAVObject* root, int wheel = 0);
	NiNode* FindTruckRig(NiAVObject* root);
	float Drop(NiNode* rig, float flat);
	//the rigged tyre's measured half width, for a profile that gives none
	float HalfWidth(NiNode* rig);
	float SupportRadius(NiAVObject* wheel, float radius, float flat);
	bool WheelRest(NiAVObject* wheel, float& z);
	float CurrentDrop(NiAVObject* wheel);
	bool SettleParked(TESObjectREFR* vehicle, const Config& config);
	float Contact(NiNode* rig, float flat, const NiVector3& point, const NiVector3& normal);
	bool Blend(NiNode* rig, float flat, float contact, const NiVector3& normal, float dt);
	void ApplyParked(TESObjectREFR* vehicle, NiNode* rig, float flat, int wheel = 0);
	void UpdateParked(float dt);
	void ResetParked();
	bool Apply(NiNode* rig, float flat, float contact, const NiVector3& normal);
}
