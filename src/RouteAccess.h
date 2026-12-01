#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Drivables::RouteAccess {
	inline constexpr const char* kClasses[] = {
		"horse", "bicycle", "motorcycle", "car", "truck", "tracked", "monster_truck",
		"hover", "industrial", "other", "trailer", "aircraft", "boat"};
	constexpr uint32_t kUnclassified = 1;
	constexpr uint32_t kKnownClasses = ((1u << (sizeof(kClasses) / sizeof(*kClasses))) - 1) << 1;
	constexpr uint32_t kMaxPool = 512;
	constexpr uint32_t kMaxGroup = 4;

	inline std::string_view Trim(std::string_view value)
	{
		while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) value.remove_prefix(1);
		while (!value.empty() && (value.back() == ' ' || value.back() == '\t' || value.back() == '\r')) value.remove_suffix(1);
		return value;
	}

	inline bool Equal(std::string_view a, std::string_view b)
	{
		if (a.size() != b.size()) return false;
		for (size_t i = 0; i < a.size(); ++i) {
			char x = a[i], y = b[i];
			if (x >= 'A' && x <= 'Z') x += 'a' - 'A';
			if (y >= 'A' && y <= 'Z') y += 'a' - 'A';
			if (x != y) return false;
		}
		return true;
	}

	inline uint32_t ClassOf(std::string_view name)
	{
		for (uint32_t i = 0; i < sizeof(kClasses) / sizeof(*kClasses); ++i)
			if (Equal(Trim(name), kClasses[i])) return 1u << (i + 1);
		return 0;
	}

	inline bool ParseClasses(std::string_view text, uint32_t& mask)
	{
		mask = 0;
		do {
			size_t comma = text.find(',');
			uint32_t bit = ClassOf(text.substr(0, comma));
			if (!bit) return false;
			mask |= bit;
			if (comma == std::string_view::npos) return true;
			text.remove_prefix(comma + 1);
		} while (!text.empty());
		return false;
	}

	struct Policy {
		uint32_t allowed = kKnownClasses;
		uint32_t excluded = 0;
		//classes that ride the road one way only, forward or reverse along its file
		uint32_t forwardOnly = 0, reverseOnly = 0;
		//classes that start on the road only while none of them is running it the other way, so at any moment they run one
		//way and over time both
		uint32_t opposingClear = 0;
		bool restricted = false;
		bool valid = true;

		bool Allows(uint32_t classes) const
		{
			return valid && (classes & (restricted ? allowed & ~excluded : kKnownClasses | kUnclassified));
		}

		//whether any of the classes may ride the road the given way, 0 forward
		bool AllowsWay(uint32_t classes, uint8_t direction) const
		{
			return Allows(classes & ~(direction ? forwardOnly : reverseOnly));
		}

		bool AllowsAll(uint32_t classes) const
		{
			return valid && classes && !(classes & ~(restricted ? allowed & ~excluded : kKnownClasses | kUnclassified));
		}
	};

	inline bool Compatible(const Policy& policy, uint32_t leaders, uint32_t escorts)
	{
		return policy.Allows(leaders) && (!escorts || policy.Allows(escorts));
	}

	//the same for one way along the road, 0 forward
	inline bool CompatibleWay(const Policy& policy, uint32_t leaders, uint32_t escorts, uint8_t direction)
	{
		return policy.AllowsWay(leaders, direction) && (!escorts || policy.AllowsWay(escorts, direction));
	}

	inline std::string RoadKey(std::string_view file)
	{
		std::string key(file);
		for (char& c : key) {
			if (c == '\\') c = '/';
			if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
		}
		if (key.size() > 4 && key.compare(key.size() - 4, 4, ".txt") == 0) key.resize(key.size() - 4);
		return key;
	}

	struct Pool {
		std::vector<uint32_t> forms;
		uint32_t classes = 0;
		bool shares = false;
	};

	struct Group {
		uint32_t forms[kMaxGroup] = {};
		uint32_t classes = 0;
	};

	Policy Read(const char* file);
	uint32_t VehicleClass(uint32_t baseID);
	Pool Capture(uint32_t poolID, bool shares);
	uint32_t Pick(const Pool& pool, const Policy& policy);
	bool Plan(const Pool& leaders, const Pool& escorts, const Policy& policy, uint32_t count, Group& group);
}
