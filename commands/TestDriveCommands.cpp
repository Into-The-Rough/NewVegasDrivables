#include "commands/TestDriveCommands.h"
#include "nvse/PluginAPI.h"
#include "nvse/CommandTable.h"
#include "nvse/GameAPI.h"
#include "drivables/PlayerDriveInput.h"
#include "drivables/Log.h"
#include <cmath>

namespace Drivables {
	static NVSEScriptInterface* s_testDriveScript = nullptr;
	constexpr ParamInfo kParams_TestDrive[] = {
		{"speed m/s", kParamType_Float, 0},
		{"frames", kParamType_Integer, 0},
	};
	DEFINE_COMMAND_PLUGIN(DrvTestDrive, 0, kParams_TestDrive);

	bool Cmd_DrvTestDrive_Execute(COMMAND_ARGS)
	{
		*result = 0;
		float speed = 0;
		SInt32 frames = 0;
		if (!s_testDriveScript || !s_testDriveScript->ExtractArgsEx(EXTRACT_ARGS_EX, &speed, &frames)
			|| !std::isfinite(speed) || speed < 0 || speed > 100 || frames < 0) return true;
		PlayerDriveInput::HoldTestDrive(speed, (UInt32)frames);
		*result = 1;
		Log("test drive: hold %.2f m/s for %d frames", speed, frames);
		return true;
	}

	bool RegisterTestDriveCommands(const NVSEInterface* nvse)
	{
		s_testDriveScript = (NVSEScriptInterface*)nvse->QueryInterface(kInterface_Script);
		if (!s_testDriveScript) return false;
		//0x5E10, a single slot outside the suite blocks, the 0x42D8 block is full
		nvse->SetOpcodeBase(0x5E10);
		bool ok = nvse->RegisterCommand(&kCommandInfo_DrvTestDrive);
		Log("test drive command %s at 0x5E10", ok ? "registered" : "FAILED");
		return ok;
	}
}
