#pragma once

//the aim a passenger gives an ai pilot that has no route: a tour of the map's places, the player's map marker, a hunt
//for hostiles, or a landing. the pilot's navigation is pointed there each frame, round a circle that keeps the left
//door on what it flies to
namespace Drivables::PilotAim {
	//game units and m/s of the circle, the radians round it the pilot steers for, the radii inside which it flies it
	constexpr float kCircleRadius = 2400.0f, kCircleMS = 9.0f, kCircleLead = 0.6f, kCircleNear = 2.0f;
	//game units a hostile is taken within and kept within, s between looks for one
	constexpr float kPreyRange = 9000.0f, kPreyLost = 12000.0f, kScanSeconds = 1.0f;
	//the nearest actors asked whether they would attack the player, the high actors walked, the spots a tour remembers
	constexpr UInt32 kPreyChecked = 6, kScanned = 256, kVisited = 12;
	//game units round a spot the tour was ordered at or circled inside which the map's places count as seen
	constexpr float kSeenRange = 16384.0f;
	//the rotor damage stage at which a pilot leaves what it circles, once a ride, for a place out of sight of it
	constexpr int kBreakStage = 2;
	//a pilot whose craft is stopped by something climbs this much higher over the ground, to this much at most, then
	//gives up what it flies to. s of clear flight after which a step of that height is let go
	constexpr float kClimbStep = 600.0f, kClimbMost = 1800.0f, kClimbHold = 20.0f;

	//an ai rotorcraft with no route: one that wanders, or holds on the ground
	bool Offered(UInt32 vehicleID);
	//the choice is shown as soon as a message box can open
	void Ask(UInt32 vehicleID);
	void Update(UInt32 vehicleID, float dt);
	//the seat is left: a pilot in the air goes back to its own wander, one set down stays down
	void Clear(UInt32 vehicleID);
	//what a save records for a ride: its aim, and under one the pilot's own mode and cruise in place of the aim's
	UInt8 Recorded(UInt32 vehicleID, UInt8& navMode, UInt32& destRefID, float& cruise);
	//a loaded ride's recorded aim, given back as soon as its pilot flies
	void Restore(UInt32 vehicleID, UInt8 aim);
	//a ride started holding on the ground for a passenger is sent up by its first order
	void Grounded(UInt32 vehicleID);
	//game units the pilot has added to its height to get over what stopped it
	float Lift(UInt32 vehicleID);
	//an aim is set or waits to be given back: the pilot is not asked for one
	bool Aimed(UInt32 vehicleID);
	void Reset();
}
