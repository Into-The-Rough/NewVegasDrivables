#include "commands/ModderCommands.h"
#include "nvse/PluginAPI.h"
#include "nvse/CommandTable.h"
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/RideApi.h"
#include "drivables/SeatOccupancy.h"
#include "drivables/HorseOwnership.h"
#include "drivables/EngineUI.h"
#include <cstdarg>
#include <cmath>
#include <climits>
#include <cstdint>

extern void Log(const char* fmt, ...);

ExpressionEvaluatorUtils s_expEvalUtils{};

namespace Drivables
{
	static NVSEScriptInterface* s_script = nullptr;
	static CommandInfo* s_itemCount = nullptr;

	void InitVehicleQueryPrimitives(NVSECommandTableInterface* commands)
	{
		s_itemCount = commands && commands->GetByName ? commands->GetByName("GetItemCount") : nullptr;
		Log("modder api: item count condition %s", s_itemCount && s_itemCount->eval ? "ready" : "unavailable");
	}

	SInt32 ReferenceItemCount(TESObjectREFR* ref, TESForm* item)
	{
		if (!ref || !item || !s_itemCount || !s_itemCount->eval) return 0;
		double count = 0;
		if (!s_itemCount->eval(ref, item, nullptr, &count) || !std::isfinite(count) || count <= 0) return 0;
		return count >= INT_MAX ? INT_MAX : (SInt32)count;
	}

	static UInt32 ActorID(TESObjectREFR* ref)
	{
		return ref && ref->IsActor() && !ref->IsDeleted() ? ref->refID : 0;
	}

	static UInt32 VehicleID(TESObjectREFR* ref)
	{
		return ref && !ref->IsDeleted() && IsDrivableRef(ref->refID) ? ref->refID : 0;
	}

	static UInt32 HorseID(TESObjectREFR* ref)
	{
		UInt32 refID = ActorID(ref);
		return refID && VehicleTypeForRef(refID) == kVehicleHorse ? refID : 0;
	}

	constexpr ParamInfo kParams_Vehicle[] = { {"vehicle", kParamType_ObjectRef, 0} };
	constexpr ParamInfo kParams_Seat[] = { {"seat", kParamType_Integer, 0} };
	constexpr ParamInfo kParams_Actor[] = { {"actor", kParamType_Actor, 0} };
	constexpr ParamInfo kParams_Trait[] = { {"trait", kParamType_Integer, 0} };
	constexpr ParamInfo kParams_HorseCommand[] = { {"command", kParamType_Integer, 0} };
	constexpr ParamInfo kParams_Name[] = { {"name", kNVSEParamType_String, 0} };
	constexpr ParamInfo kParams_Bond[] = { {"percent", kParamType_Float, 0} };

	enum HorseTrait : UInt32 { kTraitSpeed, kTraitEndurance, kTraitNerve };

