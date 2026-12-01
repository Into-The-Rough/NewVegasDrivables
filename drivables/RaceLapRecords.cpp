#include "nvse/PluginAPI.h"
#include "RaceLapRecords.h"
#include "Log.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace Drivables::RaceLapRecords {
	constexpr UInt32 kRecordVersion = 1;

	struct Entry {
		char course[kKeyLength];
		UInt32 ride;
		float seconds;
	};

	static_assert(sizeof(Entry) == kKeyLength + 8);

	static Entry s_records[kMaxRecords];
	static unsigned s_count = 0;

	static void Key(const char* course, char (&out)[kKeyLength])
	{
		memset(out, 0, sizeof out);
		if (!course) return;
		const char* stem = course;
		for (const char* p = course; *p; ++p)
			if (*p == '\\' || *p == '/') stem = p + 1;
		const char* dot = strrchr(stem, '.');
		size_t length = dot && dot != stem ? (size_t)(dot - stem) : strlen(stem);
		if (length >= kKeyLength) length = kKeyLength - 1;
		for (size_t i = 0; i < length; ++i) out[i] = (char)tolower((unsigned char)stem[i]);
	}

	static Entry* Find(const char (&key)[kKeyLength], unsigned ride)
	{
		for (unsigned i = 0; i < s_count; ++i)
			if (s_records[i].ride == ride && !strcmp(s_records[i].course, key)) return &s_records[i];
		return nullptr;
	}

	static bool Valid(float seconds) { return std::isfinite(seconds) && seconds > 0; }

	float Best(const char* course, unsigned ride)
	{
		char key[kKeyLength];
		Key(course, key);
		const Entry* entry = *key && ride ? Find(key, ride) : nullptr;
		return entry ? entry->seconds : 0;
	}

	bool Submit(const char* course, unsigned ride, float seconds)
	{
		char key[kKeyLength];
		Key(course, key);
		if (!*key || !ride || !Valid(seconds)) return false;
		Entry* entry = Find(key, ride);
		if (entry) {
			if (seconds >= entry->seconds) return false;
			entry->seconds = seconds;
			return true;
		}
		if (s_count >= kMaxRecords) return false;
		entry = &s_records[s_count++];
		memcpy(entry->course, key, sizeof key);
		entry->ride = ride;
		entry->seconds = seconds;
		return true;
	}

	void FormatLap(char* out, unsigned size, float seconds)
	{
		if (!out || !size) return;
		long tenths = Valid(seconds) ? lroundf(seconds * 10) : 0;
		snprintf(out, size, "%ld:%02ld.%ld", tenths / 600, tenths % 600 / 10, tenths % 10);
	}

	const char* Label(const char* course, unsigned ride)
	{
		static char label[32];
		float seconds = Best(course, ride);
		*label = 0;
		if (seconds > 0) {
			char lap[16];
			FormatLap(lap, sizeof lap, seconds);
			snprintf(label, sizeof label, "LAP RECORD %s", lap);
		}
		return label;
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (!s_count || !ser->OpenRecord(kRecordType, kRecordVersion)) return;
		ser->WriteRecord32(s_count);
		ser->WriteRecordData(s_records, s_count * sizeof(Entry));
	}

	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length)
	{
		if (version != kRecordVersion || length < sizeof(UInt32)) return;
		UInt32 count = ser->ReadRecord32();
		if (count > kMaxRecords || length != sizeof(UInt32) + count * sizeof(Entry)) {
			Log("race laps: rejected malformed record count %u length %u", count, length);
			return;
		}
		for (UInt32 i = 0; i < count; ++i) {
			Entry entry;
			if (ser->ReadRecordData(&entry, sizeof entry) != sizeof entry) break;
			entry.course[kKeyLength - 1] = 0;
			if (s_count < kMaxRecords && *entry.course && entry.ride && Valid(entry.seconds) && !Find(entry.course, entry.ride))
				s_records[s_count++] = entry;
		}
		Log("race laps: %u lap records", s_count);
	}

	void Clear() { s_count = 0; }
}
