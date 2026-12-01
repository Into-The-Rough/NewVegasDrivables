#pragma once

#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

//same spelling as internal/base_defs.h, so both may be included in either order
typedef unsigned long UInt32;

namespace Drivables
{
	namespace RideShares
	{
		void ReadSettings(const char* iniPath);
		bool GroupEnabled(const char* group);
		//iRides, the rides choice every pick and group check goes through
		void SetRides(UInt32 rides);
		UInt32 CurrentRides();
		//a vehicle base from the pool by group share, 0 when nothing in it can be picked
		UInt32 PickRide(const std::vector<UInt32>& pool, const char* source);
		struct Table;
		//a worldspace's own table, which replaces the [Traffic] one until it is cleared with null
		void SetWorldTable(const Table* table);

		struct GroupShare
		{
			std::string name;
			double share;
		};

		struct Table
		{
			std::vector<GroupShare> groups;
			double ungrouped = 1.0;
		};

		struct Member
		{
			std::uint32_t formID;
			std::string group;
		};

		struct Pick
		{
			std::uint32_t formID = 0;
			std::string group;
			double share = 0;
			double chance = 0;
			std::uint32_t groupMembers = 0;
		};

		inline bool SameName(const std::string& a, const std::string& b)
		{
			if (a.size() != b.size()) return false;
			for (size_t i = 0; i < a.size(); i++) {
				char x = a[i], y = b[i];
				if (x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
				if (y >= 'A' && y <= 'Z') y = (char)(y - 'A' + 'a');
				if (x != y) return false;
			}
			return true;
		}

		inline std::string Trim(const std::string& text)
		{
			size_t begin = text.find_first_not_of(" \t");
			if (begin == std::string::npos) return std::string();
			size_t end = text.find_last_not_of(" \t");
			return text.substr(begin, end - begin + 1);
		}

		//one rule for a group name, on a profile's sTrafficGroup and in sRideShares alike
		constexpr size_t kGroupNameCapacity = 32;
		inline bool GroupNameValid(const std::string& name)
		{
			return !name.empty() && name.size() < kGroupNameCapacity
				&& name.find_first_of(":, \t") == std::string::npos;
		}

		//a finite number from 0 to 1e9 with nothing after it but blanks
		inline bool ParseShare(const std::string& text, double& out)
		{
			std::string number = Trim(text);
			if (number.empty()) return false;
			char* stop = nullptr;
			double value = std::strtod(number.c_str(), &stop);
			if (!stop || *stop || !(value >= 0) || value > 1e9) return false;
			out = value;
			return true;
		}

		inline unsigned Parse(const std::string& text, Table& out)
		{
			out.groups.clear();
			unsigned bad = 0;
			size_t at = 0;
			while (at <= text.size()) {
				size_t end = text.find(',', at);
				if (end == std::string::npos) end = text.size();
				std::string pair = Trim(text.substr(at, end - at));
				at = end + 1;
				if (pair.empty()) continue;
				size_t colon = pair.find(':');
				std::string name = colon == std::string::npos ? std::string() : Trim(pair.substr(0, colon));
				std::string number = colon == std::string::npos ? std::string() : pair.substr(colon + 1);
				double share = 0;
				bool duplicate = false;
				for (const GroupShare& known : out.groups)
					if (SameName(known.name, name)) duplicate = true;
				if (!GroupNameValid(name) || !ParseShare(number, share) || duplicate) {
					bad++;
					continue;
				}
				out.groups.push_back({ name, share });
			}
			return bad;
		}

		struct Audit
		{
			std::vector<std::string> unused;
			std::vector<std::string> unlisted;
		};

		//groups the table names that no profile carries, and profile groups the table does not name
		inline Audit AuditGroups(const Table& table, const std::vector<std::string>& profileGroups)
		{
			Audit out;
			for (const GroupShare& known : table.groups) {
				bool used = false;
				for (const std::string& group : profileGroups)
					if (SameName(known.name, group)) used = true;
				if (!used) out.unused.push_back(known.name);
			}
			for (const std::string& group : profileGroups) {
				if (group.empty()) continue;
				bool listed = false;
				for (const GroupShare& known : table.groups)
					if (SameName(known.name, group)) listed = true;
				for (const std::string& seen : out.unlisted)
					if (SameName(seen, group)) listed = true;
				if (!listed) out.unlisted.push_back(group);
			}
			return out;
		}

		//a named group the table does not list weighs like a ride with no group
		inline double ShareOf(const Table& table, const std::string& group)
		{
			if (!group.empty())
				for (const GroupShare& known : table.groups)
					if (SameName(known.name, group)) return known.share;
			return table.ungrouped;
		}

		//which rides the roads carry: every group, the Horse group alone, or every group but it
		enum Rides : std::uint32_t {
			kRidesAll,
			kRidesHorses,
			kRidesNoHorses,
			kRidesCount
		};
		constexpr const char* kHorseGroup = "Horse";

		inline double ShareOf(const Table& table, const std::string& group, Rides rides)
		{
			bool horse = SameName(group, kHorseGroup);
			if (rides == kRidesHorses ? !horse : rides == kRidesNoHorses && horse) return 0;
			return ShareOf(table, group);
		}

		//rolls lie in [0,1), each base counts once and a ride with no group is a group of its own
		inline bool Choose(const Table& table, const std::vector<Member>& pool,
			double groupRoll, double memberRoll, Pick& out, Rides rides = kRidesAll)
		{
			struct Bucket
			{
				std::string group;
				double share;
				std::vector<std::uint32_t> members;
			};
			std::vector<Bucket> buckets;
			std::vector<std::uint32_t> seen;
			for (const Member& member : pool) {
				if (!member.formID) continue;
				bool repeat = false;
				for (std::uint32_t id : seen)
					if (id == member.formID) repeat = true;
				if (repeat) continue;
				seen.push_back(member.formID);
				Bucket* bucket = nullptr;
				if (!member.group.empty())
					for (Bucket& known : buckets)
						if (SameName(known.group, member.group)) bucket = &known;
				if (!bucket) {
					buckets.push_back({member.group, ShareOf(table, member.group, rides), {}});
					bucket = &buckets.back();
				}
				bucket->members.push_back(member.formID);
			}
			double total = 0;
			for (const Bucket& bucket : buckets) total += bucket.share;
			if (!(total > 0)) return false;
			if (groupRoll < 0) groupRoll = 0;
			if (memberRoll < 0) memberRoll = 0;
			double target = groupRoll * total;
			const Bucket* chosen = nullptr;
			double running = 0;
			for (const Bucket& bucket : buckets) {
				if (!(bucket.share > 0)) continue;
				chosen = &bucket;
				running += bucket.share;
				if (target < running) break;
			}
			size_t index = (size_t)(memberRoll * (double)chosen->members.size());
			if (index >= chosen->members.size()) index = chosen->members.size() - 1;
			out.formID = chosen->members[index];
			out.group = chosen->group;
			out.share = chosen->share;
			out.chance = chosen->share / total;
			out.groupMembers = (std::uint32_t)chosen->members.size();
			return true;
		}
	}
}
