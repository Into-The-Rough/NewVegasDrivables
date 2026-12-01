#pragma once

namespace RaceCore { struct Track; }
class Actor;
class bhkRigidBody;

namespace Drivables::RaceRoad
{
	struct Focus { float distance=0, topSpeed=0; };
	bool InitHooks();
	bool Begin(unsigned long world, const RaceCore::Track& track);
	void Update(const RaceCore::Track& track, const Focus* focus, unsigned count, float dt);
	void Update(const RaceCore::Track& track, float distance, float topSpeed, float dt);
	void End();
	bool Active();
	bool Ready();
	bool KeepLoadedActor(Actor* actor);
	bool KeepLoadedBody(bhkRigidBody* body);
	void BoundaryHeld(unsigned kind);
}
