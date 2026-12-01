#pragma once

class TESObjectREFR;
class Actor;

//a traffic ride belongs to its rider's base only while that rider lives, the owner is
//lifted when the rider dies or before its ref is deleted, never over another owner and never
//off a ride the player stole or is stealing from that rider while the robbed base outlives it

namespace Drivables::TrafficOwnership
{
	void Configure(float riderClaimGraceSeconds);
	void Assign(TESObjectREFR* ride, Actor* rider);
	//riderDeleting is the release before the rider's ref is deleted, a created base goes with it
	bool Release(UInt32 rideID, TESObjectREFR* rider, bool riderDeleting);
	//a claim restored from a save, its rider's identity is learnt once it resolves
	void Track(UInt32 rideID, UInt32 riderID);
	//dead, deleted or unresolvable riders release at once, disabled ones after the grace
	void Audit(float dt);
	void Clear();
}