	DEFINE_COMMAND_PLUGIN(DrvGetActorVehicle, 1, nullptr);
	DEFINE_COMMAND_PLUGIN(DrvGetVehicleDriver, 1, nullptr);
	DEFINE_CMD_COND_PLUGIN(IsPassenger, 1, nullptr);
	DEFINE_CMD_COND_PLUGIN(IsInVehicle, 1, kParams_Vehicle);
	DEFINE_CMD_COND_PLUGIN(IsDrivable, 1, nullptr);
	DEFINE_CMD_COND_PLUGIN(DrvGetVehicleType, 1, nullptr);
	DEFINE_CMD_COND_PLUGIN(DrvGetPassengerCount, 1, nullptr);
	DEFINE_COMMAND_PLUGIN(DrvGetPassenger, 1, kParams_Seat);
	DEFINE_CMD_COND_PLUGIN(DrvGetVehicleSpeed, 1, nullptr);
	DEFINE_CMD_COND_PLUGIN(IsEngineRunning, 1, nullptr);
	DEFINE_CMD_COND_PLUGIN(IsVehicleLocked, 1, nullptr);
	DEFINE_CMD_COND_PLUGIN(IsVehicleOccupied, 1, nullptr);
	DEFINE_CMD_COND_PLUGIN(IsVehicleWrecked, 1, nullptr);
	DEFINE_CMD_COND_PLUGIN(DrvGetVehicleCondition, 1, nullptr);
	DEFINE_CMD_COND_PLUGIN(DrvGetFuelCapacity, 1, nullptr);
	DEFINE_CMD_COND_PLUGIN(CanUseVehicle, 1, kParams_Actor);
	DEFINE_CMD_COND_PLUGIN(DrvGetVehicleUseFailure, 1, kParams_Actor);
	DEFINE_COMMAND_PLUGIN(DrvGetActiveHorse, 0, nullptr);
	DEFINE_CMD_COND_PLUGIN(IsStabled, 1, nullptr);
	DEFINE_CMD_COND_PLUGIN(DrvGetHorseCommand, 1, nullptr);
	DEFINE_COMMAND_PLUGIN(DrvSetHorseCommand, 1, kParams_HorseCommand);
	DEFINE_CMD_COND_PLUGIN(DrvGetHorseBond, 1, nullptr);
	DEFINE_CMD_COND_PLUGIN(DrvGetHorseTrait, 1, kParams_Trait);
	DEFINE_CMD_COND_PLUGIN(DrvGetHorseStamina, 1, nullptr);
	DEFINE_CMD_COND_PLUGIN(IsHorsePanicking, 1, nullptr);
	DEFINE_COMMAND_PLUGIN_EXP(DrvSetHorseName, 1, kParams_Name);
	//reserved slot keeps DrvSetHorseBond at 0x4317
	DEFINE_COMMAND_PLUGIN(DrvReserved4316, 0, nullptr);
	DEFINE_COMMAND_PLUGIN(DrvSetHorseBond, 1, kParams_Bond);

	static void AffinityConsole(const char* format, ...)
	{
		//gameapi.cpp is not linked; native print takes format + va_list, ret 8.
		auto* console = CdeclCall<ConsoleManager*>(0x71B160, false);
		if (!console) return;
		va_list args;
		va_start(args, format);
		ThisCall(0x71D0A0, console, format, args);
		va_end(args);
	}

	bool Cmd_DrvSetHorseBond_Execute(COMMAND_ARGS)
	{
		*result = 0;
		if (!ConsoleVisible()) return true;
		UInt32 horseID = HorseID(thisObj);
		float percent = 0;
		if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &percent)
			|| !std::isfinite(percent) || percent < 0 || percent > 100) {
			AffinityConsole("DrvSetHorseBond: enter a percentage from 0 to 100.");
			return true;
		}
		auto before = HorseAffinity::Get(horseID);
		if (!horseID || !HorseAffinity::SetForDebug(horseID, percent)) {
			AffinityConsole("DrvSetHorseBond: select a living horse registered in your stable.");
			return true;
		}
		auto after = HorseAffinity::Get(horseID);
		*result = 1;
		Log("horse affinity debug: %08X %u -> %u stage %s", horseID,
			before.bond, after.bond, HorseAffinityPolicy::Label(after.stage));
		AffinityConsole("Horse %08X affinity: %.2f%% -> %.2f%% (%s).", horseID,
			before.bond * .01, after.bond * .01, HorseAffinityPolicy::Label(after.stage));
		return true;
	}

	bool Cmd_DrvReserved4316_Execute(COMMAND_ARGS) { *result = 0; return true; }

