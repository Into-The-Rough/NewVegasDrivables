#pragma once
#include <cstdint>

class TESObjectREFR;
class NiAVObject;
struct NVSESerializationInterface;
namespace Drivables { struct Config; }

namespace Drivables::RestingVehicle
{
	struct BumpedSupport
	{
		float compression[4] = {}, rate[4] = {};
		unsigned valid = 0;
		std::uintptr_t root = 0;
		std::uintptr_t body = 0;
		float quiet = 0, speed = 0, angularSpeed = 0, normalImpulse = 0, brakeImpulse = 0;
		unsigned grounded = 0;
		bool applied = false;
	};
	bool SupportBumped(TESObjectREFR* vehicle, const Config& config, BumpedSupport& state, float dt);
	bool RetainBumpedPose(TESObjectREFR* vehicle, const Config& config);
	enum class SettleResult { Deferred, Settled, Unsupported, Unchanged };
	bool Eligible(const Config& config);
	float Droop(const Config& config, int wheel);
	bool SettleParked(TESObjectREFR* vehicle, const Config& config, SettleResult* result = nullptr,
		bool recoverDatum = false);
	bool CaptureParked(TESObjectREFR* vehicle);
	struct MountPose
	{
		NiAVObject* root = nullptr;
		unsigned count = 0;
		float travel[6] = {};
		float leanX = 0, leanY = 0, leanZ = 0, lift = 0;
	};
	bool ReadMountPose(TESObjectREFR* vehicle, const Config& config, MountPose& result);
	void Reset();
	void Forget(unsigned id);
	void Save(const NVSESerializationInterface* ser);
	void Load(const NVSESerializationInterface* ser, unsigned version, unsigned length);
}
