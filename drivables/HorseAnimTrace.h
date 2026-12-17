#pragma once

#include <cstdint>

namespace HorseAnimTrace
{
	constexpr unsigned kCapacity = 32768;
	constexpr unsigned kSequenceSlots = 3;
	constexpr unsigned kNeckNodes = 4;
	constexpr unsigned kHeadContributors = 6;
	struct HeadContributor
	{
		std::uintptr_t token;
		unsigned slot, owners, priority;
		float weight, normalized, ease, time;
	};
	struct HeadBlend
	{
		std::uintptr_t token;
		unsigned flags, count, captured, high, next, lookValid, lookAllowed, lookActive, lookEnding;
		float threshold;
		HeadContributor items[kHeadContributors];
	};
	constexpr unsigned kRiderNodes = 9, kAdjustedNodes = 7;
	enum class InertiaApply : unsigned { NotCalled, InvalidInput, NoState, StaleFrame, RootChanged, HorseChanged, SequenceChanged, Blending, Weapon, Sway, ContextLost };
	struct Rider
	{
		unsigned enabled = 0, ownerEligible = 0;
		unsigned updateCalled = 0, eligible = 0, updated = 0, sway = 0, attempts = 0, beforeValid = 0;
		InertiaApply apply = InertiaApply::NotCalled;
		float pitch = 0, roll = 0, ax = 0, ay = 0, gain = 0, miss = 0;
		std::uintptr_t token[kRiderNodes] = {}, beforeToken[kAdjustedNodes] = {};
		float rotation[kRiderNodes][9] = {}, before[kAdjustedNodes][9] = {};
	};
	enum Slot { HorseMove, HorseAction, RiderIdle };

	struct Sequence
	{
		std::uintptr_t token;
		unsigned clip, state, cycle;
		float clock, frequency, begin, end, sample, accumulated, offset, weight;
		float lastTime, destination, blendEnd;
		std::uintptr_t partner;
	};

	struct Point { float x, y, z; };
	struct Steering {
		unsigned captured, camera, viewSteer, freeLook, lookBack;
		float headingBefore, headingAfter, steer, forward, reverse, brake, sweepYaw;
		float keySteer, throttle, viewBefore, viewAfter, viewCone, lookHold;
		float attack, release, turnCapacity, pivot, slopePitch, slopeRoll;
	};
	struct Motion {
		unsigned enabled, eligible, active, fading, busy, cancel, gait;
		unsigned currentClip, carryVerify, actionStopping, pendingAction;
		float curve, velocity, deadZone;
	};
	constexpr unsigned kFingerJoints = 15;
	struct Rein {
		unsigned applied;
		Point target, grip, guide, bit;
		float gripRotate[9];
		Point fingers[kFingerJoints];
		Point hand;
		float handRotate[9];
	};

	struct Frame
	{
		unsigned frame, playing, control, visualCalls, pelvisValid, thirdPerson;
		double elapsed, wallMs;
		float gameDt, driveDt, speed, heading, yawRate;
		unsigned group, grounded, airborne, controllerValid, takeoff, action, desiredClip, carryPending;
		unsigned carries;
		float carryBefore, carryAfter;
		Point horse, saddle, pivot, pelvis;
		Sequence sequence[kSequenceSlots];
		unsigned lifeWaiting;
		std::uintptr_t neckToken[kNeckNodes];
		float neckRotation[kNeckNodes][9];
		HeadBlend headBlend;
		Rider rider;
		Steering steering;
		Motion motion;
		Rein reins[2];
		Point neck, head;
		double intervalMs, updateMs, laneMs, blockerMs, cameraElapsed;
		unsigned cameraCalls, cameraFlags;
		std::uintptr_t cameraToken;
		Point camera;
		float cameraRotation[9];
	};

	class UpdateScope {
		unsigned pass;
	public:
		UpdateScope();
		~UpdateScope();
	};

	void Reset(const char* reason);
	void RecordCamera(Frame& frame, unsigned flags);
	void Tick(bool wanted, bool playing, unsigned horse, float gameDt);
	Frame* Current();
	Frame* Current(unsigned horse);
	unsigned Clip(unsigned slot, const char* name);
	void Carry(float before, float after);
	void End(const char* reason);
}
