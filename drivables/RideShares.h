#pragma once

#include <cstdint>
#include <cstdio>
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
		//false for a base whose group the mix or the rides choice turns off, every spawn source asks before it places a ride
		bool RideAllowed(UInt32 baseFormID);
		struct Table;
		//a worldspace's own table, which replaces the [Traffic] one until it is cleared with null
		void SetWorldTable(const Table* table);
		//the [Traffic] mix as shipped and as the player set it in F10, the player's also scales a world's table
		const Table& ShippedTable();
		const Table& PlayerTable();
		//false when it could not be saved, the mix still holds for the session. unsaved holds it until the next save
		bool SetPlayerTable(const Table& table, bool save = true);
		bool WorldTableActive();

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

		inline std::string Format(const Table& table)
		{
			std::string out;
			char number[32];
			for (const GroupShare& group : table.groups) {
				std::snprintf(number, sizeof number, "%g", group.share);
				if (!out.empty()) out += ',';
				out += group.name + ':' + number;
			}
			return out;
		}

		//the player's table over the shipped one, a shipped group the player's lacks keeps its shipped share
		inline Table Merged(const Table& shipped, const Table& player)
		{
			Table out = player;
			out.ungrouped = shipped.ungrouped;
			for (const GroupShare& group : shipped.groups) {
				bool listed = false;
				for (const GroupShare& known : out.groups)
					if (SameName(known.name, group.name)) listed = true;
				if (!listed) out.groups.push_back(group);
			}
			return out;
		}

		//a world's table follows the player's change to each group: scaled by it, or off where the player turned it off
		inline Table Scaled(const Table& world, const Table& shipped, const Table& player)
		{
			Table out = world;
			for (GroupShare& group : out.groups) {
				double from = ShareOf(shipped, group.name), to = ShareOf(player, group.name);
				if (to == from) continue;
				group.share = from > 0 ? group.share * to / from : to > 0 ? group.share
																		  : 0;
			}
			return out;
		}

		//which rides the roads carry: every group, the Horse group alone, or every group but it
		enum Rides : std::uint32_t {
			kRidesAll,
			kRidesHorses,
			kRidesNoHorses,
			kRidesCount
		};
		constexpr const char* kHorseGroup = "Horse";

		inline bool Included(const std::string& group, Rides rides)
		{
			bool horse = SameName(group, kHorseGroup);
			return rides == kRidesHorses ? horse : rides != kRidesNoHorses || !horse;
		}

		inline double ShareOf(const Table& table, const std::string& group, Rides rides)
		{
			return Included(group, rides) ? ShareOf(table, group) : 0;
		}

		//a group's percent of the grouped riders the rides choice lets on the roads
		inline double Percent(const Table& table, size_t index, Rides rides)
		{
			if (index >= table.groups.size()) return 0;
			double total = 0;
			for (const GroupShare& group : table.groups) total += ShareOf(table, group.name, rides);
			return total > 0 ? ShareOf(table, table.groups[index].name, rides) * 100 / total : 0;
		}

		//the most one group takes while another is on, so the others never fall to off by being crowded out
		constexpr double kCrowdedPercent = 99;

		//one group set to a percent of the roads the rides choice allows, the others on them rescaled to fill the rest.
		//the groups it leaves out keep their part of the whole mix, the only group on stays at 100 until it is turned
		//off and comes back on at the alone share
		inline Table WithPercent(const Table& table, size_t index, double percent, Rides rides, double alone = 100)
		{
			Table out = table;
			if (index >= out.groups.size() || !Included(out.groups[index].name, rides)) return out;
			percent = percent < 0 ? 0 : percent > 100 ? 100
													  : percent;
			double own = table.groups[index].share, others = 0, left = 0;
			for (size_t i = 0; i < table.groups.size(); i++)
				if (i != index) (Included(table.groups[i].name, rides) ? others : left) += table.groups[i].share;
			if (!(others > 0)) {
				out.groups[index].share = !(percent > 0) ? 0 : own > 0 ? own
																	   : alone;
				return out;
			}
			if (percent > kCrowdedPercent) percent = kCrowdedPercent;
			//the table comes out adding up to 100 with the rides choice's groups holding the part of it they had
			double total = own + others + left, part = (own + others) / total;
			for (size_t i = 0; i < out.groups.size(); i++) {
				GroupShare& group = out.groups[i];
				if (i == index) group.share = percent * part;
				else if (Included(group.name, rides)) group.share *= (100 - percent) * part / others;
				else group.share *= 100 / total;
			}
			return out;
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
