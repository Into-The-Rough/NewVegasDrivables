#pragma once
#include <cstdint>
#include "LivingMount.h"

class Actor;
struct AnimData;
class BSAnimGroupSequence;

namespace HorseMotion
{
	enum Gait : unsigned {
		Canter,
		Walk,
		Trot,
		Gallop,
		Sprint,
		Footwork,
		GaitCount
	};

	inline unsigned GaitForGroup(unsigned group)
	{
		using namespace LivingMount;
		if (IsCanterGroup(group)) return Canter;
		if (IsGallopGroup(group)) return Gallop;
		if (IsSprintGroup(group)) return Sprint;
		if (group == kForwardGroup || group == kLeftGroup || group == kRightGroup) return Walk;
		if (group == kFastForwardGroup || group == kFastLeftGroup || group == kFastRightGroup) return Trot;
		return GaitCount;
	}

	inline unsigned StraightGroup(unsigned group)
	{
		using namespace LivingMount;
		const unsigned groups[] = {kDodgeForwardGroup, kForwardGroup, kFastForwardGroup,
			kJumpLoopForwardGroup, kFastBackwardGroup};
		unsigned gait = GaitForGroup(group);
		return gait < Footwork ? groups[gait] : group;
	}

	inline const char* GaitName(unsigned gait, unsigned anchor)
	{
		static const char* const names[GaitCount][3] = {
			{"Canter", "CanterLeft", "CanterRight"}, {"Walk", "WalkLeft", "WalkRight"},
			{"Trot", "TrotLeft", "TrotRight"}, {"Gallop", "GallopLeft", "GallopRight"},
			{"Sprint", "SprintLeft", "SprintRight"},
			{"Piaffe", "SidestepLeft", "SidestepRight"}};
		return gait < GaitCount && anchor < 3 ? names[gait][anchor] : "";
	}

	struct ActorPose
	{
		Actor* actor;
		AnimData* animation;
		BSAnimGroupSequence* base;
	};
	struct Frame
	{
		ActorPose horse, rider;
		float yawRate, turnCapacity, dt;
		bool enabled, eligible;
		float turnDeadZone = 0;
		unsigned gait = Canter;
		bool overlayActive = false;
		bool moving = false;
		float footworkSide = 0;
	};
	bool Available(unsigned gait = GaitCount);
	void RequestSources();
	bool PrepareSource();
	bool Prepared(Actor* horse, unsigned gait);
	bool Ready();
	bool FootworkReady(unsigned slot);
	bool CurveWeights(unsigned slot, float out[3]);
	struct Status {
		bool active = false, fading = false, busy = false, cancel = false;
		unsigned gait = GaitCount;
		float curve = 0, velocity = 0;
		bool waitingForOverlay = false;
	};
	Status ReadStatus(unsigned slot);
	bool OverlayReady(unsigned slot);
	struct PoseClock
	{
		std::uintptr_t identity = 0;
		float time[3] = {}, weights[3] = {}, frequency = 0;
		unsigned gait = Canter;
	};
	//zero means native movement owns the pose; negative means an ambiguous handoff
	int PublishedPose(unsigned slot, Actor* horse, AnimData* animation, PoseClock& out);
	int PublishedRiderPose(unsigned slot, Actor* rider, AnimData* animation, PoseClock& out);
	void Update(unsigned slot, const Frame& frame);
	void Clear(unsigned slot);
}
