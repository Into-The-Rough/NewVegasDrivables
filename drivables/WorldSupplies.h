#pragma once

struct NVSESerializationInterface;

namespace Drivables { struct Config; }

namespace Drivables::WorldSupplies
{
	void Init(const Config& config);
	void Update(const Config& config, float dt);
	void BeginLoad();
	void OnPostLoad(bool succeeded);
	void Reset();
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length);
}
