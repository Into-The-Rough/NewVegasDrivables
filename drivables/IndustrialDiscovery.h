#pragma once
#include "Config.h"

class TESObjectREFR;
struct NVSESerializationInterface;

namespace Drivables::IndustrialDiscovery
{
	void Bind(UInt8 builtin, UInt8 long15, UInt8 patch);
	bool Activate(TESObjectREFR* target, TESObjectREFR* activator);
	void Update(const Config& config);
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length);
	void PrepareLoad();
	void OnWorldReset(bool loadingSave);
	void OnPostLoad(bool succeeded);
	void ClearPersistent(bool loadingSave);
}
