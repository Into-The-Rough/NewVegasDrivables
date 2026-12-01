#pragma once

typedef unsigned char UInt8;
typedef unsigned long UInt32;

namespace DrivingDynamics {
	struct Parameters;
}

namespace Drivables::InsaneMode {
	constexpr UInt32 kQuestTag = 0x494E534E; //'INSN', marks traffic rows owned by insane mode
	bool Active();
	//turns the unofficial chaos cheat on or off for this session, turning off retires every spawn
	void SetActive(bool on);
	UInt32 ActiveCount();
	bool OwnsVehicle(UInt32 vehRefID);
	bool OwnsActor(UInt32 actorRefID);
	//true when either actor is an insane spawn and they do not share a vehicle
	bool HostilePair(UInt32 actorA, UInt32 actorB);
	float ErraticSteer(UInt32 vehRefID, float speedMS);
	void ApplyOverdrive(UInt32 vehRefID, DrivingDynamics::Parameters& p, bool& boost);
	void Update(float dt);
	void OnWorldReset(bool loadingSave);
	void ForgetRef(UInt32 refID);
}
