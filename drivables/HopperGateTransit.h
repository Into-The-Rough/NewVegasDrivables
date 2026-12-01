#pragma once

struct NVSESerializationInterface;

namespace Drivables::HopperGateTransit
{
	bool TryActivate(UInt32 vehicleID, UInt32 crosshairID, bool settled);
	bool Active();
	unsigned Generation();
	void Update(float dt, bool playable);
	void Finish();
	void Reset(const char* reason);
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length);
	void OnPostLoad(bool succeeded);
}
