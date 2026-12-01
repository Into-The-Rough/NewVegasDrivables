#pragma once
//script variables of a running quest by name, the schema records and the dll share

class TESQuest;

namespace Drivables::QuestVars {
	TESQuest* Find(const char* editorID);
	bool Running(TESQuest* quest);
	//the script's declaration index of the named variable, -1 when it is not declared
	SInt32 Index(TESQuest* quest, const char* name);
	double Num(TESQuest* quest, SInt32 index, double fallback);
	UInt32 Ref(TESQuest* quest, SInt32 index);
	bool SetNum(TESQuest* quest, SInt32 index, double value);
	bool SetRef(TESQuest* quest, SInt32 index, UInt32 refID);
}
