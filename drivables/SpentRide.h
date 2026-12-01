#pragma once

class TESObjectREFR;

//a ride whose hull is spent under an ai driver: a craft in the air comes down before it is wrecked, and a ride
//that carries the player lets the player out and waits before the blast
namespace Drivables::SpentRide {
	//s a spent craft may stay in the air, s between the player's getting out and the blast
	constexpr float kFallLongest = 25.0f, kFuse = 4.0f;
	//health a crash from the air takes off the player, the least it leaves, s after the fall a landing counts as one
	constexpr float kCrashHurt = 60.0f, kCrashLeft = 5.0f, kCrashRecent = 3.0f;
	//the current ai bank's spent ride drives on this frame
	bool Holds(TESObjectREFR* ride, float dt);
	//the player leaves this ride's seat now, fell true when it has just come down with no lift left
	bool Ejects(UInt32 rideID, bool& fell);
	void Reset();
}
