#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameScript.h"
#include "nvse/PluginAPI.h"
#include "HolsterPhysicsCompat.h"
#include "PlayerSeat.h"
#include "RideApi.h"
#include "Log.h"
#include <cstring>

namespace Drivables::HolsterPhysicsCompat {
	static Cmd_Execute s_previous = nullptr;
	static bool s_logged = false;

	static UInt16 Read16(const UInt8* data)
	{
		UInt16 value;
		std::memcpy(&value, data, sizeof(value));
		return value;
	}

	static bool IsMounted()
	{
		return GetPlayerVehicle() || PlayerSeat::Rides();
	}

	static ScriptVar* LocalVar(ScriptLocals* locals, UInt32 index)
	{
		if (!locals->m_vars) return nullptr;
		for (auto node = locals->m_vars->Head(); node; node = node->next)
			if (node->data && node->data->id == index) return node->data;
		return nullptr;
	}

	//game form is 'f'/'s' + index, xnvse form is 0xFFFF + length 8 + 'V' type ref index
	static bool ReadLocalVar(const UInt8*& data, UInt16& index)
	{
		if (Read16(data) == 0xFFFF) {
			if (Read16(data + 2) != 8 || data[4] != 'V' || Read16(data + 6)) return false;
			index = Read16(data + 8);
			data += 10;
			return true;
		}
		if (*data != 'f' && *data != 's') return false;
		index = Read16(data + 1);
		data += 3;
		return true;
	}

	static bool IsWorldLiteral(const UInt8* data)
	{
		if (*data == 'n') {
			SInt32 value;
			std::memcpy(&value, data + 1, sizeof(value));
			return value != 0;
		}
		if (*data != 'z') return false;
		double value;
		std::memcpy(&value, data + 1, sizeof(value));
		return value >= 1.0 || value <= -1.0;
	}

	//reads compiled args without evaluating them, only literal socket names and plain local outputs qualify
	static bool ReadSocketWorldQuery(const UInt8* data, UInt16* vars)
	{
		UInt16 numArgs = Read16(data);
		if (numArgs < 5 || numArgs > 0x7FFF) return false;
		UInt16 length = Read16(data + 2);
		if (length == 0xFFFF || length < 12 || _strnicmp((const char*)data + 4, "B42BnBSocket", 12)) return false;
		data += 4 + length;
		for (UInt32 i = 0; i < 3; i++)
			if (!ReadLocalVar(data, vars[i])) return false;
		return IsWorldLiteral(data);
	}

	static bool GetNifTransAlt(COMMAND_ARGS)
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		UInt16 vars[3];
		if (!player || thisObj != (TESObjectREFR*)player || !result || !eventList || !IsMounted()
			|| !ReadSocketWorldQuery(scriptData + *opcodeOffsetPtr, vars))
			return s_previous(PASS_COMMAND_ARGS);
		*result = 0;
		bool done = s_previous(PASS_COMMAND_ARGS);
		player = PlayerCharacter::GetSingleton();
		if (!*result || !player || thisObj != (TESObjectREFR*)player || !IsMounted()) return done;
		ScriptVar* outX = LocalVar(eventList, vars[0]);
		ScriptVar* outY = LocalVar(eventList, vars[1]);
		ScriptVar* outZ = LocalVar(eventList, vars[2]);
		if (!outX || !outY || !outZ) return done;
		//b42 bnb double-differentiates world (B42BnBSocketN - player->pos), which spikes on seated pivot/substep offset
		outX->data.num = player->position.x;
		outY->data.num = player->position.y;
		outZ->data.num = player->position.z;
		if (!s_logged) {
			s_logged = true;
			Log("holster physics: stabilised B42 BnB socket queries while mounted");
		}
		return done;
	}

	void InitHooks(NVSECommandTableInterface* commands)
	{
		if (s_previous || !commands || !commands->GetByName) return;
		CommandInfo* command = commands->GetByName("GetNifBlockTranslationAlt");
		const PluginInfo* plugin = command && commands->GetParentPlugin ? commands->GetParentPlugin(command) : nullptr;
		if (!command || !command->execute || command->execute == GetNifTransAlt || !command->params
			|| command->numParams != 6 || !plugin || !plugin->name || std::strcmp(plugin->name, "JIP LN NVSE") != 0
			|| command->params[0].typeID != kParamType_String
			|| command->params[1].typeID != kParamType_ScriptVariable
			|| command->params[2].typeID != kParamType_ScriptVariable
			|| command->params[3].typeID != kParamType_ScriptVariable
			|| command->params[4].typeID != kParamType_Integer
			|| command->params[5].typeID != kParamType_Integer) {
			Log("holster physics: GetNifBlockTranslationAlt compatibility unavailable");
			return;
		}
		//nvse owns the command slot, chain its current handler without patching jip's code
		s_previous = command->execute;
		command->execute = GetNifTransAlt;
		Log("holster physics: mounted guard chained GetNifBlockTranslationAlt");
	}
}
