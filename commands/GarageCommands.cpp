#include "commands/GarageCommands.h"
#include "nvse/PluginAPI.h"
#include "nvse/CommandTable.h"
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/EngineUI.h"
#include "drivables/VehicleGarage.h"
#include "drivables/Log.h"
#include <cstdarg>

namespace Drivables {
	static NVSEScriptInterface* s_garageScript = nullptr;
	constexpr ParamInfo kParams_GarageVehicle[] = {{"vehicle", kParamType_ObjectRef, 1}};
	DEFINE_COMMAND_PLUGIN(DrvSendToGarage, 0, kParams_GarageVehicle);
	DEFINE_COMMAND_PLUGIN(DrvScrapVehicle, 0, kParams_GarageVehicle);

	static void GarageConsole(const char* format, ...)
	{
		if (!ConsoleVisible()) return;
		//gameapi.cpp is not linked, native print takes format + va_list
		auto* console = CdeclCall<ConsoleManager*>(0x71B160, false);
		if (!console) return;
		va_list args;
		va_start(args, format);
		ThisCall(0x71D0A0, console, format, args);
		va_end(args);
	}

	static UInt32 Vehicle(COMMAND_ARGS)
	{
		TESForm* form = nullptr;
		if (!s_garageScript || !s_garageScript->ExtractArgsEx(EXTRACT_ARGS_EX, &form)) return 0;
		TESForm* ref = form ? form : thisObj;
		return ref && ref->GetIsReference() ? ref->refID : 0;
	}

	bool Cmd_DrvSendToGarage_Execute(COMMAND_ARGS)
	{
		*result = 0;
		UInt32 id = Vehicle(PASS_COMMAND_ARGS);
		const char* failure = "Select or name a vehicle you own.";
		if (id && VehicleGarage::SendToGarage(id, failure)) *result = 1;
		GarageConsole("DrvSendToGarage: %s", *result ? "sent to the garage." : failure);
		return true;
	}

	bool Cmd_DrvScrapVehicle_Execute(COMMAND_ARGS)
	{
		*result = 0;
		UInt32 id = Vehicle(PASS_COMMAND_ARGS);
		const char* failure = "Select or name a vehicle you own.";
		if (id && VehicleGarage::Scrap(id, failure)) *result = 1;
		GarageConsole("DrvScrapVehicle: %s", *result ? "scrapped." : failure);
		return true;
	}

	bool RegisterGarageCommands(const NVSEInterface* nvse)
	{
		s_garageScript = (NVSEScriptInterface*)nvse->QueryInterface(kInterface_Script);
		if (!s_garageScript) return false;
		nvse->SetOpcodeBase(0x40FD);
		bool ok = nvse->RegisterCommand(&kCommandInfo_DrvSendToGarage) && nvse->RegisterCommand(&kCommandInfo_DrvScrapVehicle);
		Log("garage commands %s at 0x40FD", ok ? "registered" : "FAILED");
		return ok;
	}
}
