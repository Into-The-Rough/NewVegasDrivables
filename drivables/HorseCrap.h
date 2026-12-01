#pragma once

class TESObjectREFR;
struct NVSESerializationInterface;

namespace Drivables::HorseCrap
{
	void Init();
	void SetSaveCleanupReady(bool ready);
	bool Request(TESObjectREFR* horse);
	bool Busy(unsigned refID);
	void Update();
	void LoadRecord(NVSESerializationInterface* ser, unsigned version, unsigned length);
	void Reset();
}
