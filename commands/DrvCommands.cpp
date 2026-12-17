//script command surface for the multi-driver ride system, opcodes 0x42D8-0x42FB
#include "commands/DrvCommands.h"
#include "commands/ModderCommands.h"
#include "nvse/PluginAPI.h"
#include "nvse/CommandTable.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameScript.h"
#include "drivables/HorseAppearance.h"
#include "drivables/HorseCrap.h"
#include "drivables/RideApi.h"
#include "drivables/Racing.h"
#include "drivables/Encounters.h"
#include "drivables/VehicleAccess.h"

namespace Drivables { void CornerMessage(const char* msg); }

extern void Log(const char* fmt, ...);

namespace Drivables
{

static NVSEScriptInterface* s_script = nullptr;

//the sdk stub carries the event manager entries as bare void pointers,
//typed here from the xNVSE PluginAPI.h layout, RegisterEvent then DispatchEvent
typedef bool (*EvRegisterFn)(const char* name, UInt8 numParams, UInt8* paramTypes, UInt32 flags);
typedef bool (*EvDispatchFn)(const char* eventName, TESObjectREFR* thisObj, ...);
static EvDispatchFn s_dispatchRideEnd = nullptr;

constexpr UInt8 kEvParam_Int = 1;
constexpr UInt8 kEvParam_String = 2;
constexpr UInt8 kEvParam_AnyForm = 4;
constexpr UInt32 kEvFlag_FlushOnLoad = 1;

typedef TESForm* (__cdecl* LookupFormFn)(UInt32);
static const LookupFormFn LookupForm = (LookupFormFn)0x4839C0;	//LookupFormByID

static TESObjectREFR* AsRef(TESForm* form)
{
	if (!form || !form->GetIsReference()) return nullptr;
	return (TESObjectREFR*)form;
}

static Actor* AsActor(TESForm* form)
{
	if (!form || !form->IsActor()) return nullptr;
	return (Actor*)form;
}

constexpr ParamInfo kParams_DrvStartRide[] =
{
	{"vehicle", kParamType_ObjectRef, 0},
	{"driver", kParamType_Actor, 0},
	{"route file", kParamType_String, 1},
};

constexpr ParamInfo kParams_DrvStartRideTo[] =
{
	{"vehicle", kParamType_ObjectRef, 0},
	{"driver", kParamType_Actor, 0},
	{"destination", kParamType_ObjectRef, 0},
};

constexpr ParamInfo kParams_DrvStartChase[] =
{
	{"vehicle", kParamType_ObjectRef, 0},
	{"driver", kParamType_Actor, 0},
	{"target", kParamType_ObjectRef, 0},
};

constexpr ParamInfo kParams_DrvStopRide[] =
	{
		{"vehicle", kParamType_ObjectRef, 1},
		{"retain motion", kParamType_Integer, 1},
};

constexpr ParamInfo kParams_DrvVehicle[] =
{
	{"vehicle", kParamType_ObjectRef, 0},
};

constexpr ParamInfo kParams_DrvVehicleOptional[] =
{
	{"vehicle", kParamType_ObjectRef, 1},
};

constexpr ParamInfo kParams_DrvAddDriver[] =
{
	{"driver base", kParamType_AnyForm, 1},
};

constexpr ParamInfo kParams_DrvStartEncounter[] =
{
	{"encounter quest", kParamType_Quest, 0},
};

constexpr ParamInfo kParams_DrvSpawnVehicle[] =
	{
		{"vehicle base", kParamType_AnyForm, 0},
		{"at", kParamType_ObjectRef, 1},
		{"ahead", kParamType_Float, 1},
		{"right", kParamType_Float, 1},
};

constexpr ParamInfo kParams_DrvVehicleOptFloat[] =
{
	{"value", kParamType_Float, 0},
	{"vehicle", kParamType_ObjectRef, 1},
};

constexpr ParamInfo kParams_DrvVehicleOptInt[] =
{
	{"value", kParamType_Integer, 0},
	{"vehicle", kParamType_ObjectRef, 1},
};

constexpr ParamInfo kParams_DrvVehicleFloat[] =
{
	{"vehicle", kParamType_ObjectRef, 0},
	{"value", kParamType_Float, 0},
};

DEFINE_COMMAND_PLUGIN(DrvStartRide, 0, kParams_DrvStartRide);
DEFINE_COMMAND_PLUGIN(DrvRepairVehicle, 0, kParams_DrvVehicleOptional);
DEFINE_COMMAND_PLUGIN(DrvRefuel, 0, kParams_DrvVehicleOptional);
DEFINE_COMMAND_PLUGIN(DrvGetPlayerVehicle, 0, nullptr);
DEFINE_COMMAND_PLUGIN(DrvGetVehicleHealth, 0, kParams_DrvVehicleOptional);
DEFINE_COMMAND_PLUGIN(DrvGetFuel, 0, kParams_DrvVehicleOptional);
DEFINE_COMMAND_PLUGIN(DrvSetFuel, 0, kParams_DrvVehicleOptFloat);
DEFINE_COMMAND_PLUGIN(DrvSpawnVehicle, 0, kParams_DrvSpawnVehicle);
DEFINE_COMMAND_PLUGIN(DrvAddDriver, 0, kParams_DrvAddDriver);
DEFINE_COMMAND_PLUGIN(DrvStartEncounter, 0, kParams_DrvStartEncounter);
DEFINE_COMMAND_PLUGIN(DrvGetEncounterAlive, 0, kParams_DrvStartEncounter);
DEFINE_COMMAND_PLUGIN(DrvMount, 0, kParams_DrvVehicleOptional);
DEFINE_COMMAND_PLUGIN(DrvDismount, 0, nullptr);
DEFINE_COMMAND_PLUGIN(DrvRecoverVehicle, 0, kParams_DrvVehicleOptional);
DEFINE_COMMAND_PLUGIN(DrvDamageVehicle, 0, kParams_DrvVehicleOptFloat);
DEFINE_COMMAND_PLUGIN(DrvPopTyre, 0, kParams_DrvVehicleOptInt);
//reserved slot keeps later opcodes in place
DEFINE_COMMAND_PLUGIN(DrvReserved42F8, 0, nullptr);
DEFINE_COMMAND_PLUGIN(DrvSetVehicleLocked, 0, kParams_DrvVehicleOptInt);
DEFINE_COMMAND_PLUGIN(DrvSetHorseTack, 0, kParams_DrvVehicleOptInt);
DEFINE_COMMAND_PLUGIN(DrvStartRideTo, 0, kParams_DrvStartRideTo);
DEFINE_COMMAND_PLUGIN(DrvStartChase, 0, kParams_DrvStartChase);
DEFINE_COMMAND_PLUGIN(DrvStopRide, 0, kParams_DrvStopRide);
DEFINE_COMMAND_PLUGIN(DrvGetRideState, 0, kParams_DrvVehicle);
DEFINE_COMMAND_PLUGIN(DrvGetRideDriver, 0, kParams_DrvVehicle);
DEFINE_COMMAND_PLUGIN(DrvGetRideTarget, 0, kParams_DrvVehicle);
DEFINE_COMMAND_PLUGIN(DrvSetRideSpeed, 0, kParams_DrvVehicleFloat);
DEFINE_COMMAND_PLUGIN(DrvSetRideAggression, 0, kParams_DrvVehicleFloat);

constexpr ParamInfo kParams_DrvSetVehicleFault[] =
{
	{"reason", kParamType_String, 0},
	{"vehicle", kParamType_ObjectRef, 1},
};
DEFINE_COMMAND_PLUGIN(DrvSetVehicleFault, 0, kParams_DrvSetVehicleFault);
DEFINE_COMMAND_PLUGIN(DrvHasVehicleFault, 0, kParams_DrvVehicleOptional);
constexpr ParamInfo kParams_DrvSetVehicleRestoration[] =
{
	{"component", kParamType_ObjectID, 0},
	{"repair skill", kParamType_Integer, 0},
	{"vehicle", kParamType_ObjectRef, 1},
};
DEFINE_COMMAND_PLUGIN(DrvSetVehicleRestoration, 0, kParams_DrvSetVehicleRestoration);
DEFINE_COMMAND_PLUGIN(DrvRestoreVehicle, 0, kParams_DrvVehicleOptional);

DEFINE_CMD_COND_PLUGIN(IsDriving, 1, nullptr);
DEFINE_CMD_COND_PLUGIN(IsRiding, 1, nullptr);

bool Cmd_IsDriving_Eval(COMMAND_ARGS_EVAL)
{
	Actor* actor = AsActor(thisObj);
	*result = actor && ActorIsDriving(actor->refID);
	return true;
}

bool Cmd_IsDriving_Execute(COMMAND_ARGS)
{
	return Cmd_IsDriving_Eval(thisObj, nullptr, nullptr, result);
}

bool Cmd_IsRiding_Eval(COMMAND_ARGS_EVAL)
{
	Actor* actor = AsActor(thisObj);
	*result = actor && ActorIsRiding(actor->refID);
	return true;
}

bool Cmd_IsRiding_Execute(COMMAND_ARGS)
{
	return Cmd_IsRiding_Eval(thisObj, nullptr, nullptr, result);
}

bool Cmd_DrvStartRide_Execute(COMMAND_ARGS)
{
	*result = 0;
	TESForm* vehForm = nullptr;
	TESForm* drvForm = nullptr;
	char route[0x4000] = {};
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &vehForm, &drvForm, route))
		return true;
	TESObjectREFR* vehicle = AsRef(vehForm);
	if (!vehicle) return true;
	Actor* driver = nullptr;
	if (drvForm)
	{
		if (drvForm == vehForm) return true; //the vehicle cannot drive itself
		driver = AsActor(drvForm);
		if (!driver || driver == PlayerCharacter::GetSingleton()) return true;
	}
	RideRequest request;
	request.vehicle = vehicle;
	request.driver = driver;
	if (route[0])
	{
		request.routeFile = route;
		request.navMode = kNav_Route;
	}
	else request.navMode = kNav_Wander;
	const char* error = nullptr;
	if (StartRide(request, &error)) *result = 1;
	else if (error) Log("DrvStartRide refused: %s", error);
	return true;
}

