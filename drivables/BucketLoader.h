#pragma once
#include "BucketLoaderPolicy.h"

class TESObjectREFR;
struct NVSESerializationInterface;
struct NiTransform;

namespace Drivables::BucketLoader
{
	bool Supports(TESObjectREFR* vehicle);
	void Track(TESObjectREFR* vehicle);
	bool Toggle(TESObjectREFR* vehicle, bool powered, const char** error = nullptr);
	void SetInput(UInt32 vehicleID, const Input& input, bool powered);
	void Stop(UInt32 vehicleID);
	bool Working(UInt32 vehicleID);
	bool Stowing(UInt32 vehicleID);
	bool BlocksDriving(UInt32 vehicleID);
	bool Obstructed(UInt32 vehicleID);
	float CabinYaw(UInt32 vehicleID);
	bool SeatPose(TESObjectREFR* vehicle, NiTransform& world, bool camera = false);
	void Update(float dt);
	void Forget(UInt32 vehicleID);
	void Reset();
	void PrepareLoad();
	void OnWorldReset(bool loadingSave);
	void OnPostLoad(bool succeeded);
	void ClearPersistent(bool loadingSave);
	void Save(NVSESerializationInterface* serialization);
	void Load(NVSESerializationInterface* serialization, unsigned version, unsigned length);
}
