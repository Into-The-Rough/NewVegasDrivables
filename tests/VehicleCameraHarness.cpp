#include "../camera/VehicleCameraState.h"

#include <cstdio>

static bool Check(const char* name, VehicleCamera::ExitReason reason,
	bool forcedThird, bool wasThird, bool restoreRotation, bool deferFirstPerson,
	bool restoreThirdPerson = false)
{
	VehicleCamera::RestorePolicy policy = VehicleCamera::PolicyFor(reason, forcedThird, wasThird);
	bool pass = policy.restoreRotation == restoreRotation
		&& policy.deferFirstPerson == deferFirstPerson
		&& policy.restoreThirdPerson == restoreThirdPerson;
	std::printf("%-28s rotation %d pov %d %s\n", name,
		policy.restoreRotation ? 1 : 0, policy.deferFirstPerson ? 1 : 0,
		pass ? "PASS" : "FAIL");
	return pass;
}

int main()
{
	bool pass = true;
	bool stopOwnership = !VehicleCamera::CancelTransitionOnStop(false, 0)
		&& !VehicleCamera::CancelTransitionOnStop(false, 1)
		&& !VehicleCamera::CancelTransitionOnStop(false, 2)
		&& !VehicleCamera::CancelTransitionOnStop(false, 7)
		&& !VehicleCamera::CancelTransitionOnStop(true, 2)
		&& VehicleCamera::CancelTransitionOnStop(true, 0)
		&& VehicleCamera::CancelTransitionOnStop(true, 1)
		&& VehicleCamera::CancelTransitionOnStop(true, 7);
	std::printf("%-28s %s\n", "only player stop owns camera", stopOwnership ? "PASS" : "FAIL");
	pass &= stopOwnership;
	pass &= Check("normal forced from first", VehicleCamera::kNormalExit,
		true, false, true, true);
	pass &= Check("normal forced from third", VehicleCamera::kNormalExit,
		true, true, true, false, true);
	pass &= Check("normal preserved pov", VehicleCamera::kNormalExit,
		false, false, true, false);
	pass &= Check("load/reset discard", VehicleCamera::kWorldReset,
		true, false, false, false);
	pass &= Check("death discard", VehicleCamera::kDeath,
		true, false, false, false);
	bool successfulMount = !VehicleCamera::RevealPlayerAfterTransition(1, false, true);
	bool failedMount = VehicleCamera::RevealPlayerAfterTransition(1, false, false);
	bool cinematicDismount = VehicleCamera::RevealPlayerAfterTransition(2, true, false);
	bool immediateDismount = !VehicleCamera::RevealPlayerAfterTransition(2, false, false);
	std::printf("%-28s %s\n", "successful mount stays hidden",
		successfulMount ? "PASS" : "FAIL");
	std::printf("%-28s %s\n", "failed mount reveals",
		failedMount ? "PASS" : "FAIL");
	std::printf("%-28s %s\n", "cinematic exit defers reveal",
		cinematicDismount ? "PASS" : "FAIL");
	std::printf("%-28s %s\n", "immediate exit already shown",
		immediateDismount ? "PASS" : "FAIL");
	pass &= successfulMount && failedMount && cinematicDismount && immediateDismount;
	VehicleCamera::PlayerNodeVisibility hidden = VehicleCamera::PlayerVisibilityFor(true, false);
	VehicleCamera::PlayerNodeVisibility first = VehicleCamera::PlayerVisibilityFor(false, false);
	VehicleCamera::PlayerNodeVisibility third = VehicleCamera::PlayerVisibilityFor(false, true);
	bool hiddenNodes = hidden.worldHidden && hidden.firstPersonHidden;
	bool firstPersonNodes = first.worldHidden && !first.firstPersonHidden;
	bool thirdPersonNodes = !third.worldHidden && third.firstPersonHidden;
	std::printf("%-28s %s\n", "transition hides both roots",
		hiddenNodes ? "PASS" : "FAIL");
	std::printf("%-28s %s\n", "first person hides body",
		firstPersonNodes ? "PASS" : "FAIL");
	std::printf("%-28s %s\n", "third person hides 1st root",
		thirdPersonNodes ? "PASS" : "FAIL");
	pass &= hiddenNodes && firstPersonNodes && thirdPersonNodes;
	return pass ? 0 : 1;
}
