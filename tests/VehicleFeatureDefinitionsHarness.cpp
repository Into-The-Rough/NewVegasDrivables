#include "../drivables/VehicleFeatureDefinitions.h"
#include "../drivables/BumperProfiles.h"
#include "../drivables/GeneratedDoorProfiles.h"
#include "../drivables/RearLightProfiles.h"
#include "../drivables/VehicleGlass.h"
#include <cassert>
#include <cstdio>

using namespace Drivables::VehicleFeatures;

static bool Resolve(const std::string& text, FormKind kind, std::uint32_t& id, std::string& why, void*)
{
	if (kind != FormKind::MovableStatic) { why = "wrong record type"; return false; }
	if (text == "First.esp|001234") id = 0x01001234;
	else if (text == "Second.esp|001234") id = 0x02001234;
	else { why = "missing plugin or record"; return false; }
	return true;
}

static Section Make(const char* kind, const char* id, std::initializer_list<std::pair<const char*, const char*>> fields)
{
	Section s{kind, id, "example.ini", 10, {}};
	for (const auto& f : fields) s.fields.push_back({f.first, f.second, static_cast<unsigned>(s.fields.size() + 11)});
	return s;
}

static Section DoorSection(const char* id = "left")
{
	return Make("Door", id, {{"sParts", "example.cars:coupe"}, {"iSide", "0"},
		{"sProp", "First.esp|001234"}, {"sNode", "DoorFL"}, {"sMarker", "CoupeDoorDebris"},
		{"vCenterOffset", "1, 2, 3"}, {"vMinimum", "-10,-10,-10"}, {"vMaximum", "10,10,10"}});
}

static void Set(Section& section, const char* key, const char* value)
{
	for (auto& f : section.fields) if (f.key == key) { f.value = value; return; }
	section.fields.push_back({key, value, 99});
}

static void Reject(const std::vector<Section>& sections, const char* key)
{
	Definitions output;
	output.drivers.push_back({}); output.drivers[0].id = "preserve:existing";
	std::vector<Error> errors;
	assert(!Parse("example.cars", sections, Resolve, nullptr, output, errors));
	assert(output.drivers.size() == 1 && output.drivers[0].id == "preserve:existing");
	bool found = false;
	for (const auto& error : errors) {
		assert(error.source.file == "example.ini" && error.source.line >= 10);
		if (error.source.key == key) found = true;
	}
	assert(found);
}

