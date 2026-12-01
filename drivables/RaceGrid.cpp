#ifndef RACE_GRID_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "nvse/GameSound.h"
#include "internal/xinput.h"
#include "nvse/PluginAPI.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "dynamics/CarTransitionProfile.h"
#include "audio/FnvAudioBackend.h"
#include "audio/FnvImpactBackend.h"
#include "audio/BicycleAudioState.h"
#include "dynamics/RaceCycle.h"
#include "dynamics/RaceMount.h"
#include "dynamics/RaceFence.h"
#include "dynamics/CarRaceNavigation.h"
#include "drivables/RecoveryPolicy.h"
#include "drivables/RaceTravel.h"
#include "camera/VehicleCameraState.h"
#include "drivables/ConfigKeys.h"
#include "drivables/CoreState.h"
#include "OneBody.h"
#include "RideApi.h"
#include "VehicleRecovery.h"
#include "ReferenceMoveApi.h"
#include "Log.h"
#include "camera/DrivingCameraMotion.h"
#endif
#include "RaceGrid.h"

namespace Drivables::RaceGrid
{
	bool PlacePlayer(unsigned vehicle, const NiVector3& position, float heading)
	{
		if (!vehicle || GetPlayerVehicle()!=vehicle || !s_playerSession.driveActive
			|| s_playerSession.transition.phase) return false;
		BankScope scope(&s_playerSession);
		TESObjectREFR* ref=ResolveVehicleRef();
		PlayerCharacter* player=PlayerCharacter::GetSingleton();
		if (!ref || !player) return false;
		//a move may reload 3d; retries must wait for it rather than queue another move
		if (std::fabs(ref->position.x-position.x)+std::fabs(ref->position.y-position.y)
			+std::fabs(ref->position.z-position.z)>.1f)
			MoveToRef(ref,player,position.x-player->position.x,position.y-player->position.y,position.z-player->position.z);
		ref=ResolveVehicleRef();
		if (!ref || GetPlayerVehicle()!=vehicle || !s_playerSession.driveActive
			|| !OneBody::Relocate(ref,position,heading)) return false;
		ref=ResolveVehicleRef();
		if (!ref || GetPlayerVehicle()!=vehicle || !s_playerSession.driveActive) return false;
		s_heading=s_fAlpha=heading;
		ResetDriveCommonState(ref);
		ResetDriveVelocity();
		SeedDriveTracking(position);
		s_cur->planarMotion.prevSpeedCmd=0;
		s_prevVehZ=s_fBodyZ=position.z;
		DrivingCameraMotion::SetTrajectory(heading,false);
		DrivingCameraMotion::ResetDirector();
		DrivingCameraMotion::ResetInitialization();
		Log("race: player grid placement %08X at %.1f/%.1f/%.1f heading %.3f",vehicle,position.x,position.y,position.z,heading);
		return true;
	}
}
