#pragma once

#include "VehicleServicePolicy.h"

namespace Drivables::VehicleInspectionSummary {
	struct View {
		char title[32];
		char rows[3][192];
		bool highlightRestore, highlightRepair, highlightRefuel;
	};

	View Build(const VehicleServicePolicy::ServiceSnapshot& snapshot,
		const VehicleServicePolicy::RefuelQuote& refuel,
		const VehicleServicePolicy::RepairQuote& repair, bool locked);
}
