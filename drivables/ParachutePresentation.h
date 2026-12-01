#pragma once

namespace Drivables
{
	typedef void (*ChuteAnimOverrideFn)(const void* form, const char* path,
		bool firstPerson, bool enable, void* conditionScript, bool pollCondition);
	enum { kChuteAnimNone, kChuteAnimFreefall, kChuteAnimOpen, kChuteAnimHang,
		kChuteAnimCrouch, kChuteAnimFreefallFast, kChuteAnimDiveIn,
		kChuteAnimDiveOut, kChuteAnimTumble };
	inline constexpr const char* kChutePath = "Meshes\\drivables\\parachute\\parachute.nif";
	ChuteAnimOverrideFn GetChuteAnimOverride();
	const char* const* ChuteLandFiles(UInt32 variant);
	void BindChuteAnimations();
	void ChuteAnimFiles(UInt32 set, const char* const** files, UInt32* count);
	bool IsChuteLoopGroup(UInt32 group);
	hkVector4 ChuteVelocity(bhkCharacterController* controller);
	NiNode* PlayerSceneRoot(PlayerCharacter* pc);
	NiAVObject* FindCanopy(NiNode* root);
	void UpdateChuteWind(NiAVObject* canopy, float speed);
	const char* ChuteModelPath();
	void SpliceCanopy(PlayerCharacter* pc);
	void UnspliceCanopy();
}