bool Cmd_DrvStartRideTo_Execute(COMMAND_ARGS)
{
	*result = 0;
	TESForm* vehForm = nullptr;
	TESForm* drvForm = nullptr;
	TESForm* destForm = nullptr;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &vehForm, &drvForm, &destForm))
		return true;
	TESObjectREFR* vehicle = AsRef(vehForm);
	TESObjectREFR* destination = AsRef(destForm);
	if (!vehicle || !destination) return true;
	Actor* driver = nullptr;
	if (drvForm)
	{
		if (drvForm == vehForm) return true; //the vehicle cannot drive itself
		driver = AsActor(drvForm);
		if (!driver || driver == PlayerCharacter::GetSingleton()) return true;
	}
	RideRequest request;
	request.vehicle = vehicle;
	request.driver = driver;
	request.destRefID = destination->refID;
	request.navMode = kNav_Destination;
	const char* error = nullptr;
	if (StartRide(request, &error)) *result = 1;
	else if (error) Log("DrvStartRideTo refused: %s", error);
	return true;
}

bool Cmd_DrvStartChase_Execute(COMMAND_ARGS)
{
	*result = 0;
	TESForm* vehForm = nullptr;
	TESForm* drvForm = nullptr;
	TESForm* targetForm = nullptr;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &vehForm, &drvForm, &targetForm))
		return true;
	TESObjectREFR* vehicle = AsRef(vehForm);
	TESObjectREFR* target = AsRef(targetForm);
	if (!vehicle || !target) return true;
	Actor* driver = nullptr;
	if (drvForm)
	{
		if (drvForm == vehForm) return true;	//the vehicle cannot drive itself
		driver = AsActor(drvForm);
		if (!driver || driver == PlayerCharacter::GetSingleton()) return true;
	}
	const char* error = nullptr;
	if (StartChaseRide(vehicle, driver, target->refID, &error)) *result = 1;
	else if (error) Log("DrvStartChase refused: %s", error);
	return true;
}

