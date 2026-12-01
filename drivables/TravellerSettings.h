#pragma once

#include <string>
#include <vector>

namespace Drivables::TravellerSettings
{
	struct Values
	{
		bool enabled = true, civilian = true, ncr = true, legion = true;
		float chance = 15;
	};

	const Values& Current();
	const Values& Requested();
	const std::vector<std::string>& Plugins();
	const std::vector<std::string>& Factions();
	void Init();
	void Reload();
	void Queue(const Values& values);
	bool ProcessPending();
	bool Pending();
	bool Saved();
}
