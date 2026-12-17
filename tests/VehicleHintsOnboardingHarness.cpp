#include "Boundary.h"
#include "Hints.h"
#include "RideControls.h"
#include <cassert>
#include <cstdlib>
#include <fstream>
#include <map>
#include <string>

namespace H = Drivables::Hints;
namespace R = Drivables::RideControls;
static std::map<std::string, std::string> ini;
static std::string fixturePath;
static OSInputGlobals input;

static void RuntimePath(const char* path)
{
	assert(!std::strcmp(path, "D:\\Game\\Data\\config\\NewVegasDrivables_hints.ini"));
}

unsigned GetModuleFileNameA(void*, char* out, unsigned size)
{
	return unsigned(std::snprintf(out, size, "%s", "D:\\Game\\FalloutNV.exe"));
}

int GetPrivateProfileIntA(const char* section, const char* key, int fallback, const char* path)
{
	RuntimePath(path);
	assert(!std::strcmp(section, "Hints"));
	auto found = ini.find(key);
	return found == ini.end() ? fallback : std::atoi(found->second.c_str());
}

unsigned GetPrivateProfileStringA(const char* section, const char* key, const char* fallback,
	char* out, unsigned size, const char* path)
{
	RuntimePath(path);
	assert(!std::strcmp(section, "Hints"));
	auto found = ini.find(key);
	std::snprintf(out, size, "%s", found == ini.end() ? fallback : found->second.c_str());
	return unsigned(std::strlen(out));
}

int WritePrivateProfileStringA(const char* section, const char* key, const char* value, const char* path)
{
	RuntimePath(path);
	assert(!std::strcmp(section, "Hints"));
	ini[key] = value;
	std::ofstream file(fixturePath, std::ios::trunc);
	for (const auto& row : ini) file << row.first << '=' << row.second << '\n';
	return bool(file);
}

unsigned GetLastError() { return 0; }

int GetKeyNameTextA(LONG, char* out, int size) { return std::snprintf(out, size, "KEY"); }

void Log(const char*, ...) {}

OSInputGlobals* OSInputGlobals::GetSingleton() { return &input; }

namespace Drivables::ConfigMenu {
	unsigned ToggleKey() { return 68; }
}

namespace Drivables::Plane {
	bool ManualAerobatics() { return false; }
}

namespace Drivables::RideControls {
	bool PadUsedLast() { return false; }

	unsigned MenuChord() { return 0; }

	uint8_t PadCode(Action) { return kPadNone; }

	uint8_t KitPadCode(Action) { return kPadNone; }

	Binding KeyBinding(Action action) { return DefaultKey(action); }

	uint64_t PresentMask() { return ~0ull; }

	bool Pressed(Action) { return false; }

	void TipPadCodes(Ride, uint8_t (&codes)[kActionCount])
	{
		for (auto& code : codes) code = kPadNone;
	}
}

static H::Inputs Calm()
{
	H::Inputs inputs;
	inputs.calm = true;
	return inputs;
}

