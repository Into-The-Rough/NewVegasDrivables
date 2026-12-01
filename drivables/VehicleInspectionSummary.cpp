#include "VehicleInspectionSummary.h"

namespace Drivables::VehicleInspectionSummary {
	View Build(const VehicleServicePolicy::ServiceSnapshot& snapshot,
		const VehicleServicePolicy::RefuelQuote& refuel,
		const VehicleServicePolicy::RepairQuote& repair, bool locked)
	{
		using namespace VehicleServicePolicy;
		View view{};
		bool wrecked = snapshot.maxHealth > 0 && snapshot.missingHealth >= snapshot.maxHealth;
		bool empty = refuel.systemAvailable && refuel.currentLitres <= 0;
		view.highlightRestore = snapshot.fault[0] && (snapshot.restoration[0] || snapshot.restorationPart || snapshot.restorationRepair);
		view.highlightRepair = repair.actionable;
		view.highlightRefuel = refuel.systemAvailable && !refuel.tankFull;
		char fault[128]{};
		SetText(fault, sizeof(fault), "%.127s", snapshot.fault);
		const char* status = "Ready to drive";
		if (fault[0]) status = fault;
		else if (locked) status = "Locked";
		else if (wrecked) status = "Wrecked";
		else if (empty) {
			status = "Fuel required";
			if (refuel.coolant) status = "Coolant required";
			else if (refuel.cells) status = "Charge required";
		} else if (snapshot.conditionPercent < 0) status = "Condition unavailable";
		SetText(view.title, sizeof(view.title), "%.*s", static_cast<int>(std::strcspn(status, ".\n")), status);
		if (locked) Append(view.rows[0], sizeof(view.rows[0]), "Unlock before driving. ");
		if (snapshot.restoration[0])
			Append(view.rows[0], sizeof(view.rows[0]), "%.127s", snapshot.restoration);
		else if (view.highlightRestore)
			Append(view.rows[0], sizeof(view.rows[0]), "Repair %u required%s.",
				snapshot.restorationRepair, snapshot.restorationPart ? " with the restoration component" : "");
		else if (fault[0] && !EqualAsciiNoCase(fault, "Locked")) {
			const char* detail = std::strchr(fault, '.');
			if (detail) {
				++detail;
				while (*detail == ' ') ++detail;
				Append(view.rows[0], sizeof(view.rows[0]), "%s", detail);
			}
		}
		if (!view.rows[0][0] && !fault[0] && !locked)
			SetText(view.rows[0], sizeof(view.rows[0]), "No restoration needed.");

		if (!refuel.systemAvailable) SetText(view.rows[1], sizeof(view.rows[1]), "No fuel or charge required.");
		else {
			const char* label = "Petrol";
			if (refuel.coolant) label = "Coolant";
			else if (refuel.cells) label = "Charge";
			else if (refuel.flamer) label = "Flamer Fuel";
			SetText(view.rows[1], sizeof(view.rows[1]), "%s: %.0f%%. ", label,
				Percent(refuel.currentLitres, refuel.capacityLitres));
			if (refuel.tankFull)
				Append(view.rows[1], sizeof(view.rows[1]), "%s", FullMessage(refuel.cells, refuel.coolant, refuel.flamer));
			else if (CanRefuel(refuel))
				Append(view.rows[1], sizeof(view.rows[1]), "%s: %d %s from %s.",
					ActionName(refuel.cells, refuel.coolant), refuel.count, ItemName(refuel), SourceName(refuel));
			else Append(view.rows[1], sizeof(view.rows[1]), "%s%s", empty ? "" : "For a top-up: ",
				MissingMessage(refuel.cells, refuel.coolant, refuel.flamer));
		}

		if (snapshot.conditionPercent >= 0)
			SetText(view.rows[2], sizeof(view.rows[2]), "Body condition: %d%%. ", snapshot.conditionPercent);
		else SetText(view.rows[2], sizeof(view.rows[2]), "Body condition unavailable. ");
		char context[192]{};
		if (repair.actionable) BuildRepairContext(context, sizeof(context), repair);
		else SetText(context, sizeof(context), "No damage to repair.");
		Append(view.rows[2], sizeof(view.rows[2]), "%s%s", repair.actionable && !wrecked ? "Optional repair: " : "", context);
		return view;
	}
}