bool Cmd_DrvStopRide_Execute(COMMAND_ARGS)
{
	*result = 0;
	TESForm* vehForm = nullptr;
	UInt32 retainMotion = 0;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &vehForm, &retainMotion))
		return true;
	TESObjectREFR* vehicle = AsRef(vehForm);
	if (!vehicle) vehicle = thisObj;
	if (vehicle && StopRideByVehicle(vehicle->refID, retainMotion != 0)) *result = 1;
	return true;
}

bool Cmd_DrvGetRideState_Execute(COMMAND_ARGS)
{
	*result = 0;
	TESForm* vehForm = nullptr;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &vehForm))
		return true;
	TESObjectREFR* vehicle = AsRef(vehForm);
	if (vehicle) *result = RideStateForVehicle(vehicle->refID);
	return true;
}

bool Cmd_DrvGetRideDriver_Execute(COMMAND_ARGS)
{
	UInt32* refResult = (UInt32*)result;
	*refResult = 0;
	TESForm* vehForm = nullptr;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &vehForm))
		return true;
	TESObjectREFR* vehicle = AsRef(vehForm);
	if (vehicle) *refResult = RideDriverForVehicle(vehicle->refID);
	return true;
}

bool Cmd_DrvGetRideTarget_Execute(COMMAND_ARGS)
{
	UInt32* refResult = (UInt32*)result;
	*refResult = 0;
	TESForm* vehForm = nullptr;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &vehForm))
		return true;
	TESObjectREFR* vehicle = AsRef(vehForm);
	if (vehicle) *refResult = RideTargetForVehicle(vehicle->refID);
	return true;
}

