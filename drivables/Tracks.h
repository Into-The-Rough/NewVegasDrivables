#pragma once
#include "nvse/GameObjects.h"
#include "../dynamics/TrackClimb.h"
#include "TrackLowerRun.h"

namespace Drivables { struct Config; }

namespace Drivables::Tracks
{
	struct Motion
	{
		float forward;		//m/s along the hull
		float yawRate;		//rad/s, positive turns left
		float dt;
	};
	//slides each belt's link bones along their loop and spins the running gear from the
	//two track speeds, the rig names them TrkL00.. / TrkR00.. and TrkWhlL01.. / TrkWhlR01..
	void Update(TESObjectREFR* vehicle, const Config& config, UInt8* root, const Motion& motion);
	void Forget(UInt32 vehicleID);
	void Reset();
	unsigned ClimbArc(TESObjectREFR* vehicle,NiAVObject* root,unsigned side,int direction,
		TrackClimb::Sample (&out)[TrackClimb::kSamples],TrackClimb::Vector& forward);
	//both belts' lower runs from the links bound under root, false unless both sides have one
	bool LowerRuns(TESObjectREFR* vehicle, const Config& config, UInt8* root, BeltRun (&runs)[2]);
}
