#pragma once

class Actor;
struct NiVector3;

namespace Drivables
{
	void TeleportActor(Actor* actor, const NiVector3& position);
}
