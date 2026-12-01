#pragma once

struct NVSESerializationInterface;

namespace Drivables::RaceLapRecords {
	constexpr UInt32 kRecordType = 'DRLP';
	constexpr unsigned kKeyLength = 32, kMaxRecords = 64;

	//course is a route path or name, keyed by its file stem without case. ride is a Racing::VehicleKind
	float Best(const char* course, unsigned ride);
	//true when seconds is the first or a faster lap for the course and ride
	bool Submit(const char* course, unsigned ride, float seconds);
	void FormatLap(char* out, unsigned size, float seconds);
	//"LAP RECORD 1:21.9" for the course and ride, empty without one
	const char* Label(const char* course, unsigned ride);
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length);
	void Clear();
}
