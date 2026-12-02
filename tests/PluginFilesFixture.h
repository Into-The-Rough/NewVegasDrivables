#pragma once
#include <string>
#include <vector>

struct DataHandler {
	std::vector<std::string> mods = {"FalloutNV.esm", "New Vegas Drivables.esm", "Other.esp"};
	static DataHandler* current;

	static DataHandler* GetSingleton() { return current; }
};

inline DataHandler pluginFilesFixture;
inline DataHandler* DataHandler::current = &pluginFilesFixture;

namespace Drivables::PluginFiles {
	inline unsigned char FullIndex(const char* name)
	{
		auto* data = DataHandler::GetSingleton();
		if (data && name) {
			for (size_t i = 0; i < data->mods.size(); ++i)
				if (!_stricmp(name, data->mods[i].c_str())) return static_cast<unsigned char>(i);
		}
		return 0xFF;
	}

	inline const char* NameForForm(unsigned formID)
	{
		auto* data = DataHandler::GetSingleton();
		unsigned index = formID >> 24;
		return data && index < data->mods.size() ? data->mods[index].c_str() : "";
	}
}
