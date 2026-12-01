#pragma once

#include "RecordsPolicy.h"
#include "dynamics/JumpJudge.h"

struct NVSESerializationInterface;

namespace Drivables::Records
{
	struct Inputs
	{
		bool riding = false;
		RideControls::Ride ride = RideControls::Ride::OnFoot;
		UInt32 vehicle = 0;
		float x = 0, y = 0, z = 0;
		bool airborne = false;
		bool tumbling = false;
		bool haveUp = false;
		float upX = 0, upY = 0, upZ = 1;
		bool aircraft = false;
		bool engineOn = true;
		float altitude = -1;
		bool wheelie = false;
		bool stoppie = false;
		bool manual = false;
		bool gallop = false;
		bool imperial = true;
		//the jump judge owns this ride's jumps, the built-in tracker stands aside
		bool judged = false;
		//body matrix, columns forward, left, up, row major
		const float* rotation = nullptr;
	};

	//stats a jump broke, folded into the jump readout instead of their own cards
	struct JumpNews
	{
		unsigned count = 0;
		const char* labels[4] = {};
	};

	//a running tally per vehicle profile, never a record
	struct Logbook
	{
		UInt16 firstYear = 0;
		UInt8 firstMonth = 0, firstDay = 0;
		UInt32 rides = 0, jumps = 0, crashes = 0, runOver = 0;
		float seconds = 0;
	};

	void Update(const Inputs& inputs, float dt);
	//a hard hit on the ridden vehicle, impact in m/s, damage as a fraction of its base health
	void Crash(float impactSpeed, float damageFraction);
	JumpNews Jump(const JumpJudge::Result& jump, bool readout);
	void Kickflip();
	void Knockdowns(unsigned count);
	void RunOver(UInt32 refID);
	void ParachuteLanded(float heightMetres);
	//a balloon flight over: seconds aloft, metres from where it lifted off, touchdown sink in m/s
	void BalloonLanded(float seconds, float metres, float sink);
	//a finished aerobatic manoeuvre, records it beat are folded into its own readout
	JumpNews Stunt(RecordsPolicy::Stat stat, float value);
	const RecordsPolicy::Book& Sheets();
	//the ride the player is on, on foot when none
	RideControls::Ride CurrentRide();
	bool Imperial();
	//the same stats kept for one vehicle profile, null until it has any
	const RecordsPolicy::Sheet* VehicleSheet(UInt32 profile);
	const Logbook* VehicleLog(UInt32 profile);
	//best sustained speed in one vehicle profile, metres per second, 0 until it has one
	float VehicleBest(UInt32 profile);

	constexpr UInt32 kRecordType = 'DRRD';
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length);
	constexpr UInt32 kVehicleRecordType = 'DRBS';
	void LoadVehicles(NVSESerializationInterface* ser, UInt32 version, UInt32 length);
	constexpr UInt32 kLogRecordType = 'DRBL';
	void LoadLogs(NVSESerializationInterface* ser, UInt32 version, UInt32 length);
	void Clear();
}
