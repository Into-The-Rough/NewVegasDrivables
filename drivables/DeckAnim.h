#pragma once

#include "IdleQueue.h"

#include "../dynamics/DeckPolicy.h"

class Actor;
class PlayerCharacter;
class TESIdleForm;

namespace DeckAnim
{
	using Signals = DeckPolicy::Signals;

	//one machine per rider, the player and every ai bank run the same one. the
	//decisions live in DeckPolicy, this holds the clip the engine is playing
	struct Rider
	{
		bool active = false;
		IdleQueue::Request idle;
		DeckPolicy::Machine machine;
		TESIdleForm* current = nullptr;
		bool currentLoop = false;
		unsigned int requests = 0;
		float retry = 0;
		bool seenActive = false;
		float oneshotCap = 0;
		float footLevel = 0;
		float facing = 0;
		float calm = 0;
		unsigned char cursor[32] = {};
	};

	bool Begin(Rider& r, Actor* actor, TESIdleForm* templateIdle);
	void Update(Rider& r, Actor* actor, const Signals& in, float dt);
	void NotifyJump(Rider& r, bool flip, float flightSeconds);
	void NotifyLanding(Rider& r, float severity);
	void End(Rider& r, Actor* actor);
	bool Active(const Rider& r);
	//units the rider sits under the stand pose's trim so the playing clip's feet meet the deck
	float RiderDrop(const Rider& r);
	//radians the rider is drawn turned from the board, anticlockwise from above
	float RiderFacing(const Rider& r);
	//DeckPolicy::Calm for the clip on the channel, eased over a change of clip
	float RiderCalm(const Rider& r);

	//the player's own machine
	bool Begin(PlayerCharacter* pc, TESIdleForm* templateIdle);
	void Update(PlayerCharacter* pc, const Signals& in, float dt);
	void NotifyJump(bool flip, float flightSeconds);
	void NotifyLanding(float severity);
	void End(PlayerCharacter* pc);
	bool Active();
	float RiderDrop();
	float RiderFacing();
	float RiderCalm();
	//the player has settled into the riding stance, the pose the calming draws back toward
	bool RiderInStance();
	unsigned SeatLoopForm();
}
