#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameUI.h"
#include "nvse/PluginAPI.h"
#include "nvse/nvse/SafeWrite.h"
#include "RaceConditions.h"
#include "FormSpec.h"
#include "SceneApi.h"
#include "Log.h"
#include <Windows.h>
#include <algorithm>
#include <cstring>

namespace Drivables::RaceConditions {
	constexpr UInt32 kGetRefWorldspace = 0x575D70, kForceWeather = 0x63D0E0, kResetWeather = 0x63D060;
	constexpr unsigned kMaxWeathers = 16;
	constexpr const char* kHourNames[HourCount] = {"Course time", "Dawn", "Midday", "Dusk", "Night"};

	struct Weather {
		char name[32];
		UInt32 form;
	};

	//kept in the cosave as one record
	struct Held { UInt32 world = 0, weather = 0, hour = CourseHour, entered = 0; };

	static_assert(sizeof(Held) == 16);

	static Weather s_weathers[kMaxWeathers] = {{"Course weather", 0}};
	static unsigned s_weatherCount = 0;
	static Held s_held;
	static Choice s_last;
	static UInt32 s_applied = 0;
	//below zero the sky follows the clock
	static float s_skyHour = -1;

	template<UInt32 Address> class SkyHourHook {
		static inline CallDetour s_detour;

		//0x867DA0 is thiscall on the time globals and hands the hour back on the x87 stack
		static double __fastcall Hook(void* time)
		{
			if (s_skyHour >= 0) return s_skyHour;
			return ThisCall<double>(s_detour.GetOverwrittenAddr(), time);
		}

	public:
		static bool Install() { return s_detour.ReplaceCall(Address, reinterpret_cast<UInt32>(Hook)); }
	};

	static void LoadWeathers()
	{
		if (s_weatherCount) return;
		s_weatherCount = 1;
		char path[MAX_PATH], section[2048];
		DWORD length = GetModuleFileNameA(nullptr, path, sizeof path);
		char* slash = length && length < sizeof path ? std::strrchr(path, '\\') : nullptr;
		if (!slash) return;
		slash[1] = 0;
		if (strcat_s(path, "Data\\config\\DrivablesWeather.ini")) return;
		GetPrivateProfileSectionA("Weather", section, sizeof section, path);
		for (const char* line = section; *line && s_weatherCount < kMaxWeathers; line += std::strlen(line) + 1) {
			const char* equals = std::strchr(line, '=');
			if (!equals || equals == line || line[0] == ';') continue;
			TESForm* form = FormSpec::Resolve(equals + 1);
			if (!form || form->typeID != kFormType_TESWeather) {
				Log("race conditions: weather %s is not loaded, left off the list", line);
				continue;
			}
			Weather& weather = s_weathers[s_weatherCount++];
			strncpy_s(weather.name, line, (std::min)((size_t)(equals - line), sizeof weather.name - 1));
			weather.form = form->refID;
		}
		Log("race conditions: %u weathers on the list", s_weatherCount - 1);
	}

	unsigned WeatherCount()
	{
		LoadWeathers();
		return s_weatherCount;
	}

	const char* WeatherName(unsigned index) { return index < WeatherCount() ? s_weathers[index].name : ""; }

	unsigned WeatherForm(unsigned index) { return index < WeatherCount() ? s_weathers[index].form : 0; }

	unsigned WeatherIndex(unsigned form)
	{
		for (unsigned i = 1; i < WeatherCount(); ++i)
			if (s_weathers[i].form == form) return i;
		return 0;
	}

	const char* HourName(unsigned hour) { return hour < HourCount ? kHourNames[hour] : ""; }

	Choice Last() { return s_last; }

	//each preset sits in the middle of its part of the climate's own day
	static float PresetHour(Sky* sky, unsigned hour)
	{
		//0x595EA0 and 0x596030 = the climate's sunrise begin and sunset end
		float riseBegin = ThisCall<float>(0x595EA0, sky), riseEnd = sky->GetSunriseEnd();
		float setBegin = sky->GetSunsetBegin(), setEnd = ThisCall<float>(0x596030, sky);
		float value = hour == Dawn ? (riseBegin + riseEnd) * 0.5f
			: hour == Midday       ? (riseEnd + setBegin) * 0.5f
			: hour == Dusk         ? (setBegin + setEnd) * 0.5f
								   : (setEnd + riseBegin + 24.0f) * 0.5f;
		return value >= 24.0f ? value - 24.0f : value;
	}

	void Choose(unsigned world, const Choice& choice)
	{
		if (!world || choice.hour >= HourCount) return;
		s_last = choice;
		if (s_held.world == world && s_held.weather == choice.weather && s_held.hour == choice.hour) return;
		s_held = {world, choice.weather, choice.hour, 0};
		Log("race conditions: world %08X weather %08X hour %s", world, choice.weather, kHourNames[choice.hour]);
	}

	void Update()
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		Sky* sky = Sky::Get();
		if (!pc || !pc->parentCell || !sky) return;
		TESWorldSpace* world = ThisCall<TESWorldSpace*>(kGetRefWorldspace, pc);
		bool here = s_held.world && world && world->refID == s_held.world;
		if (here) s_held.entered = 1;
		else if (s_held.entered && ui && ui->currentMode == 1) {
			Log("race conditions: left world %08X, the sky is its own again", s_held.world);
			s_held = {};
		}
		s_skyHour = here && s_held.hour != CourseHour ? PresetHour(sky, s_held.hour) : -1;
		TESForm* form = here && s_held.weather ? LookupForm(s_held.weather) : nullptr;
		TESWeather* wanted = form && form->typeID == kFormType_TESWeather ? static_cast<TESWeather*>(form) : nullptr;
		if (wanted) {
			//the engine clears the override on every climate change and on a script move of the player
			if (sky->overrideWeather != wanted) ThisCall<void>(kForceWeather, sky, wanted, true);
			s_applied = wanted->refID;
		} else if (s_applied) {
			if (sky->overrideWeather && sky->overrideWeather->refID == s_applied) ThisCall<void>(kResetWeather, sky);
			s_applied = 0;
		}
	}

	void Reset()
	{
		s_held = {};
		s_applied = 0;
		s_skyHour = -1;
	}

	void InitHooks()
	{
		//Sky::Update 0x63AC70 copies the hour to sky+0xEC here and reads the clock nowhere else
		bool installed = SkyHourHook<0x63ACDE>::Install();
		Log("race conditions: sky hour site %s", installed ? "chained" : "unavailable");
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (s_held.world && ser->OpenRecord('DRWX', 1)) ser->WriteRecordData(&s_held, sizeof s_held);
	}

	void Load(NVSESerializationInterface* ser, unsigned long version, unsigned long length)
	{
		Held held;
		if (version != 1 || length != sizeof held || ser->ReadRecordData(&held, sizeof held) != sizeof held) return;
		if (held.hour >= HourCount || !ser->ResolveRefID(held.world, &held.world)) return;
		if (held.weather && !ser->ResolveRefID(held.weather, &held.weather)) held.weather = 0;
		s_held = held;
		Log("race conditions: world %08X weather %08X hour %s restored", held.world, held.weather, kHourNames[held.hour]);
	}
}