bool Cmd_DrvSetRideSpeed_Execute(COMMAND_ARGS)
{
	*result = 0;
	TESForm* vehForm = nullptr;
	float speed = 0;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &vehForm, &speed))
		return true;
	TESObjectREFR* vehicle = AsRef(vehForm);
	if (vehicle && SetRideCruise(vehicle->refID, speed)) *result = 1;
	return true;
}

bool Cmd_DrvSetRideAggression_Execute(COMMAND_ARGS)
{
	*result = 0;
	TESForm* vehForm = nullptr;
	float aggression = 0;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &vehForm, &aggression))
		return true;
	TESObjectREFR* vehicle = AsRef(vehForm);
	if (vehicle && SetRideAggression(vehicle->refID, aggression)) *result = 1;
	return true;
}

//explicit ref wins, otherwise the calling reference, so a console click plus
//a bare command works the same as a scripted ref.DrvRepairVehicle
bool Cmd_DrvRepairVehicle_Execute(COMMAND_ARGS)
{
	*result = 0;
	TESForm* vehForm = nullptr;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &vehForm))
		return true;
	TESObjectREFR* vehicle = AsRef(vehForm);
	if (!vehicle) vehicle = thisObj;
	if (vehicle && RepairVehicle(vehicle->refID)) *result = 1;
	return true;
}

bool Cmd_DrvRefuel_Execute(COMMAND_ARGS)
{
	*result = 0;
	TESForm* vehForm = nullptr;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &vehForm))
		return true;
	TESObjectREFR* vehicle = AsRef(vehForm);
	if (!vehicle) vehicle = thisObj;
	if (vehicle && RefuelVehicle(vehicle->refID)) *result = 1;
	return true;
}

static TESObjectREFR* OptionalVehicle(TESForm* vehForm, TESObjectREFR* thisObj)
{
	if (vehForm) return AsRef(vehForm);
	return thisObj;
}

bool Cmd_DrvGetPlayerVehicle_Execute(COMMAND_ARGS)
{
	*(UInt32*)result = GetPlayerVehicle();
	return true;
}

bool Cmd_DrvGetVehicleHealth_Execute(COMMAND_ARGS)
{
	*result = -1;
	TESForm* vehForm = nullptr;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &vehForm)) return true;
	TESObjectREFR* vehicle = OptionalVehicle(vehForm, thisObj);
	if (vehicle) *result = VehicleHealth(vehicle->refID);
	return true;
}

bool Cmd_DrvGetFuel_Execute(COMMAND_ARGS)
{
	*result = -1;
	TESForm* vehForm = nullptr;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &vehForm)) return true;
	TESObjectREFR* vehicle = OptionalVehicle(vehForm, thisObj);
	if (vehicle) *result = VehicleFuel(vehicle->refID);
	return true;
}

bool Cmd_DrvSetFuel_Execute(COMMAND_ARGS)
{
	*result = 0;
	float value = 0;
	TESForm* vehForm = nullptr;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &value, &vehForm)) return true;
	TESObjectREFR* vehicle = OptionalVehicle(vehForm, thisObj);
	if (vehicle && SetVehicleFuel(vehicle->refID, value)) *result = 1;
	return true;
}

bool Cmd_DrvSpawnVehicle_Execute(COMMAND_ARGS)
{
	*(UInt32*)result = 0;
	TESForm* baseForm = nullptr;
	TESForm* atForm = nullptr;
	float ahead = 0, right = 0;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &baseForm, &atForm, &ahead, &right)) return true;
	if (!baseForm) return true;
	TESObjectREFR* at = OptionalVehicle(atForm, thisObj);
	if (atForm && !at) return true;
	*(UInt32*)result = SpawnVehicleBeside(baseForm->refID, at, ahead, right);
	return true;
}

bool Cmd_DrvAddDriver_Execute(COMMAND_ARGS)
{
	*(UInt32*)result = 0;
	TESForm* baseForm = nullptr;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &baseForm)) return true;
	const char* error = nullptr;
	UInt32 driver = AddDriver(thisObj, baseForm, &error);
	if (driver) *(UInt32*)result = driver;
	else if (error) {
		Log("DrvAddDriver refused: %s", error);
		CornerMessage(error);
	}
	return true;
}

