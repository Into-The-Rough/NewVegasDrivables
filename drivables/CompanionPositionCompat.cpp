#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameScript.h"
#include "nvse/PluginAPI.h"
#include "CompanionPositionCompat.h"
#include "Racing.h"
#include "RideApi.h"
#include "SceneApi.h"
#include "Log.h"
#include <cstring>

namespace Drivables::CompanionPositionCompat
{
	constexpr UInt32 kPositionScript = 0x022CB4;
	static UInt32 s_script = 0;
	static Cmd_Execute s_previous = nullptr;

	static bool SetPosEx(COMMAND_ARGS)
	{
		//swanick treats driving's disabled controls as a request to teleport touching teammates.
		if (scriptObj && scriptObj->refID == s_script && GetPlayerVehicle()) {
			if (result) *result = 0;
			return true;
		}
		return s_previous(PASS_COMMAND_ARGS);
	}

	void InitHooks(NVSECommandTableInterface* commands)
	{
		if (s_previous) return;
		UInt32 id = Racing::ResolveForm("OliverSwanickFollower.esp", kPositionScript);
		TESForm* script = id ? LookupForm(id) : nullptr;
		if (!script || script->typeID != kFormType_Script) return;
		const char* name = script->GetEditorID();
		if (!name || std::strcmp(name, "xFollowerFixCompanionsPositionScript")) return;
		CommandInfo* command = commands && commands->GetByName
			? commands->GetByName("SetPosEx") : nullptr;
		const PluginInfo* plugin = command && commands->GetParentPlugin
			? commands->GetParentPlugin(command) : nullptr;
		if (!command || !command->execute || command->execute == SetPosEx
			|| command->numParams != 4 || !plugin || !plugin->name
			|| std::strcmp(plugin->name, "JIP LN NVSE")) {
			Log("companion position: SetPosEx compatibility unavailable");
			return;
		}
		//nvse owns the command slot; chain its current handler without patching jip's code.
		s_script = id;
		s_previous = command->execute;
		command->execute = SetPosEx;
		Log("companion position: mounted guard installed for script %08X", id);
	}
}
