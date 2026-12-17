#pragma once

#include "Config.h"
#include "dynamics/RaceFinish.h"

namespace Drivables::ConfigMenu
{
	struct VehicleProfile
	{
		UInt32 formID = 0;
		Config authored;
		Config shipped;
		char name[64] = {};
		char section[96] = {};
	};

	UInt32 GetProfileCount();
	UInt32 GetRiddenProfile();
	bool GetProfile(UInt32 index, VehicleProfile& profile);
	bool GetGlobalConfig(Config& config);
	bool CommitProfileOverride(UInt32 formID, const Config& authored);
	void ReloadGlobalConfig();
	void ReloadOverrides();
	bool ApplyGlobalOverride(Config& config);
	bool ApplyOverride(const char* section, Config& config);
	void Init(UInt32 toggleKey, float stickDeadzone);
	void RequestOpen();
	void RequestRaceSetup();
	void RequestHorseRename(UInt32 refID);
	bool UpdateInput();
	void ProcessPending();
	void QueueRender(bool loadingScreen);
	void SetRaceResults(const RaceFinish::Board& board, bool visible);
	void DrawQueued();
	void Close();
	bool IsOpen();
	UInt32 ToggleKey();
}
