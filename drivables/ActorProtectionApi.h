#pragma once

class Actor;

namespace Drivables
{
	void SetActorGhost(Actor* actor, bool on);
	bool ActorHasGhost(Actor* actor);
}
