#pragma once
#include "dynamics/RaceDynamite.h"

class Actor;
class Explosion;
class NiNode;
struct NiVector3;
struct NVSESerializationInterface;

namespace Drivables::Dynamite
{
	void ReloadSettings(const char* path);
	void Start(const RaceCore::Track& track, unsigned world, unsigned pickupBase, unsigned litBase, unsigned projectileBase);
	void Stop(bool worldReset=false);
	void Update(const RaceCore::Track& track, const RaceDynamite::Rider* riders, unsigned count, float now, float dt);
	void CaptureInput(bool allowed);
	void Paused();
	bool Running();
	bool Busy(unsigned actor);
	bool ArmPose(unsigned actor, RaceCore::Point& offset, float& weight);
	void Posed(unsigned actor, NiNode* hand);
	bool Lane(unsigned vehicle, const RaceCore::Track& track, const RaceCore::Car* traffic,
		unsigned count, float now, float& target);
	void Hud(char* text, unsigned capacity);
	void ApplyExplosion(Explosion* explosion, void(__thiscall* original)(Explosion*));
	bool BlastBlocked(Explosion* explosion, unsigned vehicle);
	bool InitHooks();
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length);
	void Cleanup();
}
