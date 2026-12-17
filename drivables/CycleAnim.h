#pragma once

#include "../dynamics/CyclePolicy.h"
#include "../dynamics/CycleTransition.h"
#include "CycleClock.h"

class Actor;
class PlayerCharacter;
class TESIdleForm;

namespace CycleAnim
{
	using Signals = CyclePolicy::Signals;

	struct IdleWait {
		const void* body = nullptr;
		const void* root = nullptr;
		const void* manager = nullptr;
		const void* record = nullptr;
		TESIdleForm* form = nullptr;
		bool queued = false;
		float seconds = 0;
	};

	struct Rider
	{
		bool active = false;
		CyclePolicy::Machine machine;
		TESIdleForm* current = nullptr;
		bool currentLoop = false;
		unsigned int requests = 0;
		unsigned int serial = 0;
		float retry = 0;
		bool seenActive = false;
		float oneshotCap = 0;
		bool yieldIdle = false;
		IdleWait wait;
		unsigned parked = 0;
		unsigned retries = 0;
		CycleClock::State clock;
		CycleTransition::State transition;
		float rate = 0; //the dismount clip's playback rate, 0 leaves its own
		unsigned char cursor[16] = {};
	};

	bool Begin(Rider& r, Actor* actor, TESIdleForm* templateIdle);
	//rate 0 plays the clip at its own pace
	float BeginDismount(Rider& r, Actor* actor, float speedMS, float rate = 0);
	bool TransitionActive(const Rider& r);
	const CycleTransition::State& Transition(const Rider& r);
	const char* DismountClip();
	//the longest a dismount runs, a wait for the bike to stop included
	float DismountBudget(float rate);
	void Update(Rider& r, Actor* actor, const Signals& in, float dt);
	void End(Rider& r, Actor* actor);
	bool Active(const Rider& r);
	bool FreeBody(const Rider& r);
	float StandWeight(const Rider& r);
	bool StartKick(Rider& r, Actor* actor, int side);
	bool KickContact(const Rider& r, Actor* actor);
	int KickSide(const Rider& r);
	bool Crank(const Rider& r, Actor* actor, float& angle);
	bool Crank(Actor* actor, float& angle);
	float Cadence();

	//the player's own machine
	bool Begin(PlayerCharacter* pc, TESIdleForm* templateIdle, bool animateMount = false, bool fromRight = false);
	bool TransitionAvailable(TESIdleForm* templateIdle);
	bool TransitionActive();
	float TransitionSeconds();
	float BeginDismount(PlayerCharacter* pc, float speedMS = 0);
	bool DismountBraking();
	const CycleTransition::State& Transition();
	bool MountVisible();
	void Update(PlayerCharacter* pc, const Signals& in, float dt);
	void End(PlayerCharacter* pc);
	bool Active();
	unsigned SeatLoopForm();
	bool FreeBody();
	float StandWeight();
	bool StartKick(PlayerCharacter* pc, int side);
	bool KickContact(PlayerCharacter* pc);
	int KickSide();
	//looping ride clip for a static npc seat, builds the pack on first use
	TESIdleForm* RideForm(TESIdleForm* templateIdle);
}
