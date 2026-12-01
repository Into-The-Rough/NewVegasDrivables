#include "nvse/PluginAPI.h"
#include "JourneyLedger.h"
#include "Log.h"

namespace Drivables::JourneyLedger
{
	static Entry s_entries[kMaxEntries];
	static unsigned s_revision = 0;
	//versions 3 and 4 are a count byte and that many entries, 4 adds the leg stood on at suspension; 1 and 2 hold one entry of the older shapes
	constexpr unsigned kVersion = 4, kEntryBytes = 68, kEntryBytesV3 = 63, kBytesV2 = 54, kBytesV1 = 50;
	unsigned Count()
	{
		unsigned count = 0;
		for (const Entry& e : s_entries) count += Valid(e);
		return count;
	}
	bool Read(unsigned index, Entry& out)
	{
		if (index >= kMaxEntries) { out = {}; return false; }
		out = s_entries[index];
		return Valid(out);
	}
	bool Put(unsigned index, const Entry& entry)
	{
		if (index >= kMaxEntries || !Valid(entry)) return false;
		s_entries[index] = entry; ++s_revision;
		return true;
	}
	void Erase(unsigned index) { if (index < kMaxEntries) { s_entries[index] = {}; ++s_revision; } }
	void Clear() { for (Entry& e : s_entries) e = {}; ++s_revision; }

	void Save(NVSESerializationInterface* ser)
	{
		std::uint8_t count = static_cast<std::uint8_t>(Count());
		if (!count || !ser || !ser->OpenRecord || !ser->WriteRecordData) return;
		unsigned revision = s_revision;
		if (!ser->OpenRecord(kRecordType, kVersion) || revision != s_revision) return;
		auto write = [&](const auto& v) { return ser->WriteRecordData(&v, sizeof v) && revision == s_revision; };
		if (!write(count)) { Log("journey: save interrupted"); return; }
		for (const Entry& e : s_entries) {
			if (!Valid(e)) continue;
			std::uint8_t stage = static_cast<std::uint8_t>(e.stage), physical = static_cast<std::uint8_t>(e.physicalStage);
			std::uint8_t suspended = e.suspended;
			if (!write(e.vehicle) || !write(e.vehicleBase) || !write(e.rider) || !write(e.riderBase)
				|| !write(e.quest) || !write(e.world) || !write(e.revision) || !write(e.progress)
				|| !write(e.seconds) || !write(e.physicalProgress) || !write(stage) || !write(physical)
				|| !write(e.direction) || !write(e.physicalDirection) || !write(suspended) || !write(e.handoff) || !write(e.observedSeconds)
				|| !write(e.trip) || !write(e.legs) || !write(e.markers[0]) || !write(e.markers[1])
				|| !write(e.physicalTrip) || !write(e.physicalLegs)) {
				Log("journey: save interrupted");
				return;
			}
		}
	}

	static bool ReadEntry(NVSESerializationInterface* ser, unsigned version, unsigned revision, Entry& e)
	{
		std::uint8_t stage = 0, physical = 0, suspended = 0;
		auto read = [&](auto& v) { return ser->ReadRecordData(&v, sizeof v) == sizeof v && revision == s_revision; };
		if (!read(e.vehicle) || !read(e.vehicleBase) || !read(e.rider) || !read(e.riderBase)
			|| !read(e.quest) || !read(e.world) || !read(e.revision) || !read(e.progress)
			|| !read(e.seconds) || !read(e.physicalProgress) || !read(stage) || !read(physical)
			|| !read(e.direction) || !read(e.physicalDirection) || !read(suspended) || !read(e.handoff) || !read(e.observedSeconds)
			|| (version >= 2 && !read(e.trip))
			|| (version >= 3 && (!read(e.legs) || !read(e.markers[0]) || !read(e.markers[1])))
			|| (version >= 4 && (!read(e.physicalTrip) || !read(e.physicalLegs)))) return false;
		if (version < 4) {
			e.physicalTrip = e.trip;
			e.physicalLegs = e.legs;
		}
		e.stage = static_cast<Stage>(stage); e.physicalStage = static_cast<Stage>(physical);
		e.suspended = suspended != 0;
		if (!Valid(e) || suspended > 1) { Log("journey: rejected invalid trip"); return false; }
		bool missing = false;
		for (auto* id : { &e.vehicle, &e.vehicleBase, &e.rider, &e.riderBase, &e.quest, &e.world }) {
			if (!*id) { missing = true; continue; }
			UInt32 mapped = 0;
			bool found = ser->ResolveRefID(*id, &mapped);
			if (revision != s_revision) return false;
			if (!found || !mapped) missing = true;
			*id = found ? mapped : 0;
		}
		//a lost marker is recreated by the controller, it does not end the journey
		for (auto& marker : e.markers) {
			UInt32 mapped = 0;
			bool found = marker && ser->ResolveRefID(marker, &mapped);
			if (revision != s_revision) return false;
			marker = found ? mapped : 0;
		}
		if (missing) {
			e.stage = Stage::Finished;
			if (!e.vehicleBase) e.vehicle = 0;
			if (!e.riderBase) e.rider = 0;
			Log("journey: saved form unavailable, surviving references retire");
		}
		return Valid(e);
	}

	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		Clear();
		unsigned revision = s_revision;
		if (!ser || !ser->ReadRecordData || !ser->ResolveRefID || version < 1 || version > kVersion) {
			Log("journey: rejected record version %u length %u", version, length);
			return;
		}
		std::uint8_t count = 1;
		if (version < 3) {
			if (length != (version == 1 ? kBytesV1 : kBytesV2)) { Log("journey: rejected record version %u length %u", version, length); return; }
		}
		else {
			if (length < 1 || ser->ReadRecordData(&count, 1) != 1 || revision != s_revision
				|| !count || count > kMaxEntries || length != 1 + count * (version == 3 ? kEntryBytesV3 : kEntryBytes)) {
				Log("journey: rejected record version %u length %u", version, length);
				return;
			}
		}
		unsigned stored = 0;
		for (unsigned i = 0; i < count; ++i) {
			Entry e;
			if (!ReadEntry(ser, version, revision, e)) return;
			if (revision != s_revision) return;
			s_entries[stored++] = e;
			Log("journey: loaded bike %08X rider %08X stage %u legs %u", e.vehicle, e.rider, unsigned(e.stage), unsigned(e.legs));
		}
		++s_revision;
	}
}
