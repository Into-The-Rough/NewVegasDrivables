#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "drivables/FormName.h"
#include "drivables/Log.h"
#include "drivables/RideShares.h"
#include "drivables/SceneApi.h"
#include "drivables/UserSettings.h"
#include "drivables/VehicleProfiles.h"
#include <cstdio>
#include <cstdlib>

namespace Drivables
{
	namespace RideShares
	{
		constexpr const char* kDefaultShares = "Bicycle:76,Horse:22,Comedy:2,Wheelchair:0.5";
		constexpr double kDefaultUngroupedShare = 1.0;

		static Table s_table, s_player, s_world;
		//the player's worldspace profile, null rides the player's [Traffic] table
		static const Table* s_worldTable = nullptr;
		static Rides s_rides = kRidesAll;

		static double Roll()
		{
			return (double)rand() / ((double)RAND_MAX + 1.0);
		}

		void ReadSettings(const char* iniPath)
		{
			char list[512];
			GetPrivateProfileStringA("Traffic", "sRideShares", kDefaultShares, list, sizeof list, iniPath);
			unsigned bad = Parse(list, s_table);
			char number[64], fallback[64];
			snprintf(fallback, sizeof fallback, "%g", kDefaultUngroupedShare);
			GetPrivateProfileStringA("Traffic", "fUngroupedShare", fallback, number, sizeof number, iniPath);
			double ungrouped = kDefaultUngroupedShare;
			if (!ParseShare(number, ungrouped)) {
				Log("traffic: invalid fUngroupedShare=%s, %g kept", number, kDefaultUngroupedShare);
				ungrouped = kDefaultUngroupedShare;
			}
			s_table.ungrouped = ungrouped;
			if (bad) Log("traffic: sRideShares skipped %u malformed pairs", bad);
			for (const GroupShare& group : s_table.groups)
				Log("traffic: ride group %s share %g", group.name.c_str(), group.share);
			Log("traffic: ungrouped ride share %g", s_table.ungrouped);
			std::vector<std::string> profileGroups;
			for (const VehicleProfiles::Entry& entry : VehicleProfiles::Entries())
				profileGroups.push_back(entry.cfg.trafficGroup);
			Audit audit = AuditGroups(s_table, profileGroups);
			for (const std::string& group : audit.unused)
				Log("traffic: warning, sRideShares names group %s that no profile uses", group.c_str());
			for (const std::string& group : audit.unlisted)
				Log("traffic: warning, profile group %s is missing from sRideShares, it weighs as ungrouped", group.c_str());
			std::string mine = UserSettings::Read(UserSettings::kTrafficShares);
			Table player;
			if (!mine.empty() && (Parse(mine, player) || player.groups.empty())) {
				Log("traffic: F10 ride mix %s unreadable, the shipped mix applies", mine.c_str());
				player = s_table;
			}
			s_player = Merged(s_table, player);
			if (Format(s_player) != Format(s_table)) Log("traffic: F10 ride mix %s", Format(s_player).c_str());
			SetWorldTable(s_worldTable);
		}

		static const Table& Active() { return s_worldTable ? s_world : s_player; }

		void SetWorldTable(const Table* table)
		{
			s_worldTable = table;
			if (table) s_world = Scaled(*table, s_table, s_player);
		}

		const Table& ShippedTable() { return s_table; }

		const Table& PlayerTable() { return s_player; }

		bool WorldTableActive() { return s_worldTable != nullptr; }

		bool SetPlayerTable(const Table& table, bool save)
		{
			s_player = Merged(s_table, table);
			SetWorldTable(s_worldTable);
			if (!save) return true;
			std::string text = Format(s_player);
			UserSettings::Set(UserSettings::kTrafficShares, text.c_str());
			bool saved = UserSettings::Flush();
			Log("traffic: F10 ride mix %s%s", text.c_str(), saved ? "" : ", not saved");
			return saved;
		}

		void SetRides(UInt32 rides) { s_rides = rides < kRidesCount ? (Rides)rides : kRidesAll; }

		UInt32 CurrentRides() { return s_rides; }

		bool GroupEnabled(const char* group) { return ShareOf(Active(), group ? group : "", s_rides) > 0; }

		bool RideAllowed(UInt32 baseFormID)
		{
			Config* profile = baseFormID ? ProfileForForm(baseFormID) : nullptr;
			return !profile || GroupEnabled(profile->trafficGroup);
		}

		UInt32 PickRide(const std::vector<UInt32>& pool, const char* source)
		{
			std::vector<Member> members;
			members.reserve(pool.size());
			for (UInt32 id : pool) {
				Config* profile = id ? ProfileForForm(id) : nullptr;
				members.push_back({ id, profile ? profile->trafficGroup : "" });
			}
			Pick pick;
			if (!Choose(Active(), members, Roll(), Roll(), pick, s_rides)) {
				Log("%s: no ride in a pool of %u carries a share", source, (UInt32)pool.size());
				return 0;
			}
			const char* name = FormFullName(LookupForm(pick.formID));
			Log("%s: ride group %s share %g (%.1f%% of this pool, %u bases) picked %08X %s",
				source, pick.group.empty() ? "(none)" : pick.group.c_str(), pick.share,
				pick.chance * 100.0, pick.groupMembers, pick.formID, name ? name : "");
			return pick.formID;
		}
	}
}
