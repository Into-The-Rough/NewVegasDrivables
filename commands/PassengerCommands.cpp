#include "commands/PassengerCommands.h"
#include "nvse/PluginAPI.h"
#include "nvse/CommandTable.h"
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/NpcPassengers.h"
#include "drivables/Log.h"
#include <cstdarg>

namespace Drivables {
	static NVSEScriptInterface* s_passengerScript = nullptr;
	constexpr ParamInfo kParams_AddPassenger[] = {{"npc base", kParamType_AnyForm, 0}, {"seat", kParamType_Integer, 1}};
	DEFINE_COMMAND_PLUGIN(DrvAddPassenger, 1, kParams_AddPassenger);

	static void PassengerConsole(const char* format, ...)
	{
		//gameapi.cpp is not linked, native print takes format + va_list, ret 8
		auto* console = CdeclCall<ConsoleManager*>(0x71B160, false);
		if (!console) return;
		va_list args;
		va_start(args, format);
		ThisCall(0x71D0A0, console, format, args);
		va_end(args);
	}

	bool Cmd_DrvAddPassenger_Execute(COMMAND_ARGS)
	{
		*(UInt32*)result = 0;
		TESForm* base = nullptr;
		UInt32 seat = 0;
		if (!s_passengerScript || !s_passengerScript->ExtractArgsEx(EXTRACT_ARGS_EX, &base, &seat)) {
			PassengerConsole("DrvAddPassenger: select a driven vehicle, then DrvAddPassenger <npc editor id> [seat 1-3].");
			return true;
		}
		TESObjectREFR* vehicle = thisObj && thisObj->GetIsReference() && !thisObj->IsDeleted() ? thisObj : nullptr;
		const char* error = nullptr;
		UInt32 actor = NpcPassengers::Add(vehicle, base, seat, &error);
		if (!actor) {
			Log("DrvAddPassenger refused: %s", error ? error : "no reason");
			PassengerConsole("DrvAddPassenger: %s", error ? error : "refused.");
			return true;
		}
		*(UInt32*)result = actor;
		PassengerConsole("DrvAddPassenger: passenger %08X seated.", actor);
		return true;
	}

	bool RegisterPassengerCommands(const NVSEInterface* nvse)
	{
		s_passengerScript = (NVSEScriptInterface*)nvse->QueryInterface(kInterface_Script);
		if (!s_passengerScript) return false;
		nvse->SetOpcodeBase(0x40EB);
		bool ok = nvse->RegisterTypedCommand(&kCommandInfo_DrvAddPassenger, kRetnType_Form);
		Log("passenger debug command %s at 0x40EB", ok ? "registered" : "FAILED");
		return ok;
	}
}
