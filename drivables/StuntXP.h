#pragma once

#include "StuntXPPolicy.h"

struct NVSESerializationInterface;

//stunts pay the player a little xp through the game's own reward, one payout per moment, and only a moment
//that put a card on screen. a batch gathers a stunt's parts and the records it broke, nested batches join the outermost
namespace Drivables::StuntXP
{
	void Open(float grade = 1);
	void Close();
	//key 0 never counts as a repeat
	void Feat(UInt32 key, float base);
	void StatFeat(RideControls::Ride ride, RecordsPolicy::Stat stat, float value);
	void Record(bool rideType);
	void Race(UInt32 course, unsigned place);
	//a card went up, xp gathered within the same moment pays
	void Carded();
	void Update(float dt);

	constexpr UInt32 kRecordType = 'DRXP';
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length);
	void Clear();
}
