#include "commands/DirtCommands.h"
#include "nvse/PluginAPI.h"
#include "nvse/CommandTable.h"
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/ConfigMenu.h"
#include "drivables/EngineUI.h"
#include "drivables/VehicleDirt.h"
#include "drivables/Log.h"
#include <cmath>
#include <cstdarg>

namespace Drivables
{
	static NVSEScriptInterface* s_dirtScript = nullptr;
	constexpr ParamInfo kParams_Dirt[] = { { "percent", kParamType_Float, 0 } };
	DEFINE_COMMAND_PLUGIN(DrvSetDirt, 1, kParams_Dirt);

	static void DirtConsole(const char* format, ...)
	{
		//gameapi.cpp is not linked; native print takes format + va_list, ret 8
		auto* console = CdeclCall<ConsoleManager*>(0x71B160, false);
		if (!console) return;
		va_list args;
		va_start(args, format);
		ThisCall(0x71D0A0, console, format, args);
		va_end(args);
	}

	bool Cmd_DrvSetDirt_Execute(COMMAND_ARGS)
	{
		*result = 0;
		if (!ConsoleVisible()) return true;
		UInt32 id = thisObj && thisObj->GetIsReference() && !thisObj->IsDeleted() ? thisObj->refID : 0;
		float percent = 0;
		if (!s_dirtScript || !s_dirtScript->ExtractArgsEx(EXTRACT_ARGS_EX, &percent)
			|| !std::isfinite(percent) || percent < 0 || percent > 100) {
			DirtConsole("DrvSetDirt: enter 0 to 100 (0 clean, 50 half, 100 full dirt).");
			return true;
		}
		Config config;
		if (!ConfigMenu::GetGlobalConfig(config) || !config.vehicleDust) {
			DirtConsole("DrvSetDirt: enable Dust in F10 first.");
			return true;
		}
		if (!VehicleDirt::SetForDebug(id, percent)) {
			DirtConsole("DrvSetDirt: select a loaded, uncrushed vehicle with dirt overlays.");
			return true;
		}
		*result = 1;
		Log("vehicle dust debug: ref %08X set %.2f%%", id, percent);
		DirtConsole("Vehicle %08X dirt: %.2f%%. Close the console to update.", id, percent);
		return true;
	}

	bool RegisterDirtCommands(const NVSEInterface* nvse)
	{
		s_dirtScript = (NVSEScriptInterface*)nvse->QueryInterface(kInterface_Script);
		if (!s_dirtScript) return false;
		nvse->SetOpcodeBase(0x40E4);
		bool ok = nvse->RegisterCommand(&kCommandInfo_DrvSetDirt);
		Log("dirt debug command %s at 0x40E4", ok ? "registered" : "FAILED");
		return ok;
	}
}
