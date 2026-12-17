#pragma once

#include "drivables/SeatFirePolicy.h"

class Actor;
class TESObjectREFR;
struct hkCdBody;
struct NiVector3;

//a passenger killed in its seat stays there while its ride drives on: once its ragdoll goes limp its pelvis, chest and
//shins hang on springs from points fixed to the hull, the chest let down into a slump, and the hull's contacts with it
//are refused so the hull never shoves it out. its seat is released, and the body left beside the ride, by the caller
namespace Drivables::SeatedCorpse {
	//main thread, the seat's yaw in degrees as its config authors it
	SeatFirePolicy::Corpse Step(Actor* body, TESObjectREFR* vehicle, float seatYaw, float dt);
	//a dead body laid on the ride: its pelvis, chest and shins are drawn to these world points and carried with the hull
	SeatFirePolicy::Corpse Lay(Actor* body, TESObjectREFR* vehicle, const NiVector3* points, float dt);
	bool Holding(unsigned actorID);
	void Release(unsigned actorID, const char* why);
	void Reset();
	//the hull's contact listener asks this from the physics step
	bool IgnorePair(const hkCdBody* first, const hkCdBody* second);
}
