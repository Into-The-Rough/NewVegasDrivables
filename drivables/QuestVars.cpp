#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameScript.h"
#include "drivables/QuestVars.h"

namespace Drivables::QuestVars {
	//0x483A00 = console editor-id lookup, the runtime map keeps quests
	TESQuest* Find(const char* editorID)
	{
		TESForm* form = editorID && editorID[0] ? ((TESForm * (__cdecl*)(const char*))0x483A00)(editorID) : nullptr;
		return form && form->typeID == kFormType_TESQuest ? (TESQuest*)form : nullptr;
	}

	bool Running(TESQuest* quest)
	{
		return quest && (quest->questFlags & TESQuest::kFlag_IsRunning) && quest->scriptEventList;
	}

	SInt32 Index(TESQuest* quest, const char* name)
	{
		Script* script = quest ? quest->scriptable.script : nullptr;
		if (!script || !name) return -1;
		for (auto node = script->varList.Head(); node; node = node->next) {
			VariableInfo* info = node->data;
			if (info && info->name.m_data && !_stricmp(info->name.m_data, name)) return (SInt32)info->idx;
		}
		return -1;
	}

	static ScriptVar* Var(TESQuest* quest, SInt32 index)
	{
		ScriptLocals* locals = quest ? quest->scriptEventList : nullptr;
		if (index < 0 || !locals || !locals->m_vars) return nullptr;
		for (auto node = locals->m_vars->Head(); node; node = node->next)
			if (node->data && node->data->id == (UInt32)index) return node->data;
		return nullptr;
	}

	double Num(TESQuest* quest, SInt32 index, double fallback)
	{
		ScriptVar* var = Var(quest, index);
		return var ? var->data.num : fallback;
	}

	UInt32 Ref(TESQuest* quest, SInt32 index)
	{
		ScriptVar* var = Var(quest, index);
		return var ? var->data.refID : 0;
	}

	bool SetNum(TESQuest* quest, SInt32 index, double value)
	{
		ScriptVar* var = Var(quest, index);
		if (!var) return false;
		var->data.num = value;
		return true;
	}

	bool SetRef(TESQuest* quest, SInt32 index, UInt32 refID)
	{
		ScriptVar* var = Var(quest, index);
		if (!var) return false;
		var->data.refID = refID;
		var->data.pad = 0;
		return true;
	}
}
