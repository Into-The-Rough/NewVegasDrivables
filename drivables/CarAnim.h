#pragma once

#include "IdleQueue.h"

#include "../dynamics/CarAnimPolicy.h"
#include "../dynamics/CarTransitionProfile.h"
#include "../dynamics/CarTransitionPlayback.h"

class Actor;
class TESIdleForm;
namespace Drivables { struct Config; }

namespace CarAnim
{
	using Signals = CarAnimPolicy::Signals;
	constexpr unsigned short kInvalidAddon = 0xFFFF;

	struct Rider
	{
		bool active = false;
		IdleQueue::Request idle;
		CarAnimPolicy::Machine machine;
		TESIdleForm* current = nullptr;
		bool currentLoop = false;
		unsigned int requests = 0;
		float retry = 0;
		bool seenActive = false;
		bool everActive = false;
		float oneshotCap = 0;
		unsigned char pack = 0xFF;
		unsigned char transition = 0;
		unsigned char transitionStage = 0;
		float transitionTime = 0;
		float transitionStageTime = 0;
		CarTransitionPlayback::State transitionPlayback;
		unsigned char savedNoBlend = 0;
		bool noBlendHeld = false;
		unsigned char transitionProfile = CarTransitionProfile::kInvalid;
		unsigned short addonDriver = kInvalidAddon;
		unsigned short addonTransition = kInvalidAddon;
	};

	bool Begin(Rider& r, Actor* actor, TESIdleForm* templateIdle,
		unsigned int vehicleBaseLow, bool animateMount);
	bool BeginProfile(Rider& r, Actor* actor, TESIdleForm* templateIdle,
		unsigned int fullBase, const Drivables::Config& config, bool animateMount);
	bool HasProfilePack(unsigned int fullBase, const Drivables::Config& config);
	bool IsBuiltinDriverPack(const char* id);
	bool IsBuiltinTransitionPack(const char* id);
	unsigned BuiltinTransitionClipDoor(const char* id);
	bool BuiltinDriverIdlePath(const char* id, char* path, unsigned capacity);
	bool BuiltinTransitionPath(const char* id, bool mount, char* path, unsigned capacity);
	bool GetTransitionProfile(unsigned int fullBase, const Drivables::Config& config,
		CarTransitionProfile::Profile& profile);
	bool DriverClipAvailable(unsigned int fullBase, const Drivables::Config& config,
		unsigned char missingDoors);
	bool TransitionAvailable(const Rider& r);
	void Update(Rider& r, Actor* actor, const Signals& in, float dt);
	void Suspend(Rider& r, Actor* actor);
	void End(Rider& r, Actor* actor);
	void NotifyGear(Rider& r);
	void NotifyRadio(Rider& r);
	void NotifyHorn(Rider& r);
	//rate 0 plays at the rider's own pace, the player's combat or activate hurry
	float BeginDismount(Rider& r, Actor* actor, float rate = 0);
	//the longest the armed transition runs before it ends itself, start wait included
	float TransitionBudget(const Rider& r);
	const char* DismountClip(const Rider& r);
	float TransitionSeconds(const Rider& r);
	float TransitionRate(const Rider& r);
	bool TransitionActive(const Rider& r);
	bool SeatTransferPending(const Rider& r, Actor* actor);
	bool Active(const Rider& r);
	bool HasPack(unsigned int baseLow);
	bool Ready(const Rider& r);
	bool Mounting(const Rider& r);
	float TransitionBlendWeight(const Rider& r, Actor* actor, bool mount);
	float TransitionDoorOpen(const Rider& r, Actor* actor);
}
