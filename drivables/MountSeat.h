#pragma once
class Actor;
class PlayerCharacter;
class TESObjectCELL;
namespace Drivables { struct Config; }
namespace Drivables::MountSeat
{
	struct State
	{
		TESObjectCELL* livingMountCellSeen = nullptr;
		float livingMountRehomeCooldown = 0;
		float smoothedSaddleHeight = 0;
		float resumeHeight = 0;
		float firstPersonLift = 0;
	};
	void Resume(State& state, Actor* mount, PlayerCharacter* rider, const Config& config);
	void SyncHome(State& state, Actor* mount);
	float Height(const Config& config, bool firstPerson, float saddleHeight);
	float Place(State& state, Actor* mount, PlayerCharacter* rider, const Config& config,
		float heading, bool firstPerson, float dt);
}
