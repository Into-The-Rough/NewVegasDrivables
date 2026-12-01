#pragma once
#include "../audio/LoopApi.h"

namespace Drivables
{
	bool ChutePlayerDriving();
	bool ChutePlayerMounting();
	bool ChuteSupplyEnabled();
	bool ChuteDriveCameraPinned();
	bool ChuteSaveReady();
	bool ChuteAiDriver(UInt32 refID);
	void ReturnChuteCamera(float chase, float vanity, float shoulder);
	UInt32 DrivablesFrame();
	float ShapePadAxis(float raw);
	bool KeyHeld(UInt32 scanCode);
	bool IsRegisteredVehicleActor(TESObjectREFR* ref);
	void MoveToRef(TESObjectREFR* ref, TESObjectREFR* target, float x, float y, float z);
	void PlayOneShotVol(const char* file, float volume, const NiVector3* at);
	void CornerMessage(const char* message);
	struct GroundProbePolicy;
	struct GroundContactTrace;
	bool ProbeGroundSelected(float x, float y, float z, UInt32 filterInfo,
		float* outZ, int* outMaterial, TESForm** outBaseForm,
		TESObjectREFR* ignoreA, TESObjectREFR* ignoreB, UInt32* outOwnerRefID,
		UInt8** outHkBody, NiVector3* outNormal, GroundContactTrace* outTrace,
		const GroundProbePolicy* policy);
}