int main(int argc, char** argv)
{
	assert(argc == 3);
	fixturePath = argv[2];
	std::ifstream file(fixturePath);
	std::string line;
	while (std::getline(file, line)) {
		auto separator = line.find('=');
		if (separator != std::string::npos) ini[line.substr(0, separator)] = line.substr(separator + 1);
	}
	std::memset(input.keyBinds, 0xFF, sizeof input.keyBinds);
	std::memset(input.mouseBinds, 0xFF, sizeof input.mouseBinds);
	std::string scenario = argv[1];
	auto inputs = Calm();
	if (scenario == "first") {
		assert(!H::Enabled() && !H::ChoiceAnswered() && !H::InspectionGuidePending());
		assert(!H::VehicleChoiceWaiting() && !H::ChoicePending());
		H::RequestVehicleChoice();
		assert(H::VehicleChoiceWaiting() && !H::ChoicePending());
		inputs.calm = false;
		H::Update(inputs, 0);
		assert(!H::ChoicePending());
		inputs.calm = true;
		H::Update(inputs, 0);
		assert(H::ChoicePending() && !inputs.riding);
		H::CancelVehicleChoice();
		assert(!H::VehicleChoiceWaiting() && !H::ChoicePending() && !H::ChoiceAnswered());
		H::RequestVehicleChoice();
		assert(H::ChoicePending());
		H::PostponeChoice();
		assert(!H::VehicleChoiceWaiting() && !H::ChoicePending());
		H::RequestVehicleChoice();
		assert(H::VehicleChoiceWaiting() && H::ChoicePending());
		H::Choose(true);
		assert(H::Enabled() && H::ChoiceAnswered() && !H::VehicleChoiceWaiting() && !H::ChoicePending());
		assert(H::InspectionGuidePending());
		H::RequestVehicleChoice();
		assert(!H::VehicleChoiceWaiting());
		assert(H::HorseGuides() == 0);
		H::CompleteGuide(1);
		H::CompleteGuide(4);
		assert(H::ReadGuides() == 5);
		H::CompleteHorseGuide(1);
		H::CompleteHorseGuide(1);
		assert(H::HorseGuides() == 1 && ini["iHorseGuides"] == "1");
		assert(H::Learned("horse.viewsteer") && !H::Learned("horse.stable"));
		H::Used("any.menu");
		H::Used("car.service");
		for (unsigned i = 0; i < 30; ++i) H::Update(inputs, .1f);
		assert(H::Learned("any.menu") && H::Learned("car.service") && H::InspectionGuidePending());
		assert(ini["iMode"] == "1" && ini["bInspectionShown"] == "0");
	} else if (scenario == "reload_unshown") {
		assert(H::Enabled() && H::ChoiceAnswered() && !H::VehicleChoiceWaiting());
		assert(H::InspectionGuidePending() && H::Learned("car.service"));
		assert(H::HorseGuides() == 1);
		assert(H::Learned("horse.viewsteer"));
		H::CompleteHorseGuide(2);
		assert(H::HorseGuides() == 3 && H::Learned("horse.stable"));
		H::RequestVehicleChoice();
		H::Update(inputs, 0);
		assert(!H::VehicleChoiceWaiting() && !H::ChoicePending());
		inputs.riding = true;
		inputs.ride = R::Ride::Car;
		H::Update(inputs, .1f);
		assert(H::InspectionGuidePending());
		input.keyBinds[R::kActivate] = 44;
		inputs.crusherBed = true;
		H::Card cards[2];
		assert(!H::AlertCards(cards, 2));
		for (int i = 0; i < 6; ++i) H::Update(inputs, .1f);
		assert(H::AlertCards(cards, 2) == 1 && cards[0].segments[0].key);
		assert(!strcmp(cards[0].segments[0].text, "KEY"));
		inputs.crusherBed = false;
		H::Update(inputs, .1f);
		assert(!H::AlertCards(cards, 2));
		H::InspectionGuideShown();
		assert(!H::InspectionGuidePending() && ini["bInspectionShown"] == "1");
		H::InspectionGuideShown();
		assert(ini["bInspectionShown"] == "1");
	} else if (scenario == "reload_shown") {
		assert(H::Enabled() && !H::InspectionGuidePending());
		assert(H::ReadGuides() == 5);
		assert(H::HorseGuides() == 3);
		H::Reset();
		assert(H::Enabled() && H::ChoiceAnswered() && H::InspectionGuidePending());
		assert(!H::Learned("car.service") && ini["bInspectionShown"] == "0");
		assert(!H::ReadGuides() && ini["iReadGuides"] == "0");
		assert(H::HorseGuides() == 0 && ini["iHorseGuides"] == "0" && !H::Learned("horse.viewsteer"));
		H::SetEnabled(false);
		assert(!H::InspectionGuidePending());
		H::SetEnabled(true);
		assert(H::InspectionGuidePending());
	} else if (scenario == "no") {
		H::Update(inputs, 0);
		H::RequestVehicleChoice();
		assert(H::ChoicePending());
		H::Choose(false);
		assert(!H::Enabled() && H::ChoiceAnswered() && !H::VehicleChoiceWaiting() && !H::ChoicePending());
		assert(!H::InspectionGuidePending() && ini["iMode"] == "0");
		H::RequestVehicleChoice();
		assert(!H::VehicleChoiceWaiting());
	} else if (scenario == "reload_no") {
		assert(H::ChoiceAnswered() && !H::Enabled() && !H::InspectionGuidePending());
		H::RequestVehicleChoice();
		assert(!H::VehicleChoiceWaiting());
		H::Reset();
		assert(H::ChoiceAnswered() && !H::Enabled() && !H::InspectionGuidePending());
		H::SetEnabled(true);
		assert(H::InspectionGuidePending());
	} else if (scenario == "legacy") {
		assert(H::Enabled() && H::ChoiceAnswered() && H::Learned("car.service"));
		assert(H::InspectionGuidePending());
		H::Used("any.menu");
		H::Used("car.service");
		H::Update(inputs, .1f);
		assert(H::InspectionGuidePending());
	} else if (scenario == "fallback") {
		H::Update(inputs, .1f);
		assert(!H::ChoicePending());
		inputs.riding = true;
		inputs.ride = R::Ride::Car;
		H::Update(inputs, .1f);
		assert(!H::ChoicePending());
		for (unsigned i = 0; i < 25; ++i) H::Update(inputs, .1f);
		assert(H::ChoicePending());
		H::PostponeChoice();
		assert(!H::ChoicePending());
		inputs.riding = false;
		inputs.ride = R::Ride::OnFoot;
		H::Update(inputs, .1f);
		for (unsigned i = 0; i < 4; ++i) {
			inputs.x += 50;
			H::Update(inputs, .1f);
		}
		H::RequestVehicleChoice();
		assert(H::ChoicePending());
		H::CancelVehicleChoice();
		assert(!H::ChoicePending());
	} else assert(false);
	std::printf("PASS hint onboarding %s\n", scenario.c_str());
}
