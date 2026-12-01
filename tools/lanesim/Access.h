#pragma once
#include "Classes.h"
#include "RouteAccess.h"
#include <fstream>
#include <string>
#include <utility>
#include <vector>

//the manual route permissions beside the road files, read as the engine reads access.ini: a road's section names the
//classes allowed or excluded, both ways share the rule, a road without a section admits every class
namespace Sim {
	using Drivables::RouteAccess::Policy;

	struct Access {
		std::vector<std::pair<std::string, Policy>> roads;
	};

	inline std::string Lower(std::string s)
	{
		for (char& c : s)
			if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
		return s;
	}

	inline bool LoadAccess(const std::string& path, Access& out)
	{
		std::ifstream file(path);
		if (!file) return false;
		std::string line;
		Policy* current = nullptr;
		while (std::getline(file, line)) {
			std::string_view text = Drivables::RouteAccess::Trim(line);
			if (text.empty() || text.front() == ';') continue;
			if (text.front() == '[' && text.back() == ']') {
				out.roads.push_back({Lower(std::string(text.substr(1, text.size() - 2))), Policy()});
				current = &out.roads.back().second;
				continue;
			}
			size_t equals = text.find('=');
			if (!current || equals == std::string_view::npos) continue;
			auto name = Drivables::RouteAccess::Trim(text.substr(0, equals)), value = Drivables::RouteAccess::Trim(text.substr(equals + 1));
			if (Drivables::RouteAccess::Equal(name, "sReason")) continue;
			current->restricted = true;
			if (Drivables::RouteAccess::Equal(name, "sAllowedClasses")) current->valid = Drivables::RouteAccess::ParseClasses(value, current->allowed);
			else if (Drivables::RouteAccess::Equal(name, "sExcludedClasses")) current->valid = Drivables::RouteAccess::ParseClasses(value, current->excluded);
			else if (Drivables::RouteAccess::Equal(name, "sForwardOnlyClasses")) current->valid = Drivables::RouteAccess::ParseClasses(value, current->forwardOnly);
			else if (Drivables::RouteAccess::Equal(name, "sReverseOnlyClasses")) current->valid = Drivables::RouteAccess::ParseClasses(value, current->reverseOnly);
			else if (Drivables::RouteAccess::Equal(name, "sOpposingClearClasses")) current->valid = Drivables::RouteAccess::ParseClasses(value, current->opposingClear);
		}
		return true;
	}

	//the policy of the road file at key, the set's folder and the road's name as the engine keys it
	inline Policy PolicyOf(const Access& access, const std::string& key)
	{
		std::string want = Drivables::RouteAccess::RoadKey(key);
		for (const auto& road : access.roads)
			if (road.first == want) return road.second;
		return Policy();
	}

	inline bool Admits(const Policy& policy, const VehicleClass& cls)
	{
		return policy.Allows(Drivables::RouteAccess::ClassOf(cls.name));
	}

	inline bool AdmitsWay(const Policy& policy, const VehicleClass& cls, uint8_t direction)
	{
		return policy.AllowsWay(Drivables::RouteAccess::ClassOf(cls.name), direction);
	}

	//the half width the road is judged by, its widest admitted class's, as PatrolRoads::TrafficHalfWidth
	inline float TrafficHalfWidth(const Policy& policy)
	{
		float widest = 0;
		for (const VehicleClass& c : kClasses)
			if (Admits(policy, c)) widest = (std::max)(widest, c.halfWidth);
		return widest > 0 ? widest : kDefaultTrafficHalfWidth;
	}
}
