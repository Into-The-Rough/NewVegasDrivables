#pragma once

#include <map>

class TESObjectREFR;

struct NVSESerializationInterface;

namespace Drivables {
	struct Config;
	extern std::map<UInt32, UInt8> s_tyreStateMap;
	extern std::map<UInt32, UInt8> s_tyreLeakMap;
	UInt8* FindTyreBone(UInt8* root, const char* wheelName);
	struct TyreVisualBase {
		float z[6];
		UInt8 valid = 0;
	};
	extern std::map<UInt32, TyreVisualBase> s_tyreVisualBase;
	extern UInt32 s_tyreDbgDump;
	void SpawnSmokeEffect(TESObjectREFR* target);
	void QueueDeflateJob(UInt32 refID, UInt8 wheelNameIdx, bool leak = false);
	bool DeflateJobActive(UInt32 refID);
	void CancelDeflateJobs(UInt32 refID);
	void TryPopTyre(float chance);
	void ResetSkidMarks();
	void ResolveSkidTextureSet();
	void UpdateSkidMarks(TESObjectREFR* veh, const Config& c, float dt,
		UInt8* const* groundBody, UInt8* const* tandemBody,
		const int* tandemMaterial);
	void WheelFootprint(const Config& c, float& front, float& rear, float& rear2,
		float& half);
	//a hit under the profile's leak damage lets the air out slowly instead of bursting the tyre
	bool TyreHitCheck(TESObjectREFR* veh, const NiVector3& pos, float damage = 1000.0f);
	bool TyreRayHitCheck(TESObjectREFR* veh, const NiVector3& origin,
		const NiVector3& direction, float maxDistance = 0, float damage = 1000.0f);
	float BlowoutChance(const Config& c, float collisionSpeed, float landingDamage);
	void SaveTyres(NVSESerializationInterface* ser);
	void LoadTyres(NVSESerializationInterface* ser, unsigned version, unsigned length);
	void ProcessDeflateJobs(float dt);
	void ResetDynamicsTyreMemory();
}
