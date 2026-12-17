#include "../drivables/VehicleAddonParts.h"
#include "../drivables/VehicleAddonRegistry.h"
#include "../drivables/VehicleProfiles.h"
#include <cassert>
#include <cstring>
#include <iostream>

using namespace Drivables;

static VehicleFeatures::Definitions definitions;
static std::vector<VehicleProfiles::Entry> profiles;
void Log(const char*, ...) {}
namespace Drivables
{
	UInt32 BuiltinVehicleLow(UInt32 form) { return (form >> 24) == 1 ? form & 0xFFFFFF : 0; }
	UInt32 SharedVehicleForm(UInt32 form) { return form ? 0x01000000 | form : 0; }
}
namespace Drivables::VehicleAddons { const VehicleFeatures::Definitions& Features() { return definitions; } }
namespace Drivables::VehicleProfiles { const std::vector<Entry>& Entries() { return profiles; } }

int main()
{
	using namespace VehicleAddonParts;
	for (unsigned plugin = 2; plugin < 42; ++plugin) {
		const unsigned form = (plugin << 24) | 0xB03;
		const std::string name = "pack" + std::to_string(plugin);
		const std::string parts = name + ":body";
		VehicleProfiles::Entry profile{};
		profile.formID = form;
		profile.authored.qualifiedForms = true;
		profile.authored.liveryCount = 1;
		profile.authored.liveryLows[0] = form + 20;
		std::strcpy(profile.authored.partsProfile, parts.c_str());
		profiles.push_back(profile);
		VehicleFeatures::Bonnet bonnet;
		bonnet.parts = parts; bonnet.prop.id = form + 1;
		bonnet.node = name + "Bonnet"; bonnet.marker = name + "BonnetDebris";
		bonnet.centerOffset = { 1, 2, 3 }; bonnet.liftScale = static_cast<float>(plugin);
		definitions.bonnets.push_back(bonnet);
		VehicleFeatures::Boot boot;
		boot.parts = parts; boot.prop.id = form + 2; boot.node = name + "Boot"; boot.marker = name + "BootDebris";
		boot.centerOffset = { 4, 5, 6 }; boot.fullDamageHalfWidth = 20; boot.contactFront = -10;
		definitions.boots.push_back(boot);
		for (unsigned side = 0; side < 2; ++side) {
			VehicleFeatures::Bumper bumper;
			bumper.parts = parts; bumper.slot = side; bumper.prop.id = form + 3 + side;
			bumper.node = name + "Bumper" + std::to_string(side); bumper.marker = bumper.node + "Debris";
			bumper.health = 50; bumper.bounds.minimum = { -20, -20, -20 }; bumper.bounds.maximum = { 20, 20, 20 };
			definitions.bumpers.push_back(bumper);
			VehicleFeatures::Door door;
			door.parts = parts; door.side = side; door.prop.id = form + 5 + side;
			door.node = name + "Door" + std::to_string(side); door.marker = door.node + "Debris";
			door.bounds.minimum = { -10, -10, -10 }; door.bounds.maximum = { 10, 10, 10 };
			definitions.doors.push_back(door);
			VehicleFeatures::RearLamp lamp;
			lamp.parts = parts; lamp.slot = side; lamp.glows[0] = name + "Glow"; lamp.dead[0] = name + "Dead";
			lamp.parents[0] = name + "Brake"; lamp.parents[1] = name + "Reverse";
			lamp.bounds.minimum = { -5, -5, -5 }; lamp.bounds.maximum = { 5, 5, 5 };
			definitions.rearLamps.push_back(lamp);
		}
		VehicleFeatures::Glass glass;
		glass.parts = parts; glass.shape = name + "Glass"; glass.group = VehicleGlass::kSecondary;
		glass.meshPicking = true;
		definitions.glass.push_back(glass);
		VehicleFeatures::SteeringWheel wheel;
		wheel.parts = parts;
		wheel.node = name + "Wheel";
		wheel.lockDegrees = static_cast<float>(plugin * 10);
		definitions.steeringWheels.push_back(wheel);
		VehicleFeatures::Gauge speed;
		speed.parts = parts;
		speed.node = name + "Speed";
		speed.reading = RoadInstrumentPolicy::kSpeed;
		speed.maximum = 200;
		speed.units = DashboardPolicy::kKmh;
		definitions.gauges.push_back(speed);
		VehicleFeatures::Gauge fuel;
		fuel.parts = parts;
		fuel.node = name + "Fuel";
		fuel.reading = RoadInstrumentPolicy::kFuel;
		fuel.maximum = 1;
		fuel.slide = true;
		fuel.start = -2;
		fuel.sweep = 4;
		definitions.gauges.push_back(fuel);
	}
	assert(Init());
	assert(FindBonnetProfile(0x01000B03) == BonnetProfiles::Find(0xB03));
	assert(FindBootProfile(0x01000B03) == BootProfiles::Find(0xB03));
	assert(BuiltinVehicleLow(0x0124BA75) == 0x24BA75);
	assert(FindBonnetProfile(0x0124BA75) == FindBonnetProfile(0x01000B03));
	assert(FindBootProfile(0x0124BA75) == FindBootProfile(0x01000B03));
	assert(FindBumperProfile(0x0124BA75) == FindBumperProfile(0x01000B03));
	assert(FindDoorProfile(0x0124BA75) == FindDoorProfile(0x01000B03));
	assert(FindRearLightProfile(0x0124BA75) == FindRearLightProfile(0x01000B03));
	assert(GlassUsesMeshPicking(0x0124BA75) == GlassUsesMeshPicking(0x01000B03));
	assert(!FindBootProfile(0x4224BA75) && !FindDoorProfile(0x4224BA75));
	assert(!FindBonnetProfile(0x42000B03) && !FindBootProfile(0x42000B03));
	assert(!FindBumperProfile(0x42000B03) && !FindDoorProfile(0x42000B03));
	assert(!FindRearLightProfile(0x42000B03));
	unsigned count = 0;
	assert(!GlassShapes(0x42000B03, count) && !count);
	assert(!SteeringWheel(0x01000B03) && !SteeringWheel(0x42000B03));
	count = 9;
	assert(!Gauges(0x01000B03, count) && !count);
	count = 9;
	assert(!Gauges(0x42000B03, count) && !count);
	for (unsigned plugin = 2; plugin < 42; ++plugin) {
		const unsigned form = (plugin << 24) | 0xB03;
		const std::string name = "pack" + std::to_string(plugin);
		const auto* bonnet = FindBonnetProfile(form);
		assert(bonnet && bonnet->profileLow == form && bonnet->propLow == form + 1);
		assert(bonnet->liftScale == static_cast<float>(plugin) && bonnet->centerOffset[2] == 3);
		assert(name + "Bonnet" == bonnet->node);
		assert(FindBonnetProp(form + 1) == bonnet);
		assert(FindBonnetProfile(form + 20) == bonnet && FindBootProfile(form + 20) == FindBootProfile(form));
		assert(FindBumperProfile(form + 20) == FindBumperProfile(form));
		assert(FindDoorProfile(form + 20) == FindDoorProfile(form) && FindRearLightProfile(form + 20) == FindRearLightProfile(form));
		assert(FindBootProfile(form)->propLow == form + 2 && FindBootProp(form + 2)->offset[1] == 5);
		assert(FindBumperProfile(form)->count == 2 && FindBumperProp(form + 4)->health == 50);
		assert(FindDoorProfile(form)->presentMask == 3 && DoorProp(form, 1) == form + 6);
		assert(name + "Door1" == DoorNode(form, 1));
		assert(name + "Door1Debris" == PropMarker(form + 6));
		assert(FindRearLightProfile(form)->count == 2 && name + "Glow" == RearLampNode(form, 0, 0, false));
		assert(!RearLampNode(form, 0, 1, false));
		assert(name + "Brake" == RearLampParent(form, 0, 0));
		assert(name + "Reverse" == RearLampParent(form + 20, 1, 1));
		const auto* glass = GlassShapes(form, count);
		assert(count == 1 && name + "Glass" == glass[0].name && glass[0].bit == VehicleGlass::kSecondary);
		assert(GlassUsesMeshPicking(form));
		const auto* wheel = SteeringWheel(form);
		assert(wheel && SteeringWheel(form + 20) == wheel && name + "Wheel" == wheel->node);
		assert(wheel->lockDegrees == static_cast<float>(plugin * 10));
		const auto* gauges = Gauges(form, count);
		assert(count == 2 && gauges[0].reading == RoadInstrumentPolicy::kSpeed && name + "Speed" == gauges[0].node);
		assert(gauges[0].units == DashboardPolicy::kKmh && gauges[0].maximum == 200 && !gauges[0].slide);
		assert(gauges[0].start == -135 && gauges[0].sweep == 270 && !gauges[0].markCount);
		assert(gauges[1].slide && gauges[1].reading == RoadInstrumentPolicy::kFuel && gauges[1].start == -2 && gauges[1].sweep == 4);
		unsigned liveryCount = 0;
		assert(Gauges(form + 20, liveryCount) == gauges && liveryCount == 2);
	}
	const auto* held = FindBonnetProfile(0x02000B03);
	definitions = {};
	profiles = {};
	const auto* heldWheel = SteeringWheel(0x02000B03);
	assert(Init() && FindBonnetProfile(0x02000B03) == held && std::strcmp(held->node, "pack2Bonnet") == 0);
	assert(SteeringWheel(0x02000B03) == heldWheel && std::strcmp(heldWheel->node, "pack2Wheel") == 0);
	const auto* boots = BootForms(count);
	assert(boots && count == 80 + sizeof(BootProfiles::kProfiles) / sizeof(BootProfiles::kProfiles[0]));
	assert(!DoorNode(0x02000B03, 2) && !RearLampNode(0x02000B03, 2, 0, false));
	std::cout << "VehicleAddonParts: 40 independent part profiles, steering wheels, gauges, namespace isolation and immutable ownership passed\n";
}
