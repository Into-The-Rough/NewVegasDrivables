#include "commands/RampCommands.h"
#include "nvse/PluginAPI.h"
#include "nvse/CommandTable.h"
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "drivables/Log.h"
#include "drivables/StuntDiagnostics.h"
#include <cmath>
#include <cstdarg>

namespace Drivables
{
	static NVSEScriptInterface* s_rampScript = nullptr;
	constexpr UInt32 kPlaceObject = 0x4698A0, kGetRefWorldspace = 0x575D70;
	//the ramp's near edge lands this far ahead of the player, clear of their feet
	constexpr float kRampLead = 600.0f;
	//the buried run-in surfaces this far past the near edge, the ramp's base sits on the ground there
	constexpr float kRunInSurface = 700.0f;

	constexpr ParamInfo kParams_PlaceRamp[] = {
		{ "ramp", kParamType_BoundObject, 0 },
	};

	DEFINE_COMMAND_PLUGIN(DrvPlaceRamp, 0, kParams_PlaceRamp);

	static void RampConsole(const char* format, ...)
	{
		auto* console = CdeclCall<ConsoleManager*>(0x71B160, false);
		if (!console) return;
		va_list args;
		va_start(args, format);
		ThisCall(0x71D0A0, console, format, args);
		va_end(args);
	}

	bool Cmd_DrvPlaceRamp_Execute(COMMAND_ARGS)
	{
		*result = 0;
		TESForm* form = nullptr;
		if (!s_rampScript || !s_rampScript->ExtractArgsEx(EXTRACT_ARGS_EX, &form)) return true;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!form || form->typeID != kFormType_TESObjectSTAT || !pc || !pc->parentCell) {
			RampConsole("DrvPlaceRamp <static>, e.g. DrvPlaceRamp DrvMegaTabletop, places it ahead along your facing");
			return true;
		}
		const SInt16* bounds = ((TESBoundObject*)form)->bounds;
		float yaw = pc->rotation.z;
		float lead = kRampLead - bounds[1];
		NiVector3 pos = { pc->position.x + sinf(yaw) * lead, pc->position.y + cosf(yaw) * lead, pc->position.z };
		//a seated player stands above the ground, the landscape decides the height where it exists
		float surface = kRampLead + kRunInSurface;
		NiPoint2 ground = { pc->position.x + sinf(yaw) * surface, pc->position.y + cosf(yaw) * surface };
		float groundZ = 0;
		TES* tes = TES::GetSingleton();
		bool landed = tes && pc->parentCell && !pc->parentCell->IsInterior() && tes->GetTerrainHeight(&ground, &groundZ)
			&& std::isfinite(groundZ);
		if (landed) pos.z = groundZ;
		NiVector3 rot = { 0, 0, yaw };
		TESWorldSpace* world = ThisCall<TESWorldSpace*>(kGetRefWorldspace, pc);
		TESObjectREFR* ref = ThisCall<TESObjectREFR*>(kPlaceObject, DataHandler::GetSingleton(), form, &pos, &rot,
			world ? (TESObjectCELL*)nullptr : pc->parentCell, world, (TESObjectREFR*)nullptr, 0, (ExtraDataList*)nullptr);
		if (!ref) {
			RampConsole("DrvPlaceRamp: placement failed");
			return true;
		}
		*result = 1;
		StuntDiagnostics::TrackRamp(ref->refID);
		Log("ramp: placed %08X base %08X at %.0f/%.0f/%.0f yaw %.3f lead %.0f ground %s player z %.0f", ref->refID, form->refID,
			pos.x, pos.y, pos.z, yaw, lead, landed ? "terrain" : "player", pc->position.z);
		RampConsole("placed %08X, its run-in starts %.0f m ahead", ref->refID, kRampLead / 70.0f);
		return true;
	}

	bool RegisterRampCommands(const NVSEInterface* nvse)
	{
		s_rampScript = (NVSEScriptInterface*)nvse->QueryInterface(kInterface_Script);
		//0x40E5, a single slot in the suite's 0x4050-0x410F block, the 0x42D8 block is full
		nvse->SetOpcodeBase(0x40E5);
		bool ok = nvse->RegisterCommand(&kCommandInfo_DrvPlaceRamp) && s_rampScript;
		Log("ramp command %s at 0x40E5", ok ? "registered" : "FAILED");
		return ok;
	}
}
