#include "../drivables/VehicleSettingsIdentity.h"
#include <cassert>
#include <cstdio>
using namespace Drivables;
int main()
{
	using namespace VehicleSettingsIdentity;
	assert(StableID("New Vegas Drivables.esm", 0xADF) == "drivables:form-000adf");
	assert(StableID("Pack.esp", 0x1234) == StableID("PACK.ESP", 0x1234));
	assert(StableID("a-b.esp", 0x1234) != StableID("a_b.esp", 0x1234));
	Bind("Vehicle7", "drivables:form-000adf");
	Bind("Vehicle7", "drivables:form-000b03");
	std::vector<RawVehicleConfig> values(2);
	values[0].section = "Vehicle7";
	values[0].keys = {{"Vehicle7", "fMass", "800"}, {"Vehicle7", "fCamPullback", "2"}};
	values[1].section = "drivables:form-000adf";
	values[1].keys = {{values[1].section, "fMass", "900"}};
	Migrate(values);
	assert(values.size() == 1 && values[0].keys.size() == 2);
	assert(values[0].keys[0].value == "900" && values[0].keys[1].value == "2");
	assert(values[0].keys[1].section == "drivables:form-000adf");
	Migrate(values);
	assert(values.size() == 1 && values[0].keys.size() == 2);
	assert(Resolve("missing:car") == "missing:car");
	std::map<std::string, CameraTrim> trims;
	trims["Vehicle7"] = {12, 34, true, true};
	trims["drivables:form-000adf"] = {0, 0, true, false};
	MigrateCameraTrims(trims);
	assert(trims.size() == 1);
	assert(trims.begin()->second.height == 0 && trims.begin()->second.dist == 34);
	MigrateCameraTrims(trims);
	assert(trims.size() == 1 && trims.begin()->second.dist == 34);
	trims.clear();
	trims["Vehicle7"] = {12, 34, true, true};
	trims["drivables:form-000adf"] = {0, -3, false, true};
	MigrateCameraTrims(trims);
	assert(trims.begin()->second.height == 12 && trims.begin()->second.dist == -3);
	std::puts("vehicle settings identity: passed");
}
