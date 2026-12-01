#pragma once

struct NVSESerializationInterface;
class TESObjectREFR;

namespace Drivables::HitchingRails
{
	void Update(float dt, bool gameplay);
	void Reset();
	void PrepareLoad();
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length);
	const char* RailName(TESObjectREFR* rail);
}
