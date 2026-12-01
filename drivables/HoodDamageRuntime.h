#pragma once
#include "HoodDamageApi.h"

namespace Drivables
{
	UInt8 VehicleHoodState(UInt32 refID);
	void ApplyHoodPose(TESObjectREFR* vehicle, UInt8 state, float angle);
	void TearHood(TESObjectREFR* vehicle, float velocityX, float velocityY);

	namespace HoodDamage
	{
		struct State { float flutterPhase = 0, tearTimer = 0; };
		struct Frame
		{
			TESObjectREFR* vehicle;
			UInt32 vehicleID;
			float dt, speed, velocityX, velocityY;
		};
		void Forget(UInt32 refID);
		void Transfer(UInt32 source, UInt32 destination);
		void ResetLatches();
		UInt32 Clear(UInt32* refs, UInt32 capacity);
		void Crash(State& state, TESObjectREFR* vehicle, UInt32 vehicleID,
			float appliedDamage, float velocityX, float velocityY);
		void Update(State& state, const Frame& frame);
	}
}