int main()
{
	static_assert(std::extent<decltype(Drivables::BumperProfiles::Profile::parts)>::value == 2);
	static_assert(std::extent<decltype(Drivables::GeneratedDoorProfiles::Profile::side)>::value == 4);
	static_assert(std::extent<decltype(Drivables::RearLightProfiles::Profile::parts)>::value == 2);
	static_assert(Drivables::VehicleGlass::kPanelCapacity == 16);
	Definitions output;
	std::vector<Error> errors;
	auto driver = Make("DriverPack", "coupe", {{"sFolder", "characters\\coupe"},
		{"sIdlePath", "idle.kf"}, {"fIdleSeconds", "16.6667"},
		{"sHornPath", "horn.kf"}, {"fHornSeconds", "1"}});
	auto transition = Make("Transition", "coupe", {{"sMountPath", "characters/coupe/in.kf"},
		{"sDismountPath", "characters/coupe/out.kf"}, {"sMountSequence", "CoupeIn"},
		{"sDismountSequence", "CoupeOut"}, {"fMountSeconds", "3"}, {"fDismountSeconds", "2.5"},
		{"vStanding", "-8.1,68.6,20"}, {"iAuthoredDoors", "1"}, {"bRequiresDriverDoor", "1"}});
	auto left = DoorSection();
	auto right = DoorSection("right"); Set(right, "iSide", "1"); Set(right, "sProp", "Second.esp|001234");
	assert(Parse("example.cars", {driver, transition, left, right}, Resolve, nullptr, output, errors));
	assert(errors.empty());
	assert(output.drivers[0].id == "example.cars:coupe");
	assert(output.drivers[0].folder == "characters\\coupe\\");
	assert(output.drivers[0].clips[CarAnimPolicy::kGIdle].loop);
	assert(!output.drivers[0].clips[CarAnimPolicy::kGHorn].loop);
	assert(output.drivers[0].clips[CarAnimPolicy::kGSteerLStart].path.empty());
	assert(output.transitions[0].dismount.seconds == 2.5f);
	assert(output.doors[0].prop.id != output.doors[1].prop.id);
	assert(output.doors[0].prop.id == 0x01001234 && output.doors[1].prop.id == 0x02001234);
	Reject({left, left}, "iSide");
	auto bad = left; Set(bad, "fTypo", "1"); Reject({bad}, "fTypo");
	bad = left; Set(bad, "vMinimum", "nan,0,0"); Reject({bad}, "vMinimum");
	bad = left; Set(bad, "vMinimum", "11,0,0"); Reject({bad}, "vMaximum");
	bad = left; Set(bad, "vMinimum", "0,0,0,0"); Reject({bad}, "vMinimum");
	bad = left; Set(bad, "iSide", "2"); Reject({bad}, "iSide");
	bad = left; Set(bad, "sProp", "001234"); Reject({bad}, "sProp");
	bad = left; Set(bad, "sProp", "Missing.esp|001234"); Reject({bad}, "sProp");
	bad = left; Set(bad, "sParts", "coupe"); Reject({bad}, "sParts");
	bad = driver; Set(bad, "sFolder", "../outside"); Reject({bad}, "sFolder");
	bad = driver; Set(bad, "sIdlePath", "C:\\outside.kf"); Reject({bad}, "sIdlePath");
	bad = driver; Set(bad, "fIdleSeconds", "inf"); Reject({bad}, "fIdleSeconds");
	bad = driver; Set(bad, "fIdleSeconds", "0"); Reject({bad}, "fIdleSeconds");
	bad = driver; Set(bad, "sGearPath", "gear.kf"); Reject({bad}, "fGearSeconds");
	bad = transition; Set(bad, "iAuthoredDoors", "0"); Reject({bad}, "bRequiresDriverDoor");
	bad = transition; Set(bad, "fMountSeatSeconds", "4"); Reject({bad}, "fMountSeatSeconds");
	bad = transition; Set(bad, "fDismountSeatSeconds", "-1"); Reject({bad}, "fDismountSeatSeconds");
	bad = transition; Set(bad, "bRequiresDriverDoor", "true"); Reject({bad}, "bRequiresDriverDoor");
	bad = left; bad.fields.push_back(bad.fields.front()); Reject({bad}, "sParts");
	auto bumper = Make("Bumper", "front", {{"sParts", "example.cars:coupe"}, {"iSlot", "0"},
		{"sProp", "First.esp|001234"}, {"sNode", "Front"}, {"sMarker", "FrontDebris"},
		{"vPivot", "0,0,0"}, {"vCenterOffset", "1,2,3"}, {"vMinimum", "0,0,0"},
		{"vMaximum", "1,2,3"}, {"mLooseRotation", "1,0,0,0,1,0,0,0,1"}, {"fHealth", "80"}});
	assert(Parse("example.cars", {bumper}, Resolve, nullptr, output, errors));
	assert(output.bumpers[0].health == 80 && output.bumpers[0].debrisScale == 1);
	bad = bumper; Set(bad, "mLooseRotation", "-1,0,0,0,1,0,0,0,1"); Reject({bad}, "mLooseRotation");
	bad = bumper; Set(bad, "fDebrisScale", "-1"); Reject({bad}, "fDebrisScale");
	std::vector<Section> glass;
	for (unsigned i = 0; i < 17; ++i) {
		auto s = Make("Glass", "window", {{"sParts", "example.cars:coupe"}, {"sShape", "glass"}, {"sGroup", "primary"}});
		s.id += std::to_string(i); Set(s, "sShape", ("glass" + std::to_string(i)).c_str());
		glass.push_back(s);
	}
	Reject(glass, "sParts");
	glass.pop_back();
	assert(Parse("example.cars", glass, Resolve, nullptr, output, errors));
	Set(glass.back(), "bMeshPicking", "1"); Reject(glass, "bMeshPicking");
	auto lamp = Make("RearLamp", "left", {{"sParts", "example.cars:coupe"}, {"iSlot", "0"},
		{"vMinimum", "0,0,0"}, {"vMaximum", "1,1,1"}, {"sBrakeGlow", "BrakeLeft"},
		{"sReverseGlow", "ReverseLeft"}, {"sDeadBrake", "DeadBrakeLeft"}, {"sDeadReverse", "DeadReverseLeft"}});
	assert(Parse("example.cars", {lamp}, Resolve, nullptr, output, errors));
	assert(output.rearLamps[0].parents[0] == "BrakeLights" && output.rearLamps[0].parents[1] == "ReverseLights");
	Set(lamp, "sBrakeParent", "CustomBrake"); Set(lamp, "sReverseParent", "CustomReverse");
	assert(Parse("example.cars", {lamp}, Resolve, nullptr, output, errors));
	assert(output.rearLamps[0].parents[0] == "CustomBrake" && output.rearLamps[0].parents[1] == "CustomReverse");
	Set(lamp, "sReverseParent", "CustomBrake"); Reject({lamp}, "sReverseParent");
	std::puts("vehicle feature definitions: passed");
}