bool Cmd_DrvStartEncounter_Execute(COMMAND_ARGS)
{
	*(UInt32*)result = 0;
	TESForm* questForm = nullptr;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &questForm)) return true;
	TESQuest* quest = questForm && questForm->typeID == kFormType_TESQuest
		? (TESQuest*)questForm : nullptr;
	const char* error = nullptr;
	UInt32 leader = Encounters::Start(quest, &error);
	if (leader) *(UInt32*)result = leader;
	else if (error) {
		Log("DrvStartEncounter refused: %s", error);
		CornerMessage(error);
	}
	return true;
}

bool Cmd_DrvGetEncounterAlive_Execute(COMMAND_ARGS)
{
	*result = 0;
	TESForm* questForm = nullptr;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &questForm)) return true;
	TESQuest* quest = questForm && questForm->typeID == kFormType_TESQuest
		? (TESQuest*)questForm : nullptr;
	*result = (double)Encounters::Alive(quest);
	return true;
}

bool Cmd_DrvMount_Execute(COMMAND_ARGS)
{
	*result = 0;
	TESForm* vehForm = nullptr;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &vehForm)) return true;
	TESObjectREFR* vehicle = OptionalVehicle(vehForm, thisObj);
	if (vehicle && MountPlayerOn(vehicle->refID)) *result = 1;
	return true;
}

bool Cmd_DrvDismount_Execute(COMMAND_ARGS)
{
	*result = DismountPlayer() ? 1 : 0;
	return true;
}

bool Cmd_DrvRecoverVehicle_Execute(COMMAND_ARGS)
{
	*result = 0;
	TESForm* vehForm = nullptr;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &vehForm)) return true;
	TESObjectREFR* vehicle = OptionalVehicle(vehForm, thisObj);
	if (vehicle && RecoverVehicleRef(vehicle->refID)) *result = 1;
	return true;
}

bool Cmd_DrvDamageVehicle_Execute(COMMAND_ARGS)
{
	*result = 0;
	float amount = 0;
	TESForm* vehForm = nullptr;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &amount, &vehForm)) return true;
	TESObjectREFR* vehicle = OptionalVehicle(vehForm, thisObj);
	if (vehicle && DamageVehicleRef(vehicle->refID, amount)) *result = 1;
	return true;
}

bool Cmd_DrvPopTyre_Execute(COMMAND_ARGS)
{
	*result = 0;
	SInt32 index = -1;
	TESForm* vehForm = nullptr;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &index, &vehForm)) return true;
	TESObjectREFR* vehicle = OptionalVehicle(vehForm, thisObj);
	if (vehicle && PopVehicleTyres(vehicle->refID, index)) *result = 1;
	return true;
}

bool Cmd_DrvReserved42F8_Execute(COMMAND_ARGS) { *result = 0; return true; }

bool Cmd_DrvSetVehicleLocked_Execute(COMMAND_ARGS)
{
	*result = 0;
	SInt32 locked = 0;
	TESForm* vehForm = nullptr;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &locked, &vehForm)) return true;
	TESObjectREFR* vehicle = OptionalVehicle(vehForm, thisObj);
	if (vehicle && SetVehicleLocked(vehicle->refID, locked != 0)) *result = 1;
	return true;
}

bool Cmd_DrvSetHorseTack_Execute(COMMAND_ARGS)
{
	*result = 0;
	SInt32 visible = 0;
	TESForm* horseForm = nullptr;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &visible, &horseForm))
		return true;
	if (visible != 0 && visible != 1) return true;
	TESObjectREFR* horse = OptionalVehicle(horseForm, thisObj);
	if (horse && HorseAppearance::SetTack(horse, visible != 0)) *result = 1;
	return true;
}

bool Cmd_DrvSetVehicleFault_Execute(COMMAND_ARGS)
{
	*result = 0;
	char reason[0x4000] = {};
	TESForm* form = nullptr;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, reason, &form)) return true;
	TESObjectREFR* vehicle = OptionalVehicle(form, thisObj);
	if (vehicle && VehicleAccess::SetFault(vehicle->refID, reason)) *result = 1;
	return true;
}

bool Cmd_DrvHasVehicleFault_Execute(COMMAND_ARGS)
{
	*result = 0;
	TESForm* form = nullptr;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &form)) return true;
	TESObjectREFR* vehicle = OptionalVehicle(form, thisObj);
	if (vehicle && VehicleAccess::Fault(vehicle->refID)) *result = 1;
	return true;
}

