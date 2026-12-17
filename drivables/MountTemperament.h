#pragma once

class Actor;
class PlayerCharacter;
struct NiVector3;
namespace LivingMount { struct Input; }

namespace Drivables::MountTemperament
{
	struct State
	{
		float riderControl = 0.3f;
		float seconds = 0;
		float away = 0;
		float cooldown = 0;
		bool rear = false;
		float healthSeen = -1;
	};

	struct Ride
	{
		bool driving;
		bool livingMount;
		float heading;
		bool spooks;
	};

	void Reset(State& state);
	void Soothe(State& state);
	void Frighten(State& state, Actor* mount, const NiVector3* source,
		float strength, const char* why, const Ride& ride);
	void PollHealth(State& state, Actor* mount, PlayerCharacter* rider, const Ride& ride, float dt);
	bool TakeRear(State& state, bool actionLocked, bool onGround, bool jumping, float speed);
	void ApplyBolt(State& state, LivingMount::Input& command, float heading, float steer,
		bool allowed, float dt);
}
