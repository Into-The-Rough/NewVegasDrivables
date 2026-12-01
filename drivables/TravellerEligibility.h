#pragma once

class Actor;
class TESFaction;

namespace Drivables::TravellerEligibility
{
	enum Category { kCivilian, kNCR, kLegion };
	struct Candidate
	{
		UInt32 actorID = 0;
		UInt32 leaderID = 0;
		//a self-led traveller is its own leader and rides one leg to this ref
		UInt32 destinationID = 0;
		float radius = 0;
		Category category = kCivilian;
		const char* rejection = nullptr;
		bool SelfLed() const { return actorID && leaderID == actorID; }
	};

	bool Read(Actor* actor, Candidate& out, bool riding = false);
	void LogStop(Actor* actor, const char* role);
	UInt32 Snapshot(UInt32* out, UInt32 capacity);
	//the living people who follow this leader
	UInt32 People(Actor* leader, UInt32* out, UInt32 capacity);
	bool InFaction(Actor* actor, TESFaction* faction);
}
