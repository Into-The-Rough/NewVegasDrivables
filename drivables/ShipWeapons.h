#pragma once

class TESObjectREFR;
class TESObjectWEAP;
class Actor;
class Projectile;
struct NiVector3;

namespace ShipWeapons
{
	constexpr UInt32 kFlightCount = 16;
	struct Shot { UInt32 refID = 0; UInt32 serial = 0; };
	struct FlightVector { float x = 0, y = 0, z = 0; };
	struct LaunchOptions
	{
		bool payload = true, overrideOrigin = false;
		FlightVector origin;
		float speed = 0;	//absolute launch speed in game units/s, 0 keeps the native speed
	};
	struct FlightTelemetry
	{
		Shot shot;
		UInt32 sourceID = 0, targetID = 0;
		FlightVector position, direction, target;
		float estimatedSeconds = 0;
		bool active = false, guided = false, lofted = false, estimateValid = false, impacted = false;
	};
	void InitHooks();
	void SetSpawnAvailable(bool available);
	void SetContactAvailable(bool available);
	Shot Fire(TESObjectREFR* source, Actor* attacker, TESObjectWEAP* weapon, const float* direction,
		bool missile, UInt32 targetID = 0, const LaunchOptions& options = {});
	void* BeginSpawn(TESObjectREFR* source, TESObjectWEAP* weapon,
		float& yaw, float& pitch, float& spreadYaw, float& spreadPitch,
		float& x, float& y, float& z, UInt32& node);
	void EndSpawn(void* capture, Projectile* projectile);
	UInt32 ImpactSerial(Projectile* projectile);
	bool IgnoreLaunchContact(UInt32 serial, Projectile* projectile, TESObjectREFR* hit);
	void NoteImpact(UInt32 serial, UInt32 hitID, const NiVector3& position,
		UInt32 material, bool accepted);
	bool Position(Shot shot, NiVector3& position);
	bool Telemetry(UInt32 sourceID, FlightTelemetry& result, Shot selected = {});
	bool TargetPoint(UInt32 targetID, NiVector3& position);
	bool TakeImpactCue(UInt32 sourceID);
	//a live guided flight locked on this target, its position and estimated seconds to impact
	bool Inbound(UInt32 targetID, NiVector3* position, float* seconds);
	//flares: guided flights on this target may transfer to the decoy point for a while
	void Decoy(UInt32 targetID, const NiVector3& position, float seconds, float chance);
	//a blast nearer the live flare than this hull is the flare's, the hull it decoyed for is spared
	bool FlareAbsorbs(const NiVector3& blast, UInt32 hullID);
	void Update(float dt);
	void Reset(const char* reason);
}
