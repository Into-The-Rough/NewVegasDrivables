#include "../drivables/VehicleAddonParts.h"
#include "../drivables/VehicleAddonRegistry.h"
#include "../drivables/VehicleProfiles.h"

void Log(const char*, ...) {}

namespace Drivables
{
	UInt32 BuiltinVehicleLow(UInt32 form) { return (form >> 24) <= 1 ? form & 0xFFFFFF : 0; }
	UInt32 SharedVehicleForm(UInt32 form) { return form; }
}
namespace Drivables::VehicleAddons
{
	const VehicleFeatures::Definitions& Features() { static const VehicleFeatures::Definitions value; return value; }
}
namespace Drivables::VehicleProfiles
{
	const std::vector<Entry>& Entries() { static const std::vector<Entry> value; return value; }
}

static const bool initialized = Drivables::VehicleAddonParts::Init();