bool Cmd_DrvSetVehicleRestoration_Execute(COMMAND_ARGS)
{
	*result = 0;
	TESForm *part = nullptr, *form = nullptr;
	SInt32 repair = 0;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &part, &repair, &form)) {
		static UInt32 failures = 0;
		if (failures++ < 8) Log("access: restoration arguments rejected, script %08X", scriptObj ? scriptObj->refID : 0);
		return true;
	}
	TESObjectREFR* vehicle = OptionalVehicle(form, thisObj);
	if (vehicle && repair >= 0 && VehicleAccess::SetRestoration(vehicle->refID, part, repair)) *result = 1;
	else {
		static UInt32 failures = 0;
		if (failures++ < 8) Log("access: restoration rejected, vehicle %08X part %08X type %u repair %d",
			vehicle ? vehicle->refID : 0, part ? part->refID : 0, part ? part->typeID : 0, repair);
	}
	return true;
}

bool Cmd_DrvRestoreVehicle_Execute(COMMAND_ARGS)
{
	*result = 0;
	TESForm* form = nullptr;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &form)) return true;
	TESObjectREFR* vehicle = OptionalVehicle(form, thisObj);
	if (vehicle && RestoreVehiclePart(vehicle->refID)) *result = 1;
	return true;
}

constexpr ParamInfo kParams_DrvStartRace[] = {
	{"laps", kParamType_Integer, 1}, {"player vehicle base", kParamType_AnyForm, 1},
	{"opponent vehicle list", kParamType_FormList, 1}
};
DEFINE_COMMAND_PLUGIN(DrvStartRace, 0, kParams_DrvStartRace);
DEFINE_COMMAND_PLUGIN(DrvEndRace, 0, nullptr);

bool Cmd_DrvStartRace_Execute(COMMAND_ARGS)
{
	*result = 0;
	Racing::StartRequest request;
	TESForm* playerBase = nullptr;
	TESForm* opponents = nullptr;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &request.laps, &playerBase, &opponents)) return true;
	if (playerBase) {
		request.playerBase = playerBase->refID;
		if (Racing::VehicleForBase(request.playerBase) == Racing::InvalidVehicle) return true;
	}
	if (opponents) {
		if (opponents->typeID != kFormType_BGSListForm) return true;
		auto* list = (BGSListForm*)opponents;
		request.count = list->Count();
		if (!request.count || request.count > 16) return true;
		for (unsigned i = 0; i < request.count; ++i) {
			TESForm* base = list->GetNthForm(i);
			if (!base) return true;
			request.vehicles[i] = base->refID;
		}
	}
	*result = Racing::QueueSetup(request) ? 1 : 0;
	return true;
}

bool Cmd_DrvEndRace_Execute(COMMAND_ARGS)
{
	Racing::QueueEnd();
	*result = 1;
	return true;
}

DEFINE_COMMAND_PLUGIN(DrvHorseCrap, 0, kParams_DrvVehicleOptional);

bool Cmd_DrvHorseCrap_Execute(COMMAND_ARGS)
{
	*result = 0;
	TESForm* form = nullptr;
	if (!s_script || !s_script->ExtractArgsEx(EXTRACT_ARGS_EX, &form)) return true;
	TESObjectREFR* horse = OptionalVehicle(form, thisObj);
	if (!form && (!horse || horse == PlayerCharacter::GetSingleton())) horse = AsRef(LookupForm(GetPlayerVehicle()));
	*result = HorseCrap::Request(horse) ? 1 : 0;
	Log("DrvHorseCrap: %s (%08X)", *result ? "queued" : "unavailable: choose a calm, stationary horse", horse ? horse->refID : 0);
	return true;
}

