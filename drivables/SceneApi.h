#pragma once
#include "../dynamics/HavokUnits.h"

namespace Drivables
{
	constexpr UInt32 kAddr_GetActorFilterInfo = 0x931ED0;		//thiscall(actor, UInt32* out), group in HIWORD
	constexpr UInt32 kAddr_MatrixFromEuler = 0xA59540;

	constexpr UInt32 kAddr_InternString = 0xA5B690;				//cdecl(char*), refcount 8 bytes before text

	constexpr UInt32 kAddr_NiNodeSetLocalTranslate = 0x440460;	//thiscall(node, NiVector3*)

	constexpr UInt32 kAddr_MakeZRotation = 0x4A0C90;			//NiMatrix3::MakeZRotation, thiscall(NiMatrix3*, float)
	constexpr UInt32 kAddr_NiNodeCreate = 0xA5F030; //cdecl, fresh empty NiNode

	constexpr UInt32 kAddr_PlaceAtMe = 0x5C4B30;				//cdecl(atRef, form, count, dist, dir, health)
	typedef void (__cdecl* MoveToFn)(TESObjectREFR*, TESObjectREFR*, float, float, float);
	//sdk deletereference lives in the unlinked gameobjects.cpp, preserve its native removal queue for created refs only
	inline void DeleteTemporaryReference(TESObjectREFR* ref)
	{
		if (!ref || (ref->refID >> 24) != 0xFF) return;
		ref->UpdateDeleted(true);
		ref->SetAltered(true);
		ref->Set3D(nullptr, false);
		TESObjectREFR* queued = ref;
		((void(__thiscall*)(void*, TESObjectREFR**))0x5AE3D0)(
			(void*)0x11CACB8, &queued);
	}
	extern const MoveToFn MoveToRefRaw;
	void SetNodeScale(UInt8* root, const char* name, float scale);
	void SetNodeAxisRot(UInt8* root, const char* name, int axis, float angle);
	constexpr float kGameUnitsPerHavok = HavokUnits::kGameUnitsPerPosition;
	typedef TESForm* (__cdecl* LookupFormFn)(UInt32);
	extern const LookupFormFn LookupForm;
	typedef UInt32 (__thiscall* SetAngleFn)(TESObjectREFR*, float, float, float);
	extern const SetAngleFn SetAngleZ;
	constexpr UInt32 kAddr_RefrDisable = 0x574400;				//TESObjectREFR::Disable
	constexpr UInt32 kAddr_GetObjectByName = 0x4AAE30;
	constexpr UInt32 kAddr_MatrixMultiply = 0x43F8D0;
	constexpr UInt32 kAddr_SetLocationOnReference = 0x575830;	//thiscall(ref, NiVector3*)
	constexpr UInt32 kAddr_SetAngleOnReference = 0x575700;		//thiscall(ref, x, y, z)
	UInt8* FindWheelNode(UInt8* root, const char* name);
	inline constexpr const char* kWheelNames6[6] = {
		"WheelFL", "WheelFR", "WheelRL", "WheelRR", "WheelR2L", "WheelR2R"
	};
	UInt8* SpliceNode(UInt8* root, const char* boneName, const char* ownName);
	UInt8* SpliceNodeAbove(NiAVObject* target, const char* ownName);
	//every seat system shares one pivot above Bip01 NonAccum, the knock walk 0xC81C50 loses NonAccum two levels down
	inline constexpr const char* kRiderPivotName = "##DrvRiderBody";
	float RestZ(UInt8* node, const char* name);
	UInt8* NodeWheel(UInt8* root, const char* name, float spinAng, float travel);
	void UpdateSceneObject(UInt8* object);
	void AddWorldUpOffset(UInt8* node, float offset);
	NiVector3 WorldDeltaToLocal(NiAVObject* parent, const NiVector3& delta);
	UInt8* GetVehicleNode(TESObjectREFR* veh);
	UInt8* NodeLean(UInt8* root, float pitch, float roll, float zOff,
		float fwdOff = 0, float latOff = 0);
	void ApplyChassisLeanImpl(TESObjectREFR* veh, float pitch, float roll, float zOff);
	TESObjectREFR* SceneNodeGetParentRef(UInt8* node);
	TESObjectREFR* HkWorldObjGetParentRef(UInt8* hkObj);
	NiVector3 SceneWorldAngles(const NiMatrix33& matrix);
	void BreakBodyHeadlamps(UInt32 refID, UInt8 mask);
	void RefreshBodyHeadlamps(UInt32 refID);
}
