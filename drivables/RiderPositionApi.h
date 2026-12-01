#pragma once

class Actor;
class TESObjectREFR;
struct NiVector3;

namespace Drivables
{
	bool ExposedRiderPosition(Actor* actor, TESObjectREFR* vehicle, NiVector3& position);
	//the seated capsule spot inside a closed hull with a driver seat
	bool SealedRiderPosition(TESObjectREFR* vehicle, NiVector3& position);
}
