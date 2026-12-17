#include <windows.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include "RideViews.h"
#include "drivables/Config.h"
#include "drivables/UserSettings.h"
#include "drivables/Log.h"

namespace Drivables::RideViews {
	enum class Class : unsigned char {
		Car,
		Big,
		Bike,
		Boat,
		Novelty,
		Horse,
		Aircraft,
		Count
	};

	//what a view change moves: the framed hull gap, the gap around mid on a mount's boom, or the boom base itself
	enum class Moves : unsigned char {
		FrameGap,
		MountGap,
		Boom
	};

	struct ClassViews {
		const char* name;
		View list[3];
		unsigned count;
		View start;
		Moves moves;
	};

	static const ClassViews kClasses[(unsigned)Class::Count] = {
		{"car", {View::Near, View::Mid, View::Far}, 3, View::Mid, Moves::FrameGap},
		{"big", {View::Near, View::Mid, View::Far}, 3, View::Mid, Moves::FrameGap},
		{"bike", {View::Near, View::Mid, View::Far}, 3, View::Near, Moves::FrameGap},
		{"boat", {View::Near, View::Mid, View::Far}, 3, View::Mid, Moves::FrameGap},
		{"novelty", {View::Near, View::Far}, 2, View::Near, Moves::FrameGap},
		{"horse", {View::Near, View::Mid, View::Far}, 3, View::Mid, Moves::MountGap},
		{"aircraft", {View::Near, View::Far}, 2, View::Far, Moves::Boom},
	};
	static const char* const kViewNames[3] = {"near", "mid", "far"};

	//a view change is kept in memory and written once the views have rested this long
	constexpr unsigned kSaveDelayMs = 2000;

	static View s_view[(unsigned)Class::Count];
	static std::optional<bool> s_thirdPerson;
	static bool s_loaded = false, s_dirty = false;
	static unsigned s_changedAt = 0;

	static Class ClassFor(const Config& c)
	{
		if (c.livingMount) return Class::Horse;
		if (IsVtolAircraft(c)) return Class::Aircraft;
		if (c.boat) return Class::Boat;
		if (c.bicycle || c.motorcycle || c.hoverBike) return Class::Bike;
		if (c.hopper || c.standingRider || c.humanPowered) return Class::Novelty;
		if (c.monsterTruck || c.tandemRear || c.tracked || c.industrialMachine) return Class::Big;
		return Class::Car;
	}

	static unsigned IndexOf(const ClassViews& views, View view)
	{
		for (unsigned i = 0; i < views.count; i++)
			if (views.list[i] == view) return i;
		return 0;
	}

	static void UserFilePath(char* out, size_t size)
	{
		if (!UserSettings::ConfigPath("NewVegasDrivables_views.ini", out, size)) out[0] = 0;
	}

	static void EnsureLoaded()
	{
		if (s_loaded) return;
		s_loaded = true;
		for (unsigned i = 0; i < (unsigned)Class::Count; i++) s_view[i] = kClasses[i].start;
		char path[MAX_PATH];
		UserFilePath(path, sizeof(path));
		std::ifstream file(path);
		std::string line;
		while (file.is_open() && std::getline(file, line)) {
			size_t eq = line.find('=');
			if (line.empty() || line[0] == ';' || line[0] == '[' || eq == std::string::npos) continue;
			std::string key = line.substr(0, eq), value = line.substr(eq + 1);
			while (!value.empty() && (value.back() == '\r' || value.back() == ' ')) value.pop_back();
			if (key == "pov") {
				if (value == "first") s_thirdPerson = false;
				else if (value == "third") s_thirdPerson = true;
				continue;
			}
			for (unsigned i = 0; i < (unsigned)Class::Count; i++) {
				if (key != kClasses[i].name) continue;
				for (unsigned j = 0; j < kClasses[i].count; j++)
					if (value == kViewNames[(unsigned)kClasses[i].list[j]]) s_view[i] = kClasses[i].list[j];
			}
		}
	}

	static void Save()
	{
		char path[MAX_PATH];
		UserFilePath(path, sizeof(path));
		std::ostringstream text;
		text << ";written by New Vegas Drivables when the camera view changes, safe to delete\n[Views]\n";
		if (s_thirdPerson.has_value()) text << "pov=" << (*s_thirdPerson ? "third" : "first") << '\n';
		for (unsigned i = 0; i < (unsigned)Class::Count; i++)
			text << kClasses[i].name << '=' << kViewNames[(unsigned)s_view[i]] << '\n';
		if (UserSettings::WriteText(path, text.str())) s_dirty = false;
	}

	void Tick(unsigned now)
	{
		if (s_dirty && now - s_changedAt >= kSaveDelayMs) Save();
	}

	void Flush()
	{
		if (s_dirty) Save();
	}

	static Moves MovesFor(const Config& c) { return kClasses[(unsigned)ClassFor(c)].moves; }

	bool Cycles(const Config& c)
	{
		if (c.fixedWing) return false;
		return MovesFor(c) == Moves::Boom ? c.camDistFar > c.camDistMin : c.camFrameGap > 0;
	}

	bool FramesHull(const Config& c) { return MovesFor(c) == Moves::FrameGap; }

	static void Changed()
	{
		s_dirty = true;
		s_changedAt = GetTickCount();
	}

	bool EntryThirdPerson(bool fallbackThird)
	{
		EnsureLoaded();
		return s_thirdPerson.value_or(fallbackThird);
	}

	void RememberPov(bool third)
	{
		EnsureLoaded();
		if (s_thirdPerson == third) return;
		s_thirdPerson = third;
		Changed();
	}

	static void Set(Class type, View view)
	{
		if (s_view[(unsigned)type] == view) return;
		s_view[(unsigned)type] = view;
		Changed();
	}

	void EnterFromFirst(const Config& config)
	{
		EnsureLoaded();
		Class type = ClassFor(config);
		Set(type, kClasses[(unsigned)type].list[0]);
	}

	bool Advance(const Config& config)
	{
		EnsureLoaded();
		Class type = ClassFor(config);
		const ClassViews& views = kClasses[(unsigned)type];
		unsigned index = IndexOf(views, s_view[(unsigned)type]);
		if (index + 1 >= views.count) return false;
		Set(type, views.list[index + 1]);
		return true;
	}

	bool Step(const Config& config, int direction)
	{
		EnsureLoaded();
		Class type = ClassFor(config);
		const ClassViews& views = kClasses[(unsigned)type];
		int index = (int)IndexOf(views, s_view[(unsigned)type]) + (direction > 0 ? 1 : -1);
		if (!direction || index < 0 || index >= (int)views.count) return false;
		Set(type, views.list[index]);
		return true;
	}

	static View Current(const Config& config)
	{
		EnsureLoaded();
		return Cycles(config) ? s_view[(unsigned)ClassFor(config)] : View::Mid;
	}

	float Gap(const Config& config)
	{
		switch (Current(config)) {
			case View::Near: return config.camFrameGapNear;
			case View::Far: return config.camFrameGapFar;
			default: return config.camFrameGap;
		}
	}

	float Boom(const Config& config)
	{
		return MovesFor(config) == Moves::Boom && Current(config) == View::Far ? config.camDistFar : config.camDistMin;
	}

	float RestPitch(const Config& config)
	{
		float pitch = Current(config) == View::Near ? config.camPitchNear
			: Current(config) == View::Far          ? config.camPitchFar
													: config.camPitchMid;
		return std::isfinite(pitch) ? pitch : 2.6f;
	}

	const char* Name(const Config& config) { return kViewNames[(unsigned)Current(config)]; }
}