bool RegisterDrvCommands(const NVSEInterface* nvse)
{
	if (!nvse) return false;
	s_script = (NVSEScriptInterface*)nvse->QueryInterface(kInterface_Script);
	nvse->SetOpcodeBase(0x42D8);
	bool ok = nvse->RegisterCommand(&kCommandInfo_DrvStartRide);
	ok &= nvse->RegisterCommand(&kCommandInfo_DrvStartRideTo);
	ok &= nvse->RegisterCommand(&kCommandInfo_DrvStartChase);
	ok &= nvse->RegisterCommand(&kCommandInfo_DrvStopRide);
	ok &= nvse->RegisterCommand(&kCommandInfo_DrvGetRideState);
	ok &= nvse->RegisterTypedCommand(&kCommandInfo_DrvGetRideDriver, kRetnType_Form);
	ok &= nvse->RegisterTypedCommand(&kCommandInfo_DrvGetRideTarget, kRetnType_Form);
	ok &= nvse->RegisterCommand(&kCommandInfo_DrvSetRideSpeed);
	ok &= nvse->RegisterCommand(&kCommandInfo_DrvSetRideAggression);
	ok &= nvse->RegisterCommand(&kCommandInfo_DrvRepairVehicle);
	ok &= nvse->RegisterCommand(&kCommandInfo_DrvRefuel);
	ok &= nvse->RegisterTypedCommand(&kCommandInfo_DrvGetPlayerVehicle, kRetnType_Form);
	ok &= nvse->RegisterCommand(&kCommandInfo_DrvGetVehicleHealth);
	ok &= nvse->RegisterCommand(&kCommandInfo_DrvGetFuel);
	ok &= nvse->RegisterCommand(&kCommandInfo_DrvSetFuel);
	ok &= nvse->RegisterTypedCommand(&kCommandInfo_DrvSpawnVehicle, kRetnType_Form);
	ok &= nvse->RegisterCommand(&kCommandInfo_DrvMount);
	ok &= nvse->RegisterCommand(&kCommandInfo_DrvDismount);
	ok &= nvse->RegisterCommand(&kCommandInfo_DrvRecoverVehicle);
	ok &= nvse->RegisterCommand(&kCommandInfo_DrvDamageVehicle);
	ok &= nvse->RegisterCommand(&kCommandInfo_DrvPopTyre);
	ok &= nvse->RegisterCommand(&kCommandInfo_DrvSetVehicleLocked);
	ok &= nvse->RegisterCommand(&kCommandInfo_DrvSetHorseTack);
	ok &= nvse->RegisterTypedCommand(&kCommandInfo_DrvAddDriver, kRetnType_Form);
	ok &= nvse->RegisterTypedCommand(&kCommandInfo_DrvStartEncounter, kRetnType_Form);
	ok &= nvse->RegisterCommand(&kCommandInfo_DrvGetEncounterAlive);
	ok &= nvse->RegisterCommand(&kCommandInfo_DrvSetVehicleFault);
	ok &= nvse->RegisterCommand(&kCommandInfo_DrvHasVehicleFault);
	ok &= nvse->RegisterCommand(&kCommandInfo_DrvSetVehicleRestoration);
	ok &= nvse->RegisterCommand(&kCommandInfo_DrvRestoreVehicle);
	ok &= nvse->RegisterCommand(&kCommandInfo_DrvStartRace);
	ok &= nvse->RegisterCommand(&kCommandInfo_DrvEndRace);
	ok &= nvse->RegisterCommand(&kCommandInfo_DrvReserved42F8);
	ok &= nvse->RegisterCommand(&kCommandInfo_DrvHorseCrap);
	ok &= nvse->RegisterCommand(&kCommandInfo_IsDriving);
	ok &= nvse->RegisterCommand(&kCommandInfo_IsRiding);
	ok &= RegisterVehicleQueryCommands(nvse);
	ok &= RegisterVehicleStateCommands(nvse);
	ok &= RegisterHorseCommands(nvse);
	ok &= s_script != nullptr;
	Log("ride commands %s at 0x42D8", ok ? "registered" : "FAILED");
	return ok;
}

