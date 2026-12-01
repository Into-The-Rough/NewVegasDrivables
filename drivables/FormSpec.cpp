#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameData.h"
#include "FormSpec.h"
#include "RideShares.h"
#include "SceneApi.h"
#include <cstring>

namespace Drivables::FormSpec {
	constexpr UInt32 kCreatedModIndex = 0xFF;
	//0x483A00 = console editor-id lookup
	constexpr UInt32 kEditorIDLookup = 0x483A00;

	static UInt32 ModIndex(const std::string& name)
	{
		DataHandler* data = DataHandler::GetSingleton();
		if (data) {
			//the sdk name lookup uses jip hashes, the loaded-name accessor also works without them
			for (UInt32 i = 0; i < data->GetActiveModCount() && i < kCreatedModIndex; i++)
				if (!_stricmp(data->GetNthModName(i), name.c_str())) return i;
		}
		return kCreatedModIndex;
	}

	static bool HexID(const std::string& text, UInt32& out)
	{
		size_t begin = text.size() > 1 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X') ? 2 : 0;
		if (begin == text.size() || text.size() - begin > 8) return false;
		UInt32 value = 0;
		for (size_t i = begin; i < text.size(); i++) {
			char c = text[i];
			UInt32 digit;
			if (c >= '0' && c <= '9') digit = c - '0';
			else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10;
			else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
			else return false;
			value = (value << 4) | digit;
		}
		out = value;
		return true;
	}

	TESForm* Resolve(const std::string& raw)
	{
		std::string spec = RideShares::Trim(raw);
		if (spec.empty()) return nullptr;
		UInt32 id = 0;
		size_t bar = spec.find('|');
		if (bar != std::string::npos) {
			UInt32 index = ModIndex(RideShares::Trim(spec.substr(0, bar)));
			if (index == kCreatedModIndex || !HexID(RideShares::Trim(spec.substr(bar + 1)), id) || !id || id > 0x00FFFFFF) return nullptr;
			return LookupForm((index << 24) | id);
		}
		if (HexID(spec, id) && id > 0xFF)
			if (TESForm* form = LookupForm(id)) return form;
		return ((TESForm * (__cdecl*)(const char*)) kEditorIDLookup)(spec.c_str());
	}

	void Split(const char* list, std::vector<std::string>& out)
	{
		out.clear();
		std::string text = list ? list : "";
		size_t at = 0;
		while (at <= text.size()) {
			size_t end = text.find(',', at);
			if (end == std::string::npos) end = text.size();
			std::string item = RideShares::Trim(text.substr(at, end - at));
			if (!item.empty()) out.push_back(item);
			at = end + 1;
		}
	}
}
