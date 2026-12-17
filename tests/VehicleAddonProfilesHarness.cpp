#include "../drivables/VehicleAddonProfiles.h"
#include <algorithm>
#include <iostream>
#include <map>
#include <string>
#include <vector>

using namespace Drivables;

void Log(const char*, ...) {}

namespace
{
	unsigned checks = 0, failures = 0;

	void Check(bool condition, const char* message)
	{
		++checks;
		if (!condition) { ++failures; std::cerr << "FAIL: " << message << '\n'; }
	}

	void Set(VehiclePacks::Vehicle& vehicle, const std::string& key, const std::string& value)
	{
		for (auto& field : vehicle.fields) if (field.key == key) { field.value = value; return; }
		vehicle.fields.push_back({ vehicle.source, "Vehicle coupe", key, value, static_cast<unsigned>(vehicle.fields.size() + 2) });
	}

	VehiclePacks::Vehicle Fixture(const std::string& plugin = "Alpha.esp")
	{
		VehiclePacks::Vehicle vehicle{ "alpha:coupe", "alpha/vehicles.ini", {} };
		const std::pair<const char*, const char*> values[] = {
			{ "sTemplate", "drivables:road-car-v1" }, { "sPrompt", "Drive Coupe" },
			{ "fMass", "1200" }, { "fDynamicsFrontDistance", "1.3" }, { "fDynamicsRearDistance", "1.2" },
			{ "fDynamicsHalfTrack", "0.75" }, { "fDynamicsCGHeight", "0.55" },
			{ "wheelRadiusUnitF", "14" }, { "wheelRadiusUnitR", "14" },
			{ "wheelHalfWidthUnitF", "5" }, { "wheelHalfWidthUnitR", "5" },
			{ "WheelUpF", "18" }, { "WheelUpR", "18" }, { "restLengthF", "6" }, { "restLengthR", "6" },
			{ "fSuspensionHalfTrackF", "34" }, { "fSuspensionHalfTrackR", "34" },
			{ "fProbeFrontPosX", "60" }, { "fProbeFrontPosZ", "20" },
			{ "fProbeRearPosX", "-55" }, { "fProbeRearPosZ", "20" }, { "fProbeRear2PosX", "-55" },
			{ "fProbeHalfWidth", "34" }, { "fProbeHeight", "20" }, { "fProbeDepthTolerance", "8" },
			{ "fDriverSeatFwd", "0" }, { "fDriverSeatSide", "-14" }, { "fDriverSeatZ", "20" },
			{ "fSeat1stFwd", "0" }, { "fSeat1stZ", "20" }, { "fSeat1stCameraZOffset", "0" },
			{ "camDistMin", "200" }, { "camOffsetZ", "60" }, { "fExitSideOffset", "65" },
			{ "fEngineTorque", "250" }, { "fBrakeTorque", "1500" }, { "iGears", "3" },
			{ "fFinalDrive", "3.5" }, { "fReverseRatio", "3" },
			{ "fEngineIdleRPM", "800" }, { "fEngineRedlineRPM", "6000" },
			{ "fGearRatio1", "3" }, { "fGearRatio2", "2" }, { "fGearRatio3", "1" }
		};
		for (const auto& value : values) Set(vehicle, value.first, value.second);
		Set(vehicle, "sForm", plugin + "|001234");
		return vehicle;
	}

	const std::map<std::string, std::pair<UInt32, std::string>> forms{
		{ "Alpha.esp|001234", { 0x01001234, "CONT" } },
		{ "Beta.esp|001234", { 0x02001234, "CONT" } },
		{ "Alpha.esp|001235", { 0x01001235, "CONT" } },
		{ "Alpha.esp|001236", { 0x01001236, "IDLE" } },
		{ "Alpha.esp|001237", { 0x01001237, "KEYM" } },
		{ "Alpha.esp|001238", { 0x01001238, "WEAP" } },
		{ "Alpha.esp|001239", { 0x01001239, "MSTT" } },
	};

	UInt32 Resolve(const std::string& spec, const char* type)
	{
		const auto found = forms.find(spec);
		return found != forms.end() && found->second.second == type ? found->second.first : 0;
	}

