#include "nvse/GameAPI.h"
#include "nvse/GameData.h"
#include "nvse/nvse/SafeWrite.h"
#include "LoadingOptions.h"
#include "RacePreparation.h"
#include "Config.h"
#include "Log.h"

#include <Windows.h>
#include <cstring>
#include <vector>

namespace Drivables
{
	extern Config s_cfgGlobal;
}

namespace Drivables::LoadingOptions
{
	constexpr UInt32 kDataHandler = 0x11C3F2C, kScreenList = 0x128;
	//Tile3D::UpdateNIF -> Interface::LoadModelFile(const char* path, bool* fromLoader), cdecl
	constexpr UInt32 kTileModelLoad = 0xA20A06;
	constexpr const char* kVanillaWheel = "\\circular loading\\loading01.nif";
	constexpr const char* kWheelNif = "drivables_wheel.nif";
	//LoadingMenu::MakeLoadScreenList reads each welcome screen name, the fifth is the main menu background
	constexpr UInt32 kWelcomeScreenName = 0x78A6AB, kMainMenuBackground = 0x11DA1E0;
	constexpr const char* kBackground = "drivables_background";

	struct ScreenNode { TESForm* data; ScreenNode* next; };

	static CallDetour s_modelLoadDetour;
	static CallDetour s_screenNameDetour;
	static bool s_wheel = true;
	static bool s_background = true;
	static UInt8 s_modIndex = 0xFF;
	static bool s_shown = true;
	static ScreenNode* s_detached = nullptr;
	static ScreenNode s_detachedHead = {};

	static ScreenNode* ScreenList()
	{
		UInt8* handler = *(UInt8**)kDataHandler;
		return handler ? (ScreenNode*)(handler + kScreenList) : nullptr;
	}

	static bool FindModIndex()
	{
		if (s_modIndex != 0xFF) return true;
		DataHandler* data = DataHandler::GetSingleton();
		if (data) for (UInt32 i = 0; i < data->modList.loadedModCount; ++i) {
			ModInfo* mod = data->modList.loadedMods[i];
			if (mod && !_stricmp(mod->name, "New Vegas Drivables.esm")) {
				s_modIndex = mod->modIndex;
				return true;
			}
		}
		return false;
	}

	//reorders the payloads so ours sit at the tail, then cuts the tail off, the nodes themselves never move
	static void HideScreens(ScreenNode* head)
	{
		std::vector<ScreenNode*> nodes;
		std::vector<TESForm*> kept, ours;
		for (ScreenNode* node = head; node && node->data; node = node->next) {
			nodes.push_back(node);
			((node->data->refID >> 24) == s_modIndex ? ours : kept).push_back(node->data);
		}
		if (ours.empty()) return;
		size_t i = 0;
		for (TESForm* form : kept) nodes[i++]->data = form;
		for (TESForm* form : ours) nodes[i++]->data = form;
		if (kept.empty()) {
			s_detachedHead = *head;
			s_detached = &s_detachedHead;
			head->data = nullptr;
			head->next = nullptr;
		}
		else {
			s_detached = nodes[kept.size()];
			nodes[kept.size() - 1]->next = nullptr;
		}
		Log("loading screens: %u of ours hidden, %u remain", (UInt32)ours.size(), (UInt32)kept.size());
	}

	static void ShowScreens(ScreenNode* head)
	{
		if (!s_detached) return;
		if (s_detached == &s_detachedHead) *head = s_detachedHead;
		else {
			ScreenNode* tail = head;
			while (tail->next) tail = tail->next;
			tail->next = s_detached;
		}
		s_detached = nullptr;
		Log("loading screens: ours restored");
	}

	void Update()
	{
		s_wheel = s_cfgGlobal.loadingWheel != 0;
		s_background = s_cfgGlobal.mainMenuBackground != 0;
		bool want = s_cfgGlobal.loadingScreens != 0;
		if (want == s_shown) return;
		ScreenNode* head = ScreenList();
		if (!head || !FindModIndex()) return;
		if (want) ShowScreens(head);
		else HideScreens(head);
		s_shown = want;
	}

	static void* __cdecl LoadTileModel(const char* path, bool* fromLoader)
	{
		auto load = (void*(__cdecl*)(const char*, bool*))s_modelLoadDetour.GetOverwrittenAddr();
		size_t length = path ? strlen(path) : 0, tail = strlen(kVanillaWheel);
		if (!s_wheel || length < tail || length + strlen(kWheelNif) >= MAX_PATH
			|| _stricmp(path + length - tail, kVanillaWheel)) return load(path, fromLoader);
		char wheel[MAX_PATH];
		size_t folder = length - strlen("loading01.nif");
		memcpy(wheel, path, folder);
		strcpy_s(wheel + folder, sizeof(wheel) - folder, kWheelNif);
		return load(wheel, fromLoader);
	}

	static const char* __fastcall WelcomeScreenName(UInt8* setting, void* edx)
	{
		if (s_background && setting == (UInt8*)kMainMenuBackground) return kBackground;
		return ((const char*(__thiscall*)(UInt8*))s_screenNameDetour.GetOverwrittenAddr())(setting);
	}

	static bool ReadIniFlag(const char* key)
	{
		char base[MAX_PATH], settings[MAX_PATH];
		GetModuleFileNameA(nullptr, base, sizeof(base));
		if (char* slash = strrchr(base, '\\')) *slash = 0;
		strcpy_s(settings, base);
		strcat_s(base, "\\Data\\config\\NewVegasDrivables.ini");
		strcat_s(settings, "\\Data\\config\\NewVegasDrivables_settings.ini");
		UINT fallback = GetPrivateProfileIntA("Display", key, 1, base);
		return GetPrivateProfileIntA("Display", key, fallback, settings) != 0;
	}

	void InitHooks()
	{
		RacePreparation::InitHooks();
		s_wheel = ReadIniFlag("bLoadingWheel");
		s_background = ReadIniFlag("bMainMenuBackground");
		bool hooked = s_modelLoadDetour.ReplaceCall(kTileModelLoad, (UInt32)LoadTileModel);
		Log("loading wheel: %s, hook %s", s_wheel ? "on" : "off", hooked ? "installed" : "failed");
		hooked = s_screenNameDetour.ReplaceCall(kWelcomeScreenName, (UInt32)WelcomeScreenName);
		Log("main menu background: %s, hook %s", s_background ? "ours" : "the game's", hooked ? "installed" : "failed");
	}
}
