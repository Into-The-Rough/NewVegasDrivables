#pragma once

class Actor;
namespace Drivables
{
	void SetWalkerVelocity(Actor* actor, float x, float y, float z);
	void ClearWalkerVelocity(Actor* actor);
}
