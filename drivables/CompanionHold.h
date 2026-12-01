#pragma once

struct NVSESerializationInterface;

//companions present when a trip away starts stay hidden at its origin until the player is back
namespace Drivables::CompanionHold {
	void Begin(unsigned long origin, const char* reason);
	//installs every waiting hold now, before the player is moved
	void Settle();
	void Release(unsigned long origin, const char* reason);
	void End(const char* reason);
	void Update(float dt);
	void Reset();
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, unsigned long version, unsigned long length);
}
