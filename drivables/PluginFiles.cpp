#include "nvse/GameAPI.h"
#include "nvse/GameData.h"
#include "PluginFiles.h"

namespace Drivables::PluginFiles {
	static ModInfo* CompiledFile(DataHandler* data, UInt32 index)
	{
		return ThisCall<ModInfo*>(0x465010, data, index);
	}

	UInt8 FullIndex(const char* name)
	{
		auto* data = DataHandler::GetSingleton();
		if (!data || !name || !*name) return 0xFF;
		const auto* file = ThisCall<ModInfo*>(0x462F40, data, name);
		if (!file || file->modIndex == 0xFF) return 0xFF;
		//a full index must identify this file on its own
		return CompiledFile(data, file->modIndex) == file ? file->modIndex : 0xFF;
	}

	const char* NameForForm(UInt32 formID)
	{
		const UInt32 index = formID >> 24;
		auto* data = DataHandler::GetSingleton();
		if (!data || index == 0xFF) return "";
		auto* file = CompiledFile(data, index);
		//extended plugins sharing a slot are looked up by the whole form id
		if (!file && (index == 0xFD || index == 0xFE)) file = CompiledFile(data, formID);
		return file ? file->name : "";
	}
}
