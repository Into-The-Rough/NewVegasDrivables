#include "commands/SeatCommands.h"
#include "nvse/PluginAPI.h"
#include "nvse/CommandTable.h"
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/PlayerSeat.h"
#include "drivables/RouteRecorder.h"
#include "drivables/RideApi.h"
#include "drivables/Log.h"
#include <cstdarg>
#include <cstring>

namespace Drivables {
	static NVSEScriptInterface* s_seatScript = nullptr;
	constexpr ParamInfo kParams_SeatPlayer[] = {{"seat", kParamType_Integer, 1}, {"vehicle", kParamType_ObjectRef, 1}};
	constexpr ParamInfo kParams_RecordRoute[] = {{"route name", kParamType_String, 1}};
	DEFINE_COMMAND_PLUGIN(DrvSeatPlayer, 0, kParams_SeatPlayer);
	constexpr ParamInfo kParams_MarkRoute[] = {{"mark name", kParamType_String, 0}, {"wait seconds", kParamType_Float, 1}};
	constexpr ParamInfo kParams_ContinueRide[] = {{"vehicle", kParamType_ObjectRef, 1}};
	DEFINE_COMMAND_PLUGIN(DrvRecordRoute, 0, kParams_RecordRoute);
	DEFINE_COMMAND_PLUGIN(DrvMarkRoute, 0, kParams_MarkRoute);
	DEFINE_COMMAND_PLUGIN(DrvContinueRide, 0, kParams_ContinueRide);

	static void SeatConsole(const char* format, ...)
	{
		//gameapi.cpp is not linked, native print takes format + va_list, ret 8
		auto* console = CdeclCall<ConsoleManager*>(0x71B160, false);
		if (!console) return;
		va_list args;
		va_start(args, format);
		ThisCall(0x71D0A0, console, format, args);
		va_end(args);
	}

	//1 when the seat is taken or waits on a ride still getting ready, 0 when refused
	bool Cmd_DrvSeatPlayer_Execute(COMMAND_ARGS)
	{
		*result = 0;
		UInt32 seat = 0;
		TESForm* form = nullptr;
		if (!s_seatScript || !s_seatScript->ExtractArgsEx(EXTRACT_ARGS_EX, &seat, &form)) return true;
		TESObjectREFR* vehicle = form && form->GetIsReference() ? (TESObjectREFR*)form : thisObj;
		const char* error = nullptr;
		if (!PlayerSeat::Request(vehicle, seat, &error)) {
			Log("DrvSeatPlayer refused: %s", error ? error : "no reason");
			SeatConsole("DrvSeatPlayer: %s", error ? error : "refused.");
			return true;
		}
		*result = 1;
		if (PlayerSeat::Seat()) SeatConsole("DrvSeatPlayer: seat %u taken.", PlayerSeat::Seat());
		else SeatConsole("DrvSeatPlayer: the seat is taken once the ride pulls away.");
		return true;
	}

	//with a name a recording begins, with none the one running is written, the points written are returned
	bool Cmd_DrvRecordRoute_Execute(COMMAND_ARGS)
	{
		*result = 0;
		char name[0x4000] = {};
		if (!s_seatScript || !s_seatScript->ExtractArgsEx(EXTRACT_ARGS_EX, name)) return true;
		char running[96];
		strcpy_s(running, RouteRecorder::Name());
		unsigned written = RouteRecorder::Active() ? RouteRecorder::End() : 0;
		if (written)
			SeatConsole("DrvRecordRoute: %u points written to Data\\config\\drivables\\routes\\%s.txt", written, running);
		if (!name[0]) {
			*result = written;
			if (!written) SeatConsole("DrvRecordRoute: DrvRecordRoute <name> starts a recording, DrvRecordRoute alone writes it.");
			return true;
		}
		const char* error = nullptr;
		if (!RouteRecorder::Begin(name, &error)) {
			SeatConsole("DrvRecordRoute: %s", error ? error : "refused.");
			return true;
		}
		*result = 1;
		SeatConsole("DrvRecordRoute: recording %s. Go along the route, then DrvRecordRoute alone writes it.", name);
		return true;
	}

	//the spot the player is at becomes a mark of the route being recorded: no wait passes it, a wait stands there that
	//many seconds, a wait below zero stands until DrvContinueRide
	bool Cmd_DrvMarkRoute_Execute(COMMAND_ARGS)
	{
		*result = 0;
		char name[0x4000] = {};
		float wait = 0;
		if (!s_seatScript || !s_seatScript->ExtractArgsEx(EXTRACT_ARGS_EX, name, &wait)) return true;
		const char* error = nullptr;
		if (!RouteRecorder::Mark(name, wait, &error)) {
			SeatConsole("DrvMarkRoute: %s", error ? error : "refused.");
			return true;
		}
		*result = 1;
		if (wait > 0) SeatConsole("DrvMarkRoute: a ride stands at %s for %.1f seconds.", name, wait);
		else if (wait < 0) SeatConsole("DrvMarkRoute: a ride stands at %s until DrvContinueRide.", name);
		else SeatConsole("DrvMarkRoute: a ride passes %s.", name);
		return true;
	}

	//1 when the ride stood at a route stop and drives on
	bool Cmd_DrvContinueRide_Execute(COMMAND_ARGS)
	{
		*result = 0;
		TESForm* form = nullptr;
		if (!s_seatScript || !s_seatScript->ExtractArgsEx(EXTRACT_ARGS_EX, &form)) return true;
		TESObjectREFR* vehicle = form && form->GetIsReference() ? (TESObjectREFR*)form : thisObj;
		//with no vehicle named the ride that carries the player is meant
		UInt32 vehicleID = vehicle ? vehicle->refID : PlayerSeat::Vehicle();
		if (vehicleID && ContinueRide(vehicleID)) *result = 1;
		else SeatConsole("DrvContinueRide: the ride stands at no route stop.");
		return true;
	}

	bool RegisterSeatCommands(const NVSEInterface* nvse)
	{
		s_seatScript = (NVSEScriptInterface*)nvse->QueryInterface(kInterface_Script);
		if (!s_seatScript) return false;
		nvse->SetOpcodeBase(0x40EC);
		bool ok = nvse->RegisterCommand(&kCommandInfo_DrvSeatPlayer);
		ok &= nvse->RegisterCommand(&kCommandInfo_DrvRecordRoute);
		ok &= nvse->RegisterCommand(&kCommandInfo_DrvMarkRoute);
		ok &= nvse->RegisterCommand(&kCommandInfo_DrvContinueRide);
		Log("seat commands %s at 0x40EC", ok ? "registered" : "FAILED");
		return ok;
	}
}
