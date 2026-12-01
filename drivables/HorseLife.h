#pragma once
class Actor;
class BSAnimGroupSequence;
struct AnimData;

namespace HorseLife
{
	enum Gait : unsigned
	{
		Idle, Walk, WalkBack, WalkLeft, WalkRight, Trot, TrotLeft, TrotRight,
		Gallop, GallopLeft, GallopRight, Sprint, SprintLeft, SprintRight,
		Canter, CanterLeft, CanterRight, GaitCount
	};
	struct Frame
	{
		Actor* horse;
		Actor* rider;
		AnimData* horseAnimation;
		AnimData* riderAnimation;
		BSAnimGroupSequence* base;
		unsigned gait;
		float speed, fatigue, dt;
		bool enabled, eligible, continuousCanter;
		float curves[3];
		bool inertia = false;
	};
	void RequestSources(bool inertia);
	bool PrepareSource();
	void Update(unsigned slot, const Frame& frame);
	void Clear(unsigned slot);
	bool WaitingForPivot(unsigned slot);
	bool PoseActive(unsigned slot);
}
