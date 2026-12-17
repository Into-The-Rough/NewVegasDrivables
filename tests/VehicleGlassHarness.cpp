#include "../drivables/VehicleGlass.h"

#include <cstdio>

using namespace Drivables::VehicleGlass;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

int main()
{
	Check(kShapeCount == sizeof(kShapes) / sizeof(kShapes[0]) && kPanelCapacity >= 6,
		"glass lookup remains fixed and bounded");
	Check(BitForShape("Type73606Glass") == kPrimary,
		"type 736 windshield uses the primary bit");
	Check(BitForShape("HighwaymanGlass") == kPrimary,
		"legacy highwayman glass uses the primary bit");
	Check(BitForShape("HighwaymanGlassFront") == kPrimary,
		"highwayman windshield uses the primary bit");
	Check(BitForShape("HighwaymanGlassLeft") == kSecondary,
		"highwayman left window uses the secondary bit");
	Check(BitForShape("HighwaymanGlassRight") == kBody,
		"highwayman right window uses the body bit");
	Check(BitForShape("HighwaymanGlassRear") == kRear
			&& BitForShape("HighwaymanGlassRearLeft") == kRearLeft
			&& BitForShape("HighwaymanGlassRearRight") == kRearRight,
		"highwayman rear and fixed side glass use the rear bits");
	Check(BitForShape("HotrodGlass") == kPrimary,
		"hotrod windshield uses the primary bit");
	Check(BitForShape("CorvegaBodyGlass_DoorFL") == kPrimary,
		"corvega left door uses the primary bit");
	Check(BitForShape("CorvegaBodyGlass_DoorFR") == kSecondary,
		"corvega right door uses the secondary bit");
	Check(BitForShape("CorvegaBodyGlass_Body") == kBody,
		"corvega fixed glass uses the body bit");
	Check(BitForShape("OldRustyGlass") == kPrimary,
		"old rusty windshield uses the primary bit");
	Check(BitForShape("DeathCarGlass") == kPrimary,
		"death car windshield uses the primary bit");
	Check(BitForShape("PatrolCarGlass") == kPrimary,
		"patrol windshield uses the primary bit");
	Check(BitForShape("FlatbedGlass") == kPrimary,
		"flatbed windscreen uses the primary bit");
	Check(BitForShape("DeSotoGlass_Front") == kPrimary
		&& BitForShape("DeSotoGlass_DoorFL") == kSecondary
		&& BitForShape("DeSotoGlass_DoorFR") == kBody
		&& BitForShape("DeSotoGlass_Rear") == kRear
		&& BitForShape("DeSotoGlass_RearLeft") == kRearLeft
		&& BitForShape("DeSotoGlass_RearRight") == kRearRight,
		"desoto panes have six independent damage bits");
	Check(UsesMeshPicking(0x2D000C8C) && UsesMeshPicking(0x2D000C8A),
		"both imported cars use triangle picking");
	Check(BitForShape("InterceptorGlassFront") == kPrimary
		&& BitForShape("InterceptorGlassDoorFL") == kSecondary
		&& BitForShape("InterceptorGlassDoorFR") == kBody
		&& BitForShape("InterceptorGlassQuarterL") == kRearLeft
		&& BitForShape("InterceptorGlassQuarterR") == kRearRight
		&& BitForShape("InterceptorLights") == kNone, "interceptor windscreen shatters without hiding lamps");
	Check(BitForShape("PatrolCarBadge") == kNone,
		"patrol badge is not eligible glass");
	Check(BitForShape("70_dashboard_glass") == kNone,
		"motorcycle instrument lens is not eligible glass");
	Check(BitForShape("CorvegaBodyGlass") == kNone,
		"partial names do not enter the glass contract");
	return failures ? 1 : 0;
}