#define REF_CONDITION(name, expression) \
	bool Cmd_##name##_Eval(COMMAND_ARGS_EVAL) { *result = (expression); return true; } \
	bool Cmd_##name##_Execute(COMMAND_ARGS) { return Cmd_##name##_Eval(thisObj, nullptr, nullptr, result); }

	REF_CONDITION(DrvGetVehicleSpeed, VehicleSpeed(VehicleID(thisObj)))
	REF_CONDITION(IsEngineRunning, VehicleEngineRunning(VehicleID(thisObj)))
	REF_CONDITION(IsVehicleLocked, IsVehicleLocked(VehicleID(thisObj)))
	REF_CONDITION(IsVehicleOccupied, VehicleDriver(VehicleID(thisObj)) || SeatOccupancy::Count(VehicleID(thisObj)))
	REF_CONDITION(IsVehicleWrecked, VehicleWrecked(VehicleID(thisObj)))
	REF_CONDITION(DrvGetVehicleCondition, VehicleCondition(VehicleID(thisObj)))
	REF_CONDITION(DrvGetFuelCapacity, VehicleFuelCapacity(VehicleID(thisObj)))
	REF_CONDITION(IsStabled, HorseOwnership::IsStabled(HorseID(thisObj)))
	REF_CONDITION(DrvGetHorseCommand, HorseID(thisObj) ? (int)HorseOwnership::GetCommand(thisObj->refID) : -1)
	REF_CONDITION(DrvGetHorseBond, HorseID(thisObj) ? HorseExperiencePolicy::Bond(HorseOwnership::Experience(thisObj->refID)) * 100.0f : -1)
	REF_CONDITION(DrvGetHorseStamina, HorseStaminaForRef(HorseID(thisObj)))
	REF_CONDITION(IsHorsePanicking, HorsePanicking(HorseID(thisObj)))

