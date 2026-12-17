#pragma once

#include "BonnetProfiles.h"
#include "BootProfiles.h"
#include "BumperProfiles.h"
#include "GeneratedDoorProfiles.h"
#include "RearLightProfiles.h"
#include "RoadInstrumentPolicy.h"
#include "VehicleGlass.h"

namespace Drivables::VehicleAddonParts
{
	struct SteeringWheelContract {
		const char* node = nullptr;
		float lockDegrees = 0;
	};

	bool Init();
	const BonnetProfiles::Profile* FindBonnetProfile(unsigned fullForm);
	const BootProfiles::Profile* FindBootProfile(unsigned fullForm);
	const BumperProfiles::Profile* FindBumperProfile(unsigned fullForm);
	const GeneratedDoorProfiles::Profile* FindDoorProfile(unsigned fullForm);
	const RearLightProfiles::Profile* FindRearLightProfile(unsigned fullForm);
	const BonnetProfiles::Profile* FindBonnetProp(unsigned fullForm);
	const BootProfiles::Profile* FindBootProp(unsigned fullForm);
	const BumperProfiles::Part* FindBumperProp(unsigned fullForm);
	const char* PropMarker(unsigned fullForm);
	const char* DoorNode(unsigned fullForm, unsigned side);
	unsigned DoorProp(unsigned fullForm, unsigned side);
	const VehicleGlass::ShapeContract* GlassShapes(unsigned fullForm, unsigned& count);
	bool GlassUsesMeshPicking(unsigned fullForm);
	unsigned char GlassBitForShape(unsigned fullForm, const char* name);
	const char* RearLampNode(unsigned fullForm, unsigned side, unsigned layer, bool dead, bool intact = false);
	const char* RearLampParent(unsigned fullForm, unsigned side, unsigned layer);
	const unsigned* BootForms(unsigned& count);
	const unsigned* BumperForms(unsigned& count);
	const unsigned* RearLightForms(unsigned& count);
	//changes when a reload replaces the catalog and every pointer it handed out
	unsigned Generation();
	const SteeringWheelContract* SteeringWheel(unsigned fullForm);
	const RoadInstrumentPolicy::Dial* Gauges(unsigned fullForm, unsigned& count);
}
