#pragma once

struct NVSESerializationInterface;

namespace Drivables::TravellerLedger
{
	constexpr unsigned kRecordType = 'DMTV', kMaxEntries = 4096;
	enum class Fate : UInt8 { Available, Claimed, HorseDead, RiderDead };
	struct Entry
	{
		UInt32 leader = 0, rider = 0, riderBase = 0, horseBase = 0, horse = 0;
		float roll = 0;
		Fate fate = Fate::Available;
	};

	bool Get(UInt32 rider, Entry& out);
	bool Put(const Entry& entry);
	//the roll every rider of a leader's group shares
	bool GroupRoll(UInt32 leader, float& roll);
	unsigned CopyAttached(UInt32* riderKeys, unsigned cap);
	void Clear();
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length);
}
