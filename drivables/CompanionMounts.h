#pragma once

class TESObjectREFR;
struct NVSESerializationInterface;

namespace Drivables::CompanionMounts
{
	struct FollowTarget
	{
		float x = 0, y = 0;
		float velX = 0, velY = 0;
		bool valid = false;
		bool trail = false;
	};

	void Begin(TESObjectREFR* playerHorse);
	void Dismount(unsigned tetherPostRefID = 0);
	void End(bool graceful = true);
	void LeaderUntethered(unsigned horseRefID, unsigned postRefID);
	void Update(float dt);
	void BeforeSave();
	void ReleaseForTravel();
	void GatherBeforeBegin();
	void Save(NVSESerializationInterface* ser);
	void PrepareLoad();
	bool Load(NVSESerializationInterface* ser, unsigned version, unsigned length);
	void OnPostLoad(bool succeeded);
	void OnWorldReset();
	bool GetFollowTarget(float side, float back, FollowTarget& target);
	//a horse a companion rides or will ride
	bool OwnsHorse(unsigned horseRefID);
}
