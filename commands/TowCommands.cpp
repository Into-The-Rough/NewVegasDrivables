#include "commands/TowCommands.h"
#include "nvse/PluginAPI.h"
#include "nvse/CommandTable.h"
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/TowedRigs.h"
#include "drivables/HudApi.h"
#include "drivables/Log.h"
#include <cstdarg>

namespace Drivables {
	static NVSEScriptInterface* s_towScript = nullptr;

	constexpr ParamInfo kParams_CoupleTrailer[] = {
		{"tug", kParamType_ObjectRef, 1},
	};
	constexpr ParamInfo kParams_SpawnRig[] = {
		{"tug base", kParamType_AnyForm, 0},
		{"trailer base", kParamType_AnyForm, 0},
		{"driver base", kParamType_AnyForm, 1},
	};

	DEFINE_COMMAND_PLUGIN(DrvCoupleTrailer, 1, kParams_CoupleTrailer);
	DEFINE_COMMAND_PLUGIN(DrvSpawnRig, 0, kParams_SpawnRig);

	static void TowConsole(const char* format, ...)
	{
		auto* console = CdeclCall<ConsoleManager*>(0x71B160, false);
		if (!console) return;
		va_list args;
		va_start(args, format);
		ThisCall(0x71D0A0, console, format, args);
		va_end(args);
	}

	static void Refuse(const char* command, const char* error)
	{
		Log("%s refused: %s", command, error);
		CornerMessage(error);
		TowConsole("%s: %s", command, error);
	}

	bool Cmd_DrvCoupleTrailer_Execute(COMMAND_ARGS)
	{
		*result = 0;
		TESForm* tugForm = nullptr;
		if (!s_towScript || !s_towScript->ExtractArgsEx(EXTRACT_ARGS_EX, &tugForm)) return true;
		TESObjectREFR* trailer = thisObj && thisObj->GetIsReference() && !thisObj->IsDeleted() ? thisObj : nullptr;
		TESObjectREFR* tug = tugForm && tugForm->GetIsReference() ? (TESObjectREFR*)tugForm : nullptr;
		const char* error = nullptr;
		UInt32 coupled = TowedRigs::Hitch(trailer, tug, &error);
		if (!coupled) {
			Refuse("DrvCoupleTrailer", error ? error : "The trailer could not be hitched.");
			return true;
		}
		*(UInt32*)result = coupled;
		TowConsole("%08X goes onto the hitch of %08X once both stand ready", trailer->refID, coupled);
		return true;
	}

	bool Cmd_DrvSpawnRig_Execute(COMMAND_ARGS)
	{
		*result = 0;
		TESForm* tugBase = nullptr;
		TESForm* trailerBase = nullptr;
		TESForm* driverBase = nullptr;
		if (!s_towScript || !s_towScript->ExtractArgsEx(EXTRACT_ARGS_EX, &tugBase, &trailerBase, &driverBase)) return true;
		const char* error = nullptr;
		UInt32 tug = TowedRigs::SpawnRig(tugBase, trailerBase, driverBase, &error);
		if (!tug) {
			Refuse("DrvSpawnRig", error ? error : "The rig could not be spawned.");
			return true;
		}
		*(UInt32*)result = tug;
		TowConsole("rig %08X spawned ahead, its trailer is laid on the hitch once both stand ready", tug);
		return true;
	}

	bool RegisterTowCommands(const NVSEInterface* nvse)
	{
		s_towScript = (NVSEScriptInterface*)nvse->QueryInterface(kInterface_Script);
		//two slots in the suite's 0x4050-0x410F block, the 0x42D8 block is full
		nvse->SetOpcodeBase(0x40E9);
		bool ok = nvse->RegisterCommand(&kCommandInfo_DrvCoupleTrailer) && nvse->RegisterCommand(&kCommandInfo_DrvSpawnRig) && s_towScript;
		Log("tow commands %s at 0x40E9", ok ? "registered" : "FAILED");
		return ok;
	}
}
