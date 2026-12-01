#include "nvse/PluginAPI.h"
#include "TravellerLedger.h"
#include "Log.h"
#include <cmath>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Drivables::TravellerLedger
{
	constexpr UInt32 kVersion = 1, kEntryBytes = 25;
	static_assert(sizeof(UInt32) == 4 && sizeof(float) == 4);
	using Entries = std::unordered_map<UInt32, Entry>;
	using Rolls = std::unordered_map<UInt32, float>;
	static Entries s_entries;
	static Rolls s_groups;
	static unsigned s_generation = 0;

	static bool Valid(const Entry& entry)
	{
		return entry.leader && entry.rider && entry.riderBase && std::isfinite(entry.roll)
			&& entry.roll >= 0 && entry.roll < 100 && entry.fate <= Fate::RiderDead;
	}

	bool Get(UInt32 rider, Entry& out)
	{
		auto found = s_entries.find(rider);
		if (found == s_entries.end()) return false;
		out = found->second;
		return true;
	}

	bool Put(const Entry& entry)
	{
		if (!Valid(entry)) return false;
		auto found = s_entries.find(entry.rider);
		if (entry.horse && (found == s_entries.end() || found->second.horse != entry.horse)) {
			for (const auto& pair : s_entries)
				if (pair.second.horse == entry.horse && pair.first != entry.rider) return false;
		}
		if (found == s_entries.end()) {
			auto group = s_groups.find(entry.leader);
			if (s_entries.size() >= kMaxEntries || (group != s_groups.end() && group->second != entry.roll)) return false;
			s_entries.emplace(entry.rider, entry);
			s_groups.emplace(entry.leader, entry.roll);
		}
		else {
			const Entry& before = found->second;
			if (before.leader != entry.leader || before.riderBase != entry.riderBase || before.roll != entry.roll
				|| (before.fate != Fate::Available && entry.fate == Fate::Available)) return false;
			found->second = entry;
		}
		++s_generation;
		return true;
	}

	bool GroupRoll(UInt32 leader, float& roll)
	{
		auto found = s_groups.find(leader);
		if (found == s_groups.end()) return false;
		roll = found->second;
		return true;
	}

	unsigned CopyAttached(UInt32* riderKeys, unsigned cap)
	{
		if (!riderKeys) return 0;
		unsigned count = 0;
		for (const auto& pair : s_entries) {
			if (count == cap) break;
			if (pair.second.horse && pair.second.fate == Fate::Available) riderKeys[count++] = pair.first;
		}
		return count;
	}

	void Clear()
	{
		++s_generation;
		s_entries.clear();
		s_groups.clear();
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (!ser || !ser->OpenRecord || !ser->WriteRecordData) return;
		std::vector<Entry> snapshot;
		snapshot.reserve(s_entries.size());
		for (const auto& pair : s_entries) snapshot.push_back(pair.second);
		unsigned generation = s_generation;
		if (!ser->OpenRecord(kRecordType, kVersion) || generation != s_generation) return;
		auto write = [&](const auto& value) {
			return ser->WriteRecordData(&value, sizeof value) && generation == s_generation;
		};
		UInt32 count = (UInt32)snapshot.size();
		if (!write(count)) { Log("travellers: could not save decisions"); return; }
		for (const Entry& entry : snapshot) {
			UInt8 fate = (UInt8)entry.fate;
			if (!write(entry.leader) || !write(entry.rider) || !write(entry.riderBase) || !write(entry.horseBase)
				|| !write(entry.horse) || !write(entry.roll) || !write(fate)) {
				Log("travellers: could not save decisions");
				return;
			}
		}
	}

	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length)
	{
		Clear();
		unsigned generation = s_generation;
		if (!ser || !ser->ReadRecordData || !ser->ResolveRefID || version != kVersion || length < 4) {
			Log("travellers: rejected decision record version %u length %u", version, length);
			return;
		}
		auto read = [&](auto& value) {
			return ser->ReadRecordData(&value, sizeof value) == sizeof value && generation == s_generation;
		};
		UInt32 count = 0;
		if (!read(count) || count > kMaxEntries || length != 4 + count * kEntryBytes) {
			Log("travellers: rejected decision count %u length %u", count, length);
			return;
		}
		Entries entries;
		Rolls groups;
		std::unordered_set<UInt32> rawRiders, rawHorses, horses;
		entries.reserve(count);
		groups.reserve(count);
		auto resolve = [&](UInt32& id) {
			if (!id) return;
			UInt32 mapped = 0;
			bool found = ser->ResolveRefID(id, &mapped);
			id = found ? mapped : 0;
		};
		for (UInt32 i = 0; i < count; ++i) {
			Entry entry;
			UInt8 fate = 0;
			if (!read(entry.leader) || !read(entry.rider) || !read(entry.riderBase) || !read(entry.horseBase)
				|| !read(entry.horse) || !read(entry.roll) || !read(fate)) {
				Log("travellers: truncated decision record");
				return;
			}
			entry.fate = (Fate)fate;
			if (!Valid(entry) || !rawRiders.insert(entry.rider).second
				|| (entry.horse && !rawHorses.insert(entry.horse).second)) {
				Log("travellers: rejected invalid or repeated decision");
				return;
			}
			resolve(entry.leader);
			if (generation != s_generation) return;
			resolve(entry.rider);
			if (generation != s_generation) return;
			resolve(entry.riderBase);
			if (generation != s_generation) return;
			resolve(entry.horseBase);
			if (generation != s_generation) return;
			resolve(entry.horse);
			if (generation != s_generation) return;
			if (!entry.horseBase) entry.horse = 0;
			if (!entry.leader || !entry.rider || !entry.riderBase) continue;
			if (!entries.emplace(entry.rider, entry).second || groups.emplace(entry.leader, entry.roll).first->second != entry.roll
				|| (entry.horse && !horses.insert(entry.horse).second)) {
				Log("travellers: rejected remapped decision collision");
				return;
			}
		}
		s_entries.swap(entries);
		s_groups.swap(groups);
		++s_generation;
		Log("travellers: loaded %u decisions", (unsigned)s_entries.size());
	}
}