#undef REF_CONDITION

	bool Cmd_DrvGetActiveHorse_Execute(COMMAND_ARGS)
	{
		UInt32 horseID = HorseOwnership::ActiveHorseRefID();
		*(UInt32*)result = VehicleTypeForRef(horseID) == kVehicleHorse ? horseID : 0;
		return true;
	}

	bool Cmd_DrvSetHorseCommand_Execute(COMMAND_ARGS)
	{
		*result = 0;
		UInt32 horseID = HorseID(thisObj);
		UInt32 command = 0;
		if (s_script && s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &command)
			&& horseID && command <= HorseOwnership::kCommandWait)
			*result = HorseOwnership::SetCommand(horseID, (HorseOwnership::Command)command);
		return true;
	}

	static int HorseTraitValue(UInt32 refID, UInt32 trait)
	{
		if (VehicleTypeForRef(refID) != kVehicleHorse) return -1;
		const auto experience = HorseOwnership::Experience(refID);
		switch (trait) {
			case kTraitSpeed: return experience.speed;
			case kTraitEndurance: return experience.endurance;
			case kTraitNerve: return experience.nerve;
			default: return -1;
		}
	}

	bool Cmd_DrvGetHorseTrait_Eval(COMMAND_ARGS_EVAL)
	{
		*result = HorseTraitValue(HorseID(thisObj), (UInt32)(std::uintptr_t)arg1);
		return true;
	}

	bool Cmd_DrvGetHorseTrait_Execute(COMMAND_ARGS)
	{
		*result = -1;
		UInt32 horseID = HorseID(thisObj);
		UInt32 trait = 0;
		if (s_script && s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &trait))
			*result = HorseTraitValue(horseID, trait);
		return true;
	}

	bool Cmd_DrvSetHorseName_Execute(COMMAND_ARGS)
	{
		*result = 0;
		UInt32 horseID = HorseID(thisObj);
		if (!horseID || !s_expEvalUtils.CreateExpressionEvaluator) return true;
		PluginExpressionEvaluator args(PASS_COMMAND_ARGS);
		if (!args.ExtractArgs() || args.NumArgs() != 1) return true;
		PluginScriptToken* name = args.GetNthArg(0);
		if (name && name->CanConvertTo(kTokenType_String))
			*result = HorseOwnership::SetCustomName(horseID, name->GetString());
		return true;
	}

	bool Cmd_DrvGetVehicleUseFailure_Eval(COMMAND_ARGS_EVAL)
	{
		*result = VehicleUseFailure(VehicleID(thisObj), ActorID((TESObjectREFR*)arg1));
		return true;
	}

	bool Cmd_DrvGetVehicleUseFailure_Execute(COMMAND_ARGS)
	{
		*result = kUseInvalidActor;
		UInt32 vehicleID = VehicleID(thisObj);
		Actor* actor = nullptr;
		if (s_script && s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &actor))
			*result = VehicleUseFailure(vehicleID, ActorID(actor));
		return true;
	}

	bool Cmd_CanUseVehicle_Eval(COMMAND_ARGS_EVAL)
	{
		*result = VehicleUseFailure(VehicleID(thisObj), ActorID((TESObjectREFR*)arg1)) == kUseAllowed;
		return true;
	}

	bool Cmd_CanUseVehicle_Execute(COMMAND_ARGS)
	{
		*result = 0;
		UInt32 vehicleID = VehicleID(thisObj);
		Actor* actor = nullptr;
		if (s_script && s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &actor))
			*result = VehicleUseFailure(vehicleID, ActorID(actor)) == kUseAllowed;
		return true;
	}

	bool Cmd_DrvGetActorVehicle_Execute(COMMAND_ARGS)
	{
		*(UInt32*)result = ActorVehicle(ActorID(thisObj));
		return true;
	}

	bool Cmd_DrvGetVehicleDriver_Execute(COMMAND_ARGS)
	{
		*(UInt32*)result = VehicleDriver(VehicleID(thisObj));
		return true;
	}

	bool Cmd_IsPassenger_Eval(COMMAND_ARGS_EVAL)
	{
		*result = SeatOccupancy::OccupantVehicle(ActorID(thisObj)) != 0;
		return true;
	}

	bool Cmd_IsPassenger_Execute(COMMAND_ARGS)
	{
		return Cmd_IsPassenger_Eval(thisObj, nullptr, nullptr, result);
	}

	bool Cmd_IsInVehicle_Eval(COMMAND_ARGS_EVAL)
	{
		UInt32 vehicleID = VehicleID((TESObjectREFR*)arg1);
		*result = vehicleID && ActorVehicle(ActorID(thisObj)) == vehicleID;
		return true;
	}

	bool Cmd_IsInVehicle_Execute(COMMAND_ARGS)
	{
		*result = 0;
		UInt32 actorID = ActorID(thisObj);
		TESObjectREFR* vehicle = nullptr;
		if (s_script && s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &vehicle)) {
			UInt32 vehicleID = VehicleID(vehicle);
			*result = vehicleID && ActorVehicle(actorID) == vehicleID;
		}
		return true;
	}

	bool Cmd_IsDrivable_Eval(COMMAND_ARGS_EVAL)
	{
		*result = VehicleID(thisObj) != 0;
		return true;
	}

	bool Cmd_IsDrivable_Execute(COMMAND_ARGS)
	{
		return Cmd_IsDrivable_Eval(thisObj, nullptr, nullptr, result);
	}

	bool Cmd_DrvGetVehicleType_Eval(COMMAND_ARGS_EVAL)
	{
		*result = VehicleTypeForRef(VehicleID(thisObj));
		return true;
	}

	bool Cmd_DrvGetVehicleType_Execute(COMMAND_ARGS)
	{
		return Cmd_DrvGetVehicleType_Eval(thisObj, nullptr, nullptr, result);
	}

	bool Cmd_DrvGetPassengerCount_Eval(COMMAND_ARGS_EVAL)
	{
		*result = SeatOccupancy::Count(VehicleID(thisObj));
		return true;
	}

	bool Cmd_DrvGetPassengerCount_Execute(COMMAND_ARGS)
	{
		return Cmd_DrvGetPassengerCount_Eval(thisObj, nullptr, nullptr, result);
	}

	bool Cmd_DrvGetPassenger_Execute(COMMAND_ARGS)
	{
		*(UInt32*)result = 0;
		UInt32 vehicleID = VehicleID(thisObj);
		UInt32 seat = 0;
		if (s_script && s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &seat))
			*(UInt32*)result = IsDrivableRef(vehicleID) ? SeatOccupancy::At(vehicleID, seat) : 0;
		return true;
	}

	bool RegisterVehicleQueryCommands(const NVSEInterface* nvse)
	{
		s_script = (NVSEScriptInterface*)nvse->QueryInterface(kInterface_Script);
		if (nvse->InitExpressionEvaluatorUtils) nvse->InitExpressionEvaluatorUtils(&s_expEvalUtils);
		bool ok = nvse->RegisterTypedCommand(&kCommandInfo_DrvGetActorVehicle, kRetnType_Form);
		ok &= nvse->RegisterTypedCommand(&kCommandInfo_DrvGetVehicleDriver, kRetnType_Form);
		ok &= nvse->RegisterCommand(&kCommandInfo_IsPassenger);
		ok &= nvse->RegisterCommand(&kCommandInfo_IsInVehicle);
		ok &= nvse->RegisterCommand(&kCommandInfo_IsDrivable);
		ok &= nvse->RegisterCommand(&kCommandInfo_DrvGetVehicleType);
		ok &= nvse->RegisterCommand(&kCommandInfo_DrvGetPassengerCount);
		ok &= nvse->RegisterTypedCommand(&kCommandInfo_DrvGetPassenger, kRetnType_Form);
		return ok && s_script;
	}

	bool RegisterVehicleStateCommands(const NVSEInterface* nvse)
	{
		bool ok = nvse->RegisterCommand(&kCommandInfo_DrvGetVehicleSpeed);
		ok &= nvse->RegisterCommand(&kCommandInfo_IsEngineRunning);
		ok &= nvse->RegisterCommand(&kCommandInfo_IsVehicleLocked);
		ok &= nvse->RegisterCommand(&kCommandInfo_IsVehicleOccupied);
		ok &= nvse->RegisterCommand(&kCommandInfo_IsVehicleWrecked);
		ok &= nvse->RegisterCommand(&kCommandInfo_DrvGetVehicleCondition);
		ok &= nvse->RegisterCommand(&kCommandInfo_DrvGetFuelCapacity);
		ok &= nvse->RegisterCommand(&kCommandInfo_CanUseVehicle);
		ok &= nvse->RegisterCommand(&kCommandInfo_DrvGetVehicleUseFailure);
		return ok;
	}

	bool RegisterHorseCommands(const NVSEInterface* nvse)
	{
		bool ok = nvse->RegisterTypedCommand(&kCommandInfo_DrvGetActiveHorse, kRetnType_Form);
		ok &= nvse->RegisterCommand(&kCommandInfo_IsStabled);
		ok &= nvse->RegisterCommand(&kCommandInfo_DrvGetHorseCommand);
		ok &= nvse->RegisterCommand(&kCommandInfo_DrvSetHorseCommand);
		ok &= nvse->RegisterCommand(&kCommandInfo_DrvGetHorseBond);
		ok &= nvse->RegisterCommand(&kCommandInfo_DrvGetHorseTrait);
		ok &= nvse->RegisterCommand(&kCommandInfo_DrvGetHorseStamina);
		ok &= nvse->RegisterCommand(&kCommandInfo_IsHorsePanicking);
		ok &= nvse->RegisterCommand(&kCommandInfo_DrvSetHorseName);
		ok &= nvse->RegisterCommand(&kCommandInfo_DrvReserved4316);
		ok &= nvse->RegisterCommand(&kCommandInfo_DrvSetHorseBond);
		return ok;
	}
}