	bool Build(const VehiclePacks::Vehicle& vehicle, UInt32& base, Config& output,
		std::vector<VehiclePacks::Diagnostic>& errors, const Config& global = Config())
	{
		return VehicleAddons::Build(vehicle, global, Resolve, base, output, errors);
	}

	bool Rejected(const std::string& key, const std::string& value)
	{
		auto vehicle = Fixture();
		Set(vehicle, key, value);
		UInt32 base = 0xABCDEF;
		Config output;
		output.mass = 777;
		output.hulkLow = 0xFEDCBA;
		std::vector<VehiclePacks::Diagnostic> errors;
		const bool success = Build(vehicle, base, output, errors);
		return !success && !errors.empty() && base == 0xABCDEF && output.mass == 777 && output.hulkLow == 0xFEDCBA;
	}
}

int main()
{
	UInt32 base = 0;
	Config output;
	std::vector<VehiclePacks::Diagnostic> errors;
	auto vehicle = Fixture();
	Check(Build(vehicle, base, output, errors), "complete road-car profile builds");
	for (const auto& error : errors) std::cerr << error.key << ": " << error.message << '\n';
	Check(base == 0x01001234 && output.mass == 1200 && output.qualifiedForms, "base resolved and geometry applied");
	Check(output.oneBody && output.havokDrive && output.nodeWheels && !output.creatureAnims, "road-car selects one-body contract");
	UInt32 otherBase = 0;
	Check(Build(Fixture("Beta.esp"), otherBase, output, errors) && otherBase == 0x02001234 && otherBase != base, "same local form in different plugins stays distinct");

	for (const char* key : { "fMass", "fDynamicsFrontDistance", "wheelRadiusUnitF", "fDriverSeatZ", "fSeat1stZ", "fEngineTorque", "fGearRatio2", "sForm", "sTemplate" }) {
		auto missing = Fixture();
		missing.fields.erase(std::remove_if(missing.fields.begin(), missing.fields.end(), [&](const auto& field) { return field.key == key; }), missing.fields.end());
		errors.clear();
		Check(!Build(missing, base, output, errors), "missing authored geometry, identity or drivetrain rejects");
	}
	for (const char* value : { "nan", "inf", "-inf", "12junk", "", "TODO", "0", "-1" })
		Check(Rejected("fMass", value), "invalid mass rejects without changing outputs");
	for (const char* value : { "true", "false", "2", "-1", "1.0" })
		Check(Rejected("bOneBody", value), "boolean requires literal zero or one");
	for (const auto& value : { "001234", "Alpha.esp|", "Alpha.esp|000000", "Alpha.esp|01001234", "Alpha.esp|001234|1", "../Alpha.esp|001234", "Alpha.esp|xyz", "none", "Missing.esp|001234", "Alpha.esp|001236" })
		Check(Rejected("sForm", value), "invalid missing or wrong-type hull rejected");
	Check(Rejected("sTemplate", "drivables:boat-v1"), "unsupported template rejected");
	Check(Rejected("fMadeUpSetting", "1"), "unknown scalar rejected");
	Check(Rejected("sPrompt", std::string(256, 'x')), "text overflow rejects rather than truncates");
	Check(Rejected("sDriverPack", std::string(96, 'x')), "feature ID overflow rejected");
	for (const char* value : { ":seat", "pack:", "PACK:seat", "pack:seat:extra", "pack:-seat", "-pack:seat" })
		Check(Rejected("sDriverPack", value), "malformed qualified feature ID rejected");
	Check(Rejected("sAudioProfile", "legacy-unqualified"), "new audio binding requires namespace");
	Check(Rejected("sSndHorn", "../private/horn.wav"), "asset path traversal rejected");
	Check(Rejected("sSndHorn", "C:\\private\\horn.wav"), "absolute asset path rejected");
	for (const char* key : { "bBoat", "bFixedWing", "bCreatureAnims", "bLivingMount", "bVTOL", "bRotorcraftPresentation", "bHumanPowered", "bTractorBeam", "bTurret" })
		Check(Rejected(key, "1"), "incompatible vehicle class rejected");
	for (const char* key : { "fDynamicsCGHeight", "fSuspensionHalfTrackF", "fProbeHalfWidth", "fProbeHeight", "fEngineTorque", "fBrakeTorque" })
		Check(Rejected(key, "0"), "essential positive dimensions and torque cannot be zero");
	Check(Rejected("fGearRatio2", "3"), "equal gear ratios rejected");
	Check(Rejected("fGearRatio3", "0"), "zero gear ratio rejected");
	Check(Rejected("fEngineRedlineRPM", "800"), "redline must exceed idle");
	Check(Rejected("iGears", "0"), "zero gears rejected");

	vehicle = Fixture();
	Set(vehicle, "sHulkID", "Alpha.esp|001235");
	Set(vehicle, "sDriverIdleID", "Alpha.esp|001236");
	Set(vehicle, "sKeyID", "Alpha.esp|001237");
	Set(vehicle, "sWeaponID", "Alpha.esp|001238");
	Set(vehicle, "sDoorLeftID", "Alpha.esp|001239");
	errors.clear();
	Check(Build(vehicle, base, output, errors), "optional forms resolve with required record types");
	Check(output.hulkLow == 0x01001235 && output.driverIdleLow == 0x01001236 && output.keyLow == 0x01001237 && output.weaponLow == 0x01001238 && output.doorLeftLow == 0x01001239, "optional forms preserve complete resolved IDs");
	Check(Rejected("sHulkID", "Alpha.esp|001236"), "wreck requires container record");
	Set(vehicle, "sHulkID", "none");
	errors.clear();
	Check(Build(vehicle, base, output, errors) && output.hulkLow == 0, "explicit none clears optional form");

	Config global;
	global.hulkLow = global.keyLow = global.driverIdleLow = global.weaponLow = 0xFF;
	global.liveryCount = 1;
	global.passengerSeats[0].idleLow = 0xFF;
	global.boat = global.creatureAnims = 1;
	errors.clear();
	Check(Build(Fixture(), base, output, errors, global) && !output.hulkLow && !output.keyLow && !output.driverIdleLow && !output.weaponLow && !output.liveryCount && !output.passengerSeats[0].idleLow && !output.boat && !output.creatureAnims, "omitted optional forms and class flags cannot inherit global fleet identities");
	global.topSpeed = 99999;
	global.tireCornerStiffnessF = 1;
	global.camOffsetZ = 99999;
	global.keyBoost = 31;
	global.keyTrimUp = 32;
	global.keyTrimDown = 33;
	global.handlingPreset = 2;
	global.sndIdle = 0;
	global.autoHeadlights = false;
	global.fitShortDriver = true;
	global.vehicleDeformation = false;
	global.stingerVolume = 0.25f;
	global.camRollMax = 7;
	global.slowmoJump = 0.2f;
	global.glassRain = 0;
	global.camDirector = !Config().camDirector;
	errors.clear();
	Check(Build(Fixture(), base, output, errors, global), "profile builds over changed player policy");
	Check(output.topSpeed == Config().topSpeed && output.tireCornerStiffnessF == Config().tireCornerStiffnessF && output.camOffsetZ == 60, "mutable global handling cannot change versioned template or authored camera fit");
	Check(output.fitShortDriver, "addon vehicles inherit the driver seat fit preference");
	Check(output.keyBoost == 31 && output.keyTrimUp == 32 && output.keyTrimDown == 33 && output.handlingPreset == 2, "all classes of input and handling policy retained");
	Check(!output.sndIdle && !output.autoHeadlights && !output.vehicleDeformation && output.stingerVolume == 0.25f, "audio display and damage user gates retained");
	for (const char* key : {"iKeyBoost", "iHandlingPreset", "bSndIdle", "bVehicleDeformation", "bAutoHeadlights", "bFitShortDriver", "fStingerVolume", "iCombatTargetForm"})
		Check(Rejected(key, "1"), "vehicle cannot change player controls global policy or surrogate identity");
	Check(output.camRollMax == 7 && output.slowmoJump == 0.2f && !output.glassRain && output.camDirector == global.camDirector, "global camera and display settings reach an addon vehicle");
	vehicle = Fixture();
	Set(vehicle, "fCamRollMax", "3");
	errors.clear();
	Check(Build(vehicle, base, output, errors, global) && output.camRollMax == 3 && output.slowmoJump == 0.2f, "a camera value the vehicle sets stays its own");
	vehicle = Fixture();
	Set(vehicle, "bHasSndIdle", "1");
	errors.clear();
	Check(Build(vehicle, base, output, errors, global) && output.sndIdleCap && !output.sndIdle, "authored audio capability cannot override user gate");

	vehicle = Fixture();
	Set(vehicle, "sLiveryIDs", "Alpha.esp|001235,Beta.esp|001234");
	errors.clear();
	Check(Build(vehicle, base, output, errors) && output.liveryCount == 2 && output.liveryLows[0] == 0x01001235 && output.liveryLows[1] == 0x02001234, "liveries preserve qualified form identity");
	Check(Rejected("sLiveryIDs", ""), "empty livery list must be explicit none");
	Check(Rejected("sLiveryIDs", "Alpha.esp|001235,"), "trailing livery comma rejected");
	Check(Rejected("sLiveryIDs", "Alpha.esp|001235,Alpha.esp|001235"), "duplicate livery form rejected");
	Set(vehicle, "sPassenger1IdleID", "Alpha.esp|001236");
	Set(vehicle, "iNumCompanions", "1");
	Set(vehicle, "fPassenger1FwdOffset", "0");
	Set(vehicle, "fPassenger1SideOffset", "35");
	Set(vehicle, "fPassenger1ZOffset", "0");
	errors.clear();
	Check(Build(vehicle, base, output, errors) && output.passengerSeats[0].idleLow == 0x01001236, "passenger idle accepts complete resolved form");

	Check(Rejected("iNumCompanions", "1"), "enabled passenger cannot inherit a default pose or position");
	for (const char* key : {"sPassenger1IdleID", "fPassenger1FwdOffset", "fPassenger1SideOffset", "fPassenger1ZOffset"}) {
		auto incomplete = vehicle;
		incomplete.fields.erase(std::remove_if(incomplete.fields.begin(), incomplete.fields.end(),
			[&](const auto& field) { return field.key == key; }), incomplete.fields.end());
		errors.clear();
		Check(!Build(incomplete, base, output, errors), "each passenger pose and position field is required");
	}
	Set(vehicle, "sPassenger1CreatureSkeleton", "characters/dog/skeleton.nif");
	errors.clear();
	Check(!Build(vehicle, base, output, errors), "incomplete creature passenger rejected");
	Set(vehicle, "sPassengerCreatureIdleID", "Alpha.esp|001236");
	Set(vehicle, "fPassengerCreatureFwdOffset", "0");
	Set(vehicle, "fPassengerCreatureSideOffset", "35");
	Set(vehicle, "fPassengerCreatureZOffset", "0");
	errors.clear();
	Check(Build(vehicle, base, output, errors), "complete creature alternative accepts explicit zero axes and slot-one aliases");
	Set(vehicle, "iNumCompanions", "2");
	errors.clear();
	Check(!Build(vehicle, base, output, errors), "each enabled passenger slot requires its own definition");
	Set(vehicle, "sPassenger2IdleID", "Alpha.esp|001236");
	Set(vehicle, "fPassenger2FwdOffset", "0");
	Set(vehicle, "fPassenger2SideOffset", "35");
	Set(vehicle, "fPassenger2ZOffset", "0");
	errors.clear();
	Check(!Build(vehicle, base, output, errors), "overlapping passenger positions rejected before runtime");
	Set(vehicle, "fPassenger2FwdOffset", "-40");
	errors.clear();
	Check(Build(vehicle, base, output, errors), "distinct fully authored passenger slots accepted");

	vehicle = Fixture();
	Set(vehicle, "fMass", "nan");
	errors.clear();
	Build(vehicle, base, output, errors);
	bool located = false;
	for (const auto& error : errors) if (error.key == "fMass" && error.source == vehicle.source && error.section == "Vehicle coupe" && error.line > 0) located = true;
	Check(located, "bad value diagnostic preserves authored source line");
	std::cout << "VehicleAddonProfiles: " << checks - failures << '/' << checks << " checks passed\n";
	return failures ? 1 : 0;
}
