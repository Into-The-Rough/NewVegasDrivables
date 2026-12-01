#include "VehicleSettingsIdentity.h"
#include <algorithm>
#include <cctype>
#include <cstdio>

namespace Drivables::VehicleSettingsIdentity
{
	static std::map<std::string, std::string> s_aliases;

	std::string StableID(const std::string& plugin, UInt32 localForm)
	{
		std::string owner = plugin;
		for (char& c : owner) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
		//encode punctuation so distinct filenames cannot collapse to one identity
		std::string name;
		if (owner == "new vegas drivables.esm") name = "drivables";
		else {
			name = "legacy.";
			for (unsigned char c : owner) {
				if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) name += c;
				else { char encoded[4]; std::snprintf(encoded, sizeof(encoded), "_%02x", c); name += encoded; }
			}
		}
		char suffix[24]; std::snprintf(suffix, sizeof(suffix), ":form-%06lx", localForm);
		return name + suffix;
	}

	void Bind(const std::string& legacySection, const std::string& stableID)
	{
		s_aliases.emplace(legacySection, stableID);
	}

	std::string Resolve(const std::string& section)
	{
		auto found = s_aliases.find(section);
		return found == s_aliases.end() ? section : found->second;
	}

	void Migrate(std::vector<RawVehicleConfig>& values)
	{
		auto next = values;
		for (const auto& value : values) {
			const auto id = Resolve(value.section);
			if (id == value.section) continue;
			auto target = std::find_if(next.begin(), next.end(), [&](const auto& item) { return item.section == id; });
			if (target == next.end()) { next.push_back({}); target = next.end() - 1; target->section = id; }
			for (const auto& key : value.keys) {
				const auto exists = std::find_if(target->keys.begin(), target->keys.end(), [&](const auto& other) { return key.key == other.key; });
				if (exists == target->keys.end()) target->keys.push_back({id, key.key, key.value});
			}
		}
		next.erase(std::remove_if(next.begin(), next.end(), [](const auto& value) { return Resolve(value.section) != value.section; }), next.end());
		values.swap(next);
	}
	void MigrateCameraTrims(std::map<std::string, CameraTrim>& values)
	{
		const auto legacy = values;
		for (const auto& item : legacy) {
			const auto id = Resolve(item.first);
			if (id == item.first) continue;
			auto& target = values[id];
			if (!target.heightSet && item.second.heightSet) { target.height = item.second.height; target.heightSet = true; }
			if (!target.distSet && item.second.distSet) { target.dist = item.second.dist; target.distSet = true; }
			values.erase(item.first);
		}
	}
}
