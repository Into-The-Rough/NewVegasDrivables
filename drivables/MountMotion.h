#pragma once
#include "Config.h"
#include "LivingMount.h"
#include "HorseHardStop.h"

class Actor;

namespace Drivables::MountMotion
{
	//game units a second from which a mount's hooves are heard, under it the mount stands
	constexpr float kHeardSpeed = 20.0f;

	struct State
	{
		UInt8 locomotionGroup = 0;
		bool running = false;
		bool sprinting = false;
		bool cantering = false;
		bool galloping = false;
		float yawRate = 0;
		int steerSide = 0;
		float viewForwardBlend = 0;
		HorseHardStop::State hardStop;
	};

	struct Plan
	{
		LivingMount::State motion;
		LivingMount::Params params;
	};

	struct SpeedSource
	{
		UInt32 horseID;
		bool companion;
		float cruise;
	};

	struct Outputs
	{
		float& speed;
		float& heading;
		float& worldX;
		float& worldY;
	};

	LivingMount::State Read(const State& state, float speed, float heading);
	Plan Prepare(const State& state, float speed, float heading, const Config& config,
		bool hold, SpeedSource source);
	void CapWalkStart(LivingMount::Input& command, bool starting, float timer, const Config& config);
	LivingMount::Output Advance(State& state, Plan& plan, const LivingMount::Input& command,
		Outputs out, Actor* mount, const Config& config, bool swimming, float dt, bool footwork = false);
	void RepairAiRotation(Actor* mount, float heading);
	void ResetGaits(State& state, UInt8 group);
	void ResetTurn(State& state);
	void Stop(State& state);
}