void DrvCommandsInitEvents(NVSEEventManagerInterface* ev)
{
	if (!ev || !ev->registerEvent || !ev->dispatchEvent) return;
	//xnvse keeps the param array pointer, not a copy, so it must be static
	static UInt8 rideEndParams[] = { kEvParam_AnyForm, kEvParam_AnyForm, kEvParam_Int };
	static UInt8 mountParams[] = { kEvParam_AnyForm, kEvParam_AnyForm };
	static UInt8 wreckParams[] = { kEvParam_AnyForm };
	static UInt8 encounterSpawnParams[] = { kEvParam_AnyForm, kEvParam_AnyForm };
	static UInt8 encounterEndParams[] = { kEvParam_AnyForm };
	static UInt8 waypointParams[] = {kEvParam_AnyForm, kEvParam_AnyForm, kEvParam_String, kEvParam_Int};
	bool ok = ((EvRegisterFn)ev->registerEvent)("Drv:OnRideEnd", 3, rideEndParams, kEvFlag_FlushOnLoad);
	ok &= ((EvRegisterFn)ev->registerEvent)("Drv:OnEncounterSpawn", 2, encounterSpawnParams, kEvFlag_FlushOnLoad);
	ok &= ((EvRegisterFn)ev->registerEvent)("Drv:OnEncounterEnd", 1, encounterEndParams, kEvFlag_FlushOnLoad);
	ok &= ((EvRegisterFn)ev->registerEvent)("Drv:OnMount", 2, mountParams, kEvFlag_FlushOnLoad);
	ok &= ((EvRegisterFn)ev->registerEvent)("Drv:OnDismount", 2, mountParams, kEvFlag_FlushOnLoad);
	ok &= ((EvRegisterFn)ev->registerEvent)("Drv:OnVehicleWrecked", 1, wreckParams, kEvFlag_FlushOnLoad);
	ok &= ((EvRegisterFn)ev->registerEvent)("Drv:OnPassengerEnter", 2, mountParams, kEvFlag_FlushOnLoad);
	ok &= ((EvRegisterFn)ev->registerEvent)("Drv:OnPassengerExit", 2, mountParams, kEvFlag_FlushOnLoad);
	ok &= ((EvRegisterFn)ev->registerEvent)("Drv:OnRideArrive", 2, mountParams, kEvFlag_FlushOnLoad);
	ok &= ((EvRegisterFn)ev->registerEvent)("Drv:OnRideWaypoint", 4, waypointParams, kEvFlag_FlushOnLoad);
	s_dispatchRideEnd = (EvDispatchFn)ev->dispatchEvent;
	Log("Drv ride events %s", ok ? "registered" : "refused");
}

static TESObjectREFR* ResolveRef(UInt32 refID)
{
	if (!refID) return nullptr;
	return AsRef(LookupForm(refID));
}

void DrvCommandsUpdate()
{
	RideEndEvent events[8];
	UInt32 count = DrainRideEndEvents(events, 8);
	if (count && s_dispatchRideEnd)
		for (UInt32 i = 0; i < count; i++)
		{
			TESObjectREFR* vehicle = ResolveRef(events[i].vehRefID);
			TESObjectREFR* driver = ResolveRef(events[i].driverRefID);
			s_dispatchRideEnd("Drv:OnRideEnd", vehicle, vehicle, driver, (int)events[i].reason);
		}
	VehicleEvent vevents[8];
	UInt32 vcount = DrainVehicleEvents(vevents, 8);
	if (vcount && s_dispatchRideEnd)
		for (UInt32 i = 0; i < vcount; i++)
		{
			TESObjectREFR* vehicle = ResolveRef(vevents[i].vehRefID);
			TESObjectREFR* actor = ResolveRef(vevents[i].actorRefID);
			switch (vevents[i].kind) {
				case kVev_Wrecked: s_dispatchRideEnd("Drv:OnVehicleWrecked", vehicle, vehicle); break;
				case kVev_Mount: s_dispatchRideEnd("Drv:OnMount", vehicle, vehicle, actor); break;
				case kVev_Dismount: s_dispatchRideEnd("Drv:OnDismount", vehicle, vehicle, actor); break;
				case kVev_SeatEnter: s_dispatchRideEnd("Drv:OnPassengerEnter", vehicle, vehicle, actor); break;
				case kVev_SeatExit: s_dispatchRideEnd("Drv:OnPassengerExit", vehicle, vehicle, actor); break;
				case kVev_Arrive: s_dispatchRideEnd("Drv:OnRideArrive", vehicle, vehicle, actor); break;
			}
		}
	WaypointEvent wevents[8];
	UInt32 wcount = DrainWaypointEvents(wevents, 8);
	if (wcount && s_dispatchRideEnd)
		for (UInt32 i = 0; i < wcount; i++) {
			TESObjectREFR* vehicle = ResolveRef(wevents[i].vehRefID);
			TESObjectREFR* driver = ResolveRef(wevents[i].driverRefID);
			//the name is read during the call, the handlers run before it returns
			s_dispatchRideEnd("Drv:OnRideWaypoint", vehicle, vehicle, driver, wevents[i].name, (int)wevents[i].stands);
		}
	EncounterEvent eevents[8];
	UInt32 ecount = DrainEncounterEvents(eevents, 8);
	if (ecount && s_dispatchRideEnd)
		for (UInt32 i = 0; i < ecount; i++)
		{
			TESForm* quest = LookupForm(eevents[i].questID);
			TESObjectREFR* leader = ResolveRef(eevents[i].leaderRefID);
			if (eevents[i].kind == kEnc_Spawn)
				s_dispatchRideEnd("Drv:OnEncounterSpawn", leader, quest, leader);
			else
				s_dispatchRideEnd("Drv:OnEncounterEnd", nullptr, quest);
		}
}

}
