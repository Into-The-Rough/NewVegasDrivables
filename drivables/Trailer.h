#pragma once

class TESObjectREFR;
struct NVSESerializationInterface;

namespace Drivables::TowJoint {
	struct Body;
	struct MountTrack;
}

//towed trailers: a tow-capable car reversed onto a trailer hull's coupler hitches on
//its own, the trailer rides as a dynamic hull joined to the car by an impulse-pair
//spring at the coupler with its own axle grip law

namespace Drivables::Trailer
{
	//player driving frame, after the vehicle physics step
	void UpdateDriving(TESObjectREFR* vehicle, float dt);
	//main loop, every frame: joint for a parked pair, stand animation, released trailers
	void Update(float dt);
	void OnRideEnd();
	void Forget(UInt32 refID);
	void Reset();
	void PrepareLoad();
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length);
	bool IsHitched(UInt32 refID);
	bool UncouplePair(UInt32 refID, const char* reason);
	//a trailer sits behind the driven car within hitching reach, for the hint card
	bool NearTrailer();
	//the car's command wheel drops the trailer where it stands
	bool Unhitch(UInt32 tugRefID);
	//gross pounds of the cart a living mount draws, hull and cargo, 0 when none
	float DrawnWeight(UInt32 tugRefID);

	//the trailer in tow behind a tug, 0 when it tows none
	UInt32 TrailerOf(UInt32 tugRefID);
	//the motion sampled for a living mount tug, its pair's while it tows
	TowJoint::MountTrack& MountTrackFor(UInt32 tugRefID);
	//joins a trailer to a tug, its body woken at the closing speed and freed of friction for the joint
	//verify checks the trailer is still at the ball on the first ride frame, as after a load
	//laying pairs the two but leaves the trailer untouched until Laid, while the rig is laid out
	bool Couple(UInt32 tugRefID, UInt32 trailerRefID, float closing, bool verify, bool laying = false);
	//a rig whose trailer is still being laid on the hitch, its tug may not drive off yet
	bool Laying(UInt32 tugRefID);
	//the laid trailer joins the joint
	bool Laid(UInt32 tugRefID);
	//drops a tug's trailer where it stands
	bool Uncouple(UInt32 tugRefID, const char* reason);
	//an ai ride frame of a tug, after its vehicle step: the pair engaged and pulled with the ride's brake
	void Tow(TESObjectREFR* vehicle, float dt, float brake);
	//the driven tug's pair, resolved, after a load its trailer checked still at the ball, false when it tows nothing live
	bool Engage(TowJoint::Body& tug, TowJoint::Body& trailer, float dt);
	//the driven tug pulls its trailer this frame: kept awake, the joint run with the driver's brake
	void Pull(TowJoint::Body& tug, TowJoint::Body& trailer, float dt, float brake);
	//the ball hitch is authored hidden, it shows while a trailer is close or in tow
	void ShowHitch(const TowJoint::Body& tug, bool show);
	//a ride ended: the ball hides on every tug that tows nothing
	void HideIdleHitches();
}
