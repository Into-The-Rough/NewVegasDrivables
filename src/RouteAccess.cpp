#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/SceneApi.h"
#include "drivables/VehicleProfiles.h"
#include "drivables/RideShares.h"
#include "drivables/Log.h"
#include "RouteAccess.h"
#include <cstdlib>
#include <cstring>

namespace Drivables::RouteAccess {
	constexpr const char* kPath = ".\\Data\\config\\drivables\\patrols\\access.ini";

	Policy Read(const char* file)
	{
		Policy policy;
		std::string key = RoadKey(file);
		char fields[4096] = {};
		DWORD length = GetPrivateProfileSectionA(key.c_str(), fields, sizeof(fields), kPath);
		if (length >= sizeof(fields) - 2) policy.valid = false;
		bool haveAllowed = false, haveExcluded = false, haveForward = false, haveReverse = false, haveOpposing = false;
		for (const char* p = fields; policy.valid && *p; p += strlen(p) + 1) {
			std::string_view field(p);
			size_t equals = field.find('=');
			if (equals == std::string_view::npos) {
				policy.valid = false;
				break;
			}
			auto name = Trim(field.substr(0, equals)), value = Trim(field.substr(equals + 1));
			if (Equal(name, "sReason")) continue;
			policy.restricted = true;
			if (Equal(name, "sAllowedClasses") && !haveAllowed) {
				haveAllowed = true;
				policy.valid = ParseClasses(value, policy.allowed);
			} else if (Equal(name, "sExcludedClasses") && !haveExcluded) {
				haveExcluded = true;
				policy.valid = ParseClasses(value, policy.excluded);
			} else if (Equal(name, "sForwardOnlyClasses") && !haveForward) {
				haveForward = true;
				policy.valid = ParseClasses(value, policy.forwardOnly);
			} else if (Equal(name, "sReverseOnlyClasses") && !haveReverse) {
				haveReverse = true;
				policy.valid = ParseClasses(value, policy.reverseOnly);
			} else if (Equal(name, "sOpposingClearClasses") && !haveOpposing) {
				haveOpposing = true;
				policy.valid = ParseClasses(value, policy.opposingClear);
			} else policy.valid = false;
		}
		if (!policy.valid) Log("route access: %s disabled, malformed access.ini policy", key.c_str());
		else if (policy.restricted) {
			char reason[256] = {};
			GetPrivateProfileStringA(key.c_str(), "sReason", "", reason, sizeof(reason), kPath);
			Log("route access: %s allowed %X excluded %X forward only %X reverse only %X opposing clear %X, %s", key.c_str(), policy.allowed, policy.excluded,
				policy.forwardOnly, policy.reverseOnly, policy.opposingClear, reason);
		}
		return policy;
	}

	uint32_t VehicleClass(uint32_t baseID)
	{
		const Config* config = baseID ? ProfileForForm(baseID) : nullptr;
		return config && config->routeClass ? config->routeClass : kUnclassified;
	}

	Pool Capture(uint32_t poolID, bool shares)
	{
		Pool pool;
		pool.shares = shares;
		TESForm* form = poolID ? LookupForm(poolID) : nullptr;
		if (!form) return pool;
		if (form->typeID != kFormType_BGSListForm) pool.forms.push_back(poolID);
		else {
			uint32_t visited = 0;
			for (auto it = static_cast<BGSListForm*>(form)->list.Begin(); it; ++it) {
				if (++visited > kMaxPool) {
					Log("route access: vehicle pool %08X exceeds %u entries", poolID, kMaxPool);
					pool.forms.clear();
					return pool;
				}
				if (TESForm* member = it.Get()) pool.forms.push_back(member->refID);
			}
		}
		std::vector<uint32_t> enabled;
		for (uint32_t id : pool.forms) {
			const Config* config = ProfileForForm(id);
			if (shares && !RideShares::GroupEnabled(config ? config->trafficGroup : "")) continue;
			enabled.push_back(id);
			pool.classes |= VehicleClass(id);
		}
		pool.forms.swap(enabled);
		return pool;
	}

	uint32_t Pick(const Pool& pool, const Policy& policy)
	{
		std::vector<uint32_t> eligible;
		for (uint32_t id : pool.forms)
			if (LookupForm(id) && policy.Allows(VehicleClass(id))) eligible.push_back(id);
		if (eligible.empty()) return 0;
		if (!pool.shares) return eligible[static_cast<size_t>(rand()) % eligible.size()];
		std::vector<UInt32> members(eligible.begin(), eligible.end());
		return RideShares::PickRide(members, "route access");
	}

	bool Plan(const Pool& leaders, const Pool& escorts, const Policy& policy, uint32_t count, Group& group)
	{
		group = {};
		if (!count || count > kMaxGroup) return false;
		for (uint32_t i = 0; i < count; ++i) {
			group.forms[i] = Pick(i ? escorts : leaders, policy);
			if (!group.forms[i]) {
				group = {};
				return false;
			}
			group.classes |= VehicleClass(group.forms[i]);
		}
		return true;
	}
}
