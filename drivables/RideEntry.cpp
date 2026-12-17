#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameUI.h"
#include "RideTransitionInternal.h"
#include "RideTransitionAccess.h"
#include "CameraTransitionApi.h"
#include "DriverTransitionApi.h"
#include "ActorPlacementApi.h"
#include "ActorVelocity.h"
#include "VehicleProfiles.h"
#include "VehicleAddonRig.h"
#include "VehicleRefApi.h"
#include "VehicleRecovery.h"
#include "VehicleServiceAccess.h"
#include "SceneApi.h"
#include "HudApi.h"
#include "OneBody.h"
#include "HorseMount.h"
#include "HorseWalkingCollision.h"
#include "ExitClearance.h"
#include "drivables/HorseBoarding.h"
#include "HorseTethers.h"
#include "HorseExitLeanTrace.h"
#include "drivables/HorseJogLanding.h"
#include "HorseCareAccess.h"
#include "WildHorses.h"
#include "Boarding.h"
#include "CompanionPassenger.h"
#include "RideContinuation.h"
#include "Log.h"
#include "dynamics/CarTransitionProfile.h"
#include "CarAnim.h"
#include "CycleBoarding.h"
#include "drivables/DoorAnimation.h"
#include <cmath>
#include "VehicleAccess.h"
#include "VehiclePersistence.h"
#include "MountAnimation.h"
#include "LivingMount.h"
#include "ConfigMenu.h"
#include "EngineUI.h"
#include "Racing.h"
#include "RiderFitness.h"
#include "AiRideEnd.h"
#include "RideClaims.h"
#include "RideControls.h"
#include "RiderBrain.h"
#include "nvse/GameOSDepend.h"
#include "internal/xinput.h"
#include "HorsePetting.h"

namespace Drivables {
	bool ProbeRay(float x0, float y0, float z0, float x1, float y1, float z1,
		UInt32 filterInfo, float* outFrac, UInt32* outActorRefID = nullptr,
		TESObjectREFR** outOwner = nullptr, int* outMaterial = nullptr,
		UInt8** outHkBody = nullptr, NiVector3* outNormal = nullptr,
		bool skipDriveBody = true, bool* outComplete = nullptr, UInt32* outLandTextureID = nullptr);
}

namespace Drivables::RideTransition
{
	namespace Access = RideTransitionAccess;
	static bool approachRight = false;
	static bool approachWalk = false;
	static bool approachHorseInput = false;
	static bool approachHorseAlign = false;
	static bool approachHorseStopped = false;
	static NiVector3 approachHorseStart;
	static bool approachInPlace = false;
	static float approachLastDistance = -1;
	static float approachStall = 0;
	static NiVector3 approachFeet;
	static NiVector3 approachRotation;
	static float approachYaw = 0;
	static UInt32 approachFlags = 0;
	static NiVector3 standingExit;
	static float standingExitYaw = 0;
	static bool standingExitValid = false;
	static UInt32 exitCameraHorse = 0;
	static NiVector3 exitCameraLanding;
	static float exitCameraPhase = 0;
	constexpr float kMountApproachArrive = 6.0f;
	constexpr float kMountApproachStandStill = 64.f;
	constexpr float kMountApproachOutside = 20.f;
	constexpr float kMountApproachStirrupReach = 12.0f;
	constexpr float kMountApproachStallSeconds = 0.45f;
	constexpr float kMountApproachWalkSeconds = 2.5f;
	constexpr float kMountApproachTimeout = 3.5f;
	constexpr float kCarTransitionApproachArrive = 12.0f;
	constexpr float kCarTransitionApproachFallback = 42.0f;
	constexpr float kBicycleApproachArrive = 20.0f;

	struct RightRequest {
		UInt32 refID = 0;
		bool atDoor = false;
		bool waiting = false;
		bool righted = false;
		UInt8 sceneFrames = 0;
	};
	static RightRequest rightRequest;
	struct IdleRequest {
		UInt32 refID = 0;
		UInt32 baseID = 0;
		UInt32 cellID = 0;
		bool atDoor = false;
		bool prepared = false;
		bool settled = false;
	};
	static IdleRequest idleRequest;

	static bool PlayerIdleBusy(PlayerCharacter* pc)
	{
		AnimData* anim = pc ? pc->GetAnimData() : nullptr;
		//0x5a0f3d uses this predicate for isidleplaying, jip_core is not linked here
		return anim && !ThisCall<bool>(0x4985F0, anim);
	}

	static void PollIdleRequest(State& state)
	{
		if (!idleRequest.refID) return;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		TESObjectREFR* vehicle = ResolveVehicleRef(idleRequest.refID);
		if (!pc || !pc->parentCell || pc->parentCell->refID != idleRequest.cellID
			|| pc->GetDead() || pc->GetHasKnockedState() || state.phase || Access::ReadRide().driving
			|| !vehicle || vehicle->IsDeleted() || vehicle->GetDisabled() || !vehicle->baseForm
			|| vehicle->baseForm->refID != idleRequest.baseID || !vehicle->parentCell
			|| AnySessionDriving(idleRequest.refID)) {
			Log("mount: interaction request %08X cancelled", idleRequest.refID);
			idleRequest = IdleRequest();
			return;
		}
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		if (!ui || ui->currentMode != 1 || ui->pipBoyMode || ConsoleIsOpen() || ConfigMenu::IsOpen()) {
			idleRequest.settled = false;
			return;
		}
		if (PlayerIdleBusy(pc)) {
			idleRequest.settled = false;
			return;
		}
		//leave one full main-loop tick for the completed interaction's cleanup
		if (!idleRequest.settled) {
			idleRequest.settled = true;
			return;
		}
		IdleRequest request = idleRequest;
		idleRequest = IdleRequest();
		Log("mount: interaction complete for %08X", request.refID);
		Begin(state, vehicle, request.atDoor, request.prepared);
	}

	void InjectApproachInput(OSInputGlobals* input)
	{
		if (!input || (!approachWalk && !approachHorseInput)) return;
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		if (!ui || ui->currentMode != 1 || ui->pipBoyMode || ConsoleIsOpen() || ConfigMenu::IsOpen()) return;
		for (auto control : {eCtrlID_Forward, eCtrlID_Backward, eCtrlID_Left, eCtrlID_Right, eCtrlID_Run})
			SuppressMappedControl(input, control);
		if (*(UInt8*)0x11F35C8) {
			auto* current = (XINPUT_GAMEPAD_EX*)0x11F35A8;
			auto* previous = (XINPUT_GAMEPAD_EX*)0x11F35B8;
			current->sThumbLX = previous->sThumbLX = 0;
			current->sThumbLY = previous->sThumbLY = approachWalk ? 16384 : 0;
			return;
		}
		if (!approachWalk) return;
		auto hold = [input](ControlCode control) {
			unsigned key = input->keyBinds[control], mouse = input->mouseBinds[control];
			if (key != 0xFF) input->currKeyStates[key] = input->lastKeyStates[key] = 0x80;
			else if (mouse < 8) {
				if (mouse < 2 && input->ltrtButtonState) mouse = 1 - mouse;
				input->currButtonStates[mouse] = input->lastButtonStates[mouse] = 0x80;
			}
		};
		hold(eCtrlID_Forward);
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (pc && pc->alwaysRun) hold(eCtrlID_Run);
	}

	static bool CarProfile(TESObjectREFR* veh, CarTransitionProfile::Profile& profile)
	{
		if (!veh || !veh->baseForm) return false;
		UInt32 profileID = OneBody::ProfileFormForRef(veh);
		if (!profileID) profileID = veh->baseForm->refID;
		Config* config = ProfileForVehicle(veh);
		return config && CarAnim::GetTransitionProfile(profileID, *config, profile);
	}

	bool IsCar(TESObjectREFR* veh)
	{
		CarTransitionProfile::Profile profile{};
		return CarProfile(veh, profile);
	}

	bool StandingPoint(TESObjectREFR* vehicle,
		NiVector3& feet, float& yaw)
	{
		if (CycleBoarding::StandingPoint(vehicle, feet, yaw)) return true;
		CarTransitionProfile::Profile profile{};
		if (!CarProfile(vehicle, profile)) return false;
		NiVector3 seat;
		if (!ResolveDriverBodySeat(vehicle, seat)) return false;
		//the fitted clip's planted feet are fixed relative to the calibrated seat
		float forward = seat.x + profile.standingForward;
		float side = seat.y + profile.standingSide;
		yaw = OneBody::IsHull(vehicle->refID)
			? vehicle->rotation.z + 1.57079633f : vehicle->rotation.z;
		feet = vehicle->position;
		feet.x += sinf(yaw) * forward - cosf(yaw) * side;
		feet.y += cosf(yaw) * forward + sinf(yaw) * side;
		feet.z += profile.standingHeight;
		return true;
	}

	static NiVector3 HorseApproachPoint(NiVector3 feet, float inwardYaw)
	{
		feet.x -= sinf(inwardYaw) * kMountApproachOutside;
		feet.y -= cosf(inwardYaw) * kMountApproachOutside;
		return feet;
	}

	void Begin(State& state, TESObjectREFR* veh, bool atDoor, bool prepared)
	{
		if (!veh || state.phase || WildHorses::Untamed(veh->refID)) return;
		PlayerCharacter* racePlayer=PlayerCharacter::GetSingleton();
		if (!Racing::MayUse(veh->refID,racePlayer?racePlayer->refID:0)) {
			CornerMessage("Race cars are assigned. No stealing or swapping."); return;
		}
		if (!IsLivingMountActor(veh))
			if (const char* refusal = VehicleAccess::MountRefusal(veh->refID)) { CornerMessage(refusal); return; }
		if (IsVehicleLocked(veh->refID)) { CornerMessage("It is locked."); return; }
		Config* mountConfig = ProfileForVehicle(veh);
		if (mountConfig && !VehicleAddonRig::CanMount(veh, *mountConfig)) {
			CornerMessage("This vehicle cannot be driven.");
			return;
		}
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (mountConfig && !InteractionKeyPresent(veh, *mountConfig, pc, true)) {
			CornerMessage("You need the vehicle key.");
			return;
		}
		if (mountConfig && pc)
			if (const char* refusal = RiderFitness::EntryRefusal(pc, veh, *mountConfig)) {
				CornerMessage(refusal);
				return;
			}
		if (mountConfig && MountWaterBlocked(veh, *mountConfig, pc)) {
			CornerMessage(IsPedalBike(*mountConfig)
				? "You cannot ride while submerged." : "The engine is flooded.");
			return;
		}
		if (Access::DeferAiHandover(veh, mountConfig)) return;
		if (IsLivingMountActor(veh) && LivingMountHostile((Actor*)veh)) {
			CornerMessage("It shies away.");
			return;
		}
		if (pc && pc->parentCell && veh->baseForm && (idleRequest.refID || PlayerIdleBusy(pc))) {
			if (idleRequest.refID != veh->refID) {
				idleRequest = {veh->refID, veh->baseForm->refID, pc->parentCell->refID, atDoor, prepared};
				Log("mount: waiting for player interaction before %08X", veh->refID);
			}
			rightRequest = RightRequest();
			return;
		}
		if (!prepared && mountConfig && RightsOnEntry(*mountConfig) && OneBody::IsHull(veh->refID)) {
			rightRequest = { veh->refID, atDoor, false };
			return;
		}
		rightRequest = RightRequest();
		if (pc && pc->IsSneaking()) {
			pc->ToggleSneak(false);
			Log("mount: player stood from sneak, still sneaking %u", pc->IsSneaking() ? 1u : 0u);
		}
		if (atDoor) {
			NiVector3 feet; float yaw=0;
			if (!pc) return;
			//a mount has no door, the race stages the rider at its left mount point
			bool staged=StandingPoint(veh,feet,yaw)
				|| (mountConfig && mountConfig->livingMount && veh->IsActor()
					&& HorseMount::MountGroundPoint(veh,*mountConfig,false,feet,yaw));
			if (!staged) {
				if (!mountConfig || !mountConfig->oneBody || !mountConfig->havokDrive) return;
				yaw = veh->rotation.z + 1.57079633f;
				float side = mountConfig->exitSideOffset;
				feet = veh->position;
				feet.x -= cosf(yaw) * side;
				feet.y += sinf(yaw) * side;
			}
			if (!std::isfinite(feet.x) || !std::isfinite(feet.y) || !std::isfinite(feet.z)) return;
			float dx=feet.x-pc->position.x, dy=feet.y-pc->position.y;
			ClearWalkerVelocity(pc);
			TeleportActor(pc,feet);
			SetAngleZ(pc,pc->rotation.x,0,yaw);
			Log("race: player staged at driver door %08X, moved %.0f units to %.1f/%.1f/%.1f",
				veh->refID,std::sqrt(dx*dx+dy*dy),feet.x,feet.y,feet.z);
		}
		if (mountConfig) RiderFitness::AnnounceMount(pc, veh, *mountConfig);
		RideClaims::DropHandovers(veh->refID);
		RiderBrain::ForgetVehicle(veh->refID);
		HorseBoarding::Reset();
		HorseJogLanding::Reset();
		state.phase = 1;
		state.timer = 0;
		state.acted = false;
		state.vehicleID = veh->refID;
		float heading = OneBody::IsHull(veh->refID)
			? veh->rotation.z + 1.57079633f : veh->rotation.z;
		if (pc) {
			float dx = pc->position.x - veh->position.x;
			float dy = pc->position.y - veh->position.y;
			state.doorMask = (UInt8)DoorAnimation::NearestDoor(dx, dy, heading);
		}
		else state.doorMask = DriverDoor(veh);
		UInt8 driverDoor = DriverDoor(veh);
		bool thirdPerson = pc && pc->IsThirdPerson();
		//latch before approach or companion boarding changes the position/door mask
		state.exitingCar = false;
		state.enteringCar = thirdPerson && (CycleBoarding::Available(veh) || (IsCar(veh) && state.doorMask == driverDoor && DriverClipAvailable(veh)));
		if (pc && IsCar(veh))
			Log("car transition entry %08X: %s side, %s (doors %u)", veh->refID,
				state.doorMask == driverDoor ? "driver" : "passenger",
				state.enteringCar ? "animated approach" : "quick seat, get-in skipped",
				PresentDoors(veh, DoorDamage::kBoth));
		Access::SetRevealFrames(0);
		if (pc && IsCar(veh)) {
			auto continuation = RideContinuation::Capture(pc);
			UInt32 mountID = veh->refID;
			UInt8 mountType = veh->typeID;
			UInt32 mountBaseID = veh->baseForm ? veh->baseForm->refID : 0;
			HolsterCarDriverWeapon(pc);
			if (!RideContinuation::Current(continuation) || LookupForm(mountID) != veh
				|| veh->refID != mountID || veh->typeID != mountType
				|| (veh->baseForm ? veh->baseForm->refID : 0) != mountBaseID) return;
			mountConfig = ProfileForVehicle(veh);
			Log("car transition entry skips weapon holster animation");
			ArmCameraTrace(kCameraTraceMount, true);
			TraceCameraHandoff("mount-request");
		}
		approachInPlace = false;
		NiVector3 standFeet, otherFeet;
		float standYaw = 0, otherYaw = 0;
		if (pc && mountConfig && mountConfig->livingMount && veh->IsActor()
			&& HorseMount::MountGroundPoint(veh, *mountConfig, false, standFeet, standYaw)
			&& HorseMount::MountGroundPoint(veh, *mountConfig, true, otherFeet, otherYaw)) {
			//the nearer side's take, so the horse is climbed from wherever the player
			//walked up to it, the ini can force the right take
			float dx = standFeet.x - pc->position.x;
			float dy = standFeet.y - pc->position.y;
			float ox = otherFeet.x - pc->position.x;
			float oy = otherFeet.y - pc->position.y;
			bool right = AiRideEnd::PlayerMountsRight(Access::DefaultConfig().mountFromRight != 0,
				dx * dx + dy * dy, ox * ox + oy * oy);
			if (right) { standFeet = otherFeet; standYaw = otherYaw; dx = ox; dy = oy; }
			approachRight = right;
			//a drawn weapon is holstered on the way, a holster mid ride hides the seated
			//body until it ends
			if (!atDoor && mountConfig->mountRiderAnim) {
				auto* horse = static_cast<Actor*>(veh);
				auto continuation = RideContinuation::Capture(horse);
				bool boarding = HorseBoarding::Shoulder(pc, horse, right, standFeet,
					horse->rotation.z + mountConfig->mountRiderYaw * .0174532925f);
				if (!RideContinuation::Current(continuation)) return;
				if (boarding) {
					StopLivingMountMovement(horse);
					return;
				}
			}
			bool drawn = pc->baseProcess && (pc->baseProcess->IsWeaponOut() || pc->baseProcess->GetWantsWeaponOut());
			if (drawn) {
				pc->SetWantsWeaponOut(false);
				Log("mount approach holsters first");
			}
			//first person has no walk up, a drawn weapon is put away where he stands
			if (!thirdPerson) {
				StopLivingMountMovement((Actor*)veh);
				approachInPlace = drawn;
				if (drawn) state.phase = 5;
				else Access::CullPlayer(pc, true);
				Log("mount approach skipped in first person%s", drawn ? ", waiting for the holster" : "");
				return;
			}
			state.phase = 5;
			approachFeet = HorseApproachPoint(standFeet, standYaw);
			dx = approachFeet.x - pc->position.x;
			dy = approachFeet.y - pc->position.y;
			approachYaw = standYaw;
			approachFlags = pc->pcControlFlags;
			approachHorseAlign = false;
			approachHorseInput = true;
			approachHorseStart = veh->position;
			approachHorseStopped = dx * dx + dy * dy <= kMountApproachStandStill * kMountApproachStandStill;
			if (approachHorseStopped) {
				StopLivingMountMovement((Actor*)veh);
			}
			float headingError = LivingMount::WrapAngle(atan2f(dx, dy) - pc->rotation.z);
			approachWalk = dx * dx + dy * dy > kMountApproachStirrupReach * kMountApproachStirrupReach
				&& std::fabs(headingError) < .4f;
			if (!approachWalk) ClearWalkerVelocity(pc);
			approachLastDistance = -1;
			approachStall = 0;
			//the view holds where it is for the walk up, the climb then carries it to
			//the ride camera over its own length
			ArmCameraTrace(kCameraTraceHorse, true);
			if (BeginCameraTransition(1, veh, *mountConfig, !pc->IsThirdPerson()))
				s_cameraTransition.hold = true;
			Log("mount approach %.0f units to the %s standing point, yaw %.2f -> %.2f, always run %d",
				sqrtf(dx * dx + dy * dy), right ? "right" : "left", pc->rotation.z, standYaw, pc->alwaysRun);
			return;
		}
		approachRight = false;
		if (pc && state.enteringCar
			&& (CycleBoarding::NearestApproach(veh, pc->position, approachRight, standFeet, standYaw)
				|| StandingPoint(veh, standFeet, standYaw))) {
			float dx = standFeet.x - pc->position.x;
			float dy = standFeet.y - pc->position.y;
			state.phase = 5;
			approachFeet = standFeet;
			approachRotation = pc->rotation;
			approachYaw = standYaw;
			approachFlags = pc->pcControlFlags;
			approachWalk = !CycleBoarding::Available(veh);
			approachLastDistance = -1;
			approachStall = 0;
			if (mountConfig && BeginCameraTransition(1, veh, *mountConfig,
				!pc->IsThirdPerson())) {
				s_cameraTransition.hold = true;
				Log("car transition mount camera held through approach");
			}
			Log("car transition mount approach %.0f units to %s point, yaw %.2f -> %.2f",
				sqrtf(dx * dx + dy * dy), approachRight ? "right" : "left", pc->rotation.z, standYaw);
			return;
		}
		if (pc && !state.enteringCar) {
			Access::CullPlayer(pc, true);
			Log("camera transition player hidden at mount request");
		}
	}

	void PollReadiness(State& state)
	{
		PollIdleRequest(state);
		if (!rightRequest.refID) return;
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		if (!ui || ui->currentMode != 1 || ui->pipBoyMode || ConsoleIsOpen() || ConfigMenu::IsOpen()) return;
		UInt32 id = rightRequest.refID;
		TESForm* form = LookupForm(id);
		TESObjectREFR* veh = form && form->typeID == kFormType_TESObjectREFR ? (TESObjectREFR*)form : nullptr;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!veh || veh->IsDeleted() || veh->GetDisabled() || !veh->GetRefNiNode()
			|| !veh->parentCell || !pc || !pc->parentCell || pc->GetDead() || pc->GetHasKnockedState()
			|| Access::ReadRide().driving || state.phase || AnySessionDriving(id)
			|| (rightRequest.waiting && !rightRequest.righted
				&& !rightRequest.atDoor && Access::CrosshairRef() != veh)
			|| (rightRequest.righted && rightRequest.sceneFrames >= 60)) {
			Log("mount right: request %08X cancelled", id);
			rightRequest = RightRequest();
			return;
		}
		MountRightResult result = PrepareVehicleForMount(veh);
		if (rightRequest.refID != id) return;
		if (result == kMountRightWaiting || result == kMountRightSceneWaiting) {
			if (!rightRequest.waiting) Log("mount right: waiting for %08X to settle or sync before mounting", id);
			rightRequest.waiting = true;
			if (result == kMountRightSceneWaiting) rightRequest.righted = true;
			if (rightRequest.righted) ++rightRequest.sceneFrames;
			return;
		}
		bool atDoor = rightRequest.atDoor;
		rightRequest = RightRequest();
		if (result == kMountRightFailed) {
			Log("mount right: request %08X refused, upright stance unavailable", id);
			CornerMessage("Vehicle could not be readied for mounting.");
			return;
		}
		//the setter can invalidate a reference; never carry its raw pointer into entry.
		form = LookupForm(id);
		if (!form || form->typeID != kFormType_TESObjectREFR) return;
		Log("mount right: %08X ready before mount transition", id);
		Begin(state, (TESObjectREFR*)form, atDoor, true);
	}

	//a teleport that closes more than the arrive distance lands on the ground under the standing point
	static NiVector3 ApproachSpot(PlayerCharacter* pc, TESObjectREFR* mount, float arrive)
	{
		NiVector3 spot = pc->position;
		float dx = approachFeet.x - spot.x, dy = approachFeet.y - spot.y;
		spot.x = approachFeet.x;
		spot.y = approachFeet.y;
		if (dx * dx + dy * dy > arrive * arrive)
			spot.z = AiRideEnd::StandHeight(pc, mount, spot.x, spot.y, approachFeet.z);
		return spot;
	}

	void UpdateApproach(State& state, float dt)
	{
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			state.timer += dt;
			bool done = !pc;
			//the standing point follows its vehicle in case it is still settling
			TESForm* mountForm = LookupForm(state.vehicleID);
			TESObjectREFR* mountRef = mountForm
				&& (OneBody::IsHull(mountForm->refID) || mountForm->IsActor())
				? (TESObjectREFR*)mountForm : nullptr;
			bool horseApproach = approachHorseInput;
			if (horseApproach && (!pc || !mountRef || mountRef->IsDeleted() || mountRef->GetDisabled() || !mountRef->baseForm)) {
				Finish(state);
				return;
			}
			NiVector3 horsePosition = horseApproach ? mountRef->position : NiVector3{};
			bool bicycleApproach = CycleBoarding::Available(mountRef);
			bool carTransitionApproach = IsCar(mountRef) || bicycleApproach;
			Config* mountProfile = mountRef && mountRef->baseForm ? ProfileForForm(mountRef->baseForm->refID) : nullptr;
			NiVector3 liveFeet;
			float liveYaw = 0;
			bool livePoint = bicycleApproach ? CycleBoarding::ApproachPoint(mountRef, approachRight, liveFeet, liveYaw)
				: carTransitionApproach      ? StandingPoint(mountRef, liveFeet, liveYaw)
											 : mountRef && mountProfile && HorseMount::MountGroundPoint(mountRef, *mountProfile, approachRight, liveFeet, liveYaw);
			if (horseApproach && !livePoint) {
				Finish(state);
				return;
			}
			if (livePoint) {
				approachFeet = horseApproach ? HorseApproachPoint(liveFeet, liveYaw) : liveFeet;
				approachYaw = liveYaw;
			}
			float outward = horseApproach ? (liveFeet.x - pc->position.x) * sinf(liveYaw) + (liveFeet.y - pc->position.y) * cosf(liveYaw) : 0.f;
			if (pc) {
				float dx = approachFeet.x - pc->position.x;
				float dy = approachFeet.y - pc->position.y;
				float dist = sqrtf(dx * dx + dy * dy);
				if (horseApproach && dist <= kMountApproachStandStill && !approachHorseStopped) {
					approachHorseStopped = true;
					StopLivingMountMovement((Actor*)mountRef);
				}
				if (carTransitionApproach) {
					auto continuation = RideContinuation::Capture(pc);
					HolsterCarDriverWeapon(pc);
					if (!RideContinuation::Current(continuation)) return;
				}
				BaseProcess* process = pc->baseProcess;
				bool holstered = !process || (!process->IsWeaponOut()
					&& !process->GetWantsWeaponOut());
				if (approachInPlace) {
					if (!holstered && state.timer <= kMountApproachTimeout) return;
					approachInPlace = false;
					Access::CullPlayer(pc, true);
					Log("mount holster wait %s after %.2fs", holstered ? "done" : "timed out", state.timer);
					state.phase = 1;
					state.timer = 0;
					state.acted = false;
					return;
				}
				float turn = kMountApproachTurn * dt;
				if (approachWalk && approachLastDistance >= 0 && approachLastDistance - dist < 20.0f * dt)
					approachStall += dt;
				else approachStall = 0;
				approachLastDistance = dist;
				float arrive = bicycleApproach ? kBicycleApproachArrive
					: carTransitionApproach    ? kCarTransitionApproachArrive
											   : kMountApproachArrive;
				if (horseApproach) arrive = kMountApproachStirrupReach;
				float stallSeconds = carTransitionApproach ? 0.75f : kMountApproachStallSeconds;
				float walkSeconds = carTransitionApproach ? 4.0f : kMountApproachWalkSeconds;
				bool blocked = approachStall > stallSeconds
					|| state.timer > walkSeconds;
				bool finalStep = dist <= arrive
					|| (!bicycleApproach && carTransitionApproach && blocked && dist <= kCarTransitionApproachFallback);
				bool settleAtStirrup = horseApproach && !finalStep && (blocked || approachHorseAlign)
					&& dist <= kMountApproachOutside && outward > 0 && std::fabs(pc->position.z - liveFeet.z) <= 32.f;
				if (settleAtStirrup) {
					finalStep = true;
					if ((holstered && std::fabs(LivingMount::WrapAngle(approachYaw - pc->rotation.z)) <= turn) || state.timer > kMountApproachTimeout) {
						float sx = liveFeet.x - pc->position.x, sy = liveFeet.y - pc->position.y;
						auto continuation = RideContinuation::Capture(pc);
						finalStep = ExitClearance::HorseLane(mountRef, pc->position, atan2f(sx, sy), sqrtf(sx * sx + sy * sy));
						if (!RideContinuation::Current(continuation) || state.phase != 5 || !approachHorseInput) return;
						if (!finalStep) blocked = true;
					}
				}
				if ((carTransitionApproach || horseApproach) && blocked && !finalStep) {
					approachWalk = false;
					SetPlayerControlFlags(pc, approachFlags);
					Log("%s mount approach blocked %.1f units away after %.2fs, outside stirrup %.1f",
						horseApproach ? "horse" : "car transition", dist, state.timer, outward);
					CornerMessage(horseApproach ? "Can't reach the stirrup." : mountProfile && mountProfile->bicycle ? "Can't reach the bicycle."
																													 : "Can't reach the driver's side.");
					Finish(state);
					return;
				}
				if (!finalStep && !blocked) {
					//walking: the heading points at the standing point and the engine walks him there
					float want = atan2f(dx, dy);
					float dyaw = LivingMount::WrapAngle(want - pc->rotation.z);
					approachHorseAlign = false;
					approachWalk = (!bicycleApproach && !horseApproach) || std::fabs(dyaw) < .4f;
					float yaw = std::fabs(dyaw) <= turn ? want : pc->rotation.z + (dyaw > 0 ? turn : -turn);
					SetAngleZ(pc, pc->rotation.x, 0, yaw);
				}
				else {
					//arrived: the last stretch closes on the spot, then he turns to the horse
					if (approachWalk) Log("mount approach %s at %.0f units after %.2fs",
						dist > arrive ? "blocked" : "arrived", dist, state.timer);
					approachWalk = false;
					approachStall = 0;
					if (carTransitionApproach || (horseApproach && !approachHorseAlign)) ClearWalkerVelocity(pc);
					approachHorseAlign = horseApproach;
					if (!bicycleApproach && !horseApproach) TeleportActor(pc, ApproachSpot(pc, mountRef, arrive));
					float dyaw = LivingMount::WrapAngle(approachYaw - pc->rotation.z);
					if (carTransitionApproach) {
						if (!bicycleApproach) SetAngleZ(pc, pc->rotation.x, 0, approachYaw);
						done = true;
					}
					else {
						float yaw = std::fabs(dyaw) <= turn ? approachYaw
							: pc->rotation.z + (dyaw > 0 ? turn : -turn);
						SetAngleZ(pc, pc->rotation.x, 0, yaw);
						done = std::fabs(dyaw) <= turn && holstered;
					}
				}
			}
			if (done || (!carTransitionApproach && state.timer > kMountApproachTimeout)) {
				approachWalk = false;
				if (pc) {
					SetPlayerControlFlags(pc, approachFlags);
					if (!bicycleApproach && !horseApproach)
						TeleportActor(pc, ApproachSpot(pc, mountRef, carTransitionApproach ? kCarTransitionApproachArrive : kMountApproachArrive));
					if (bicycleApproach)
						SetAngleZ(pc, approachRotation.x, approachRotation.y, approachRotation.z);
					else SetAngleZ(pc, pc->rotation.x, 0, approachYaw);
				}
				if (horseApproach) {
					HorseWalkingCollision::SetApproachHorse(state.vehicleID);
					approachHorseInput = false;
					float x = horsePosition.x - approachHorseStart.x;
					float y = horsePosition.y - approachHorseStart.y;
					Log("horse approach: outside stirrup %.1f approach gap %.1f horse travel %.1f after %.2fs", outward, approachLastDistance, sqrtf(x * x + y * y), state.timer);
				}
				Log("mount approach %s after %.2fs", done ? "done" : "timed out", state.timer);
				state.phase = 1;
				state.timer = 0;
				state.acted = false;
			}
			return;
		}

		static bool HorseExitSideClear(PlayerCharacter* pc, TESObjectREFR* horse, const NiVector3& feet)
		{
			if (!pc || !horse) return true;
			UInt32 filter = 0;
			((UInt32 * (__thiscall*)(Actor*, UInt32*)) kAddr_GetActorFilterInfo)(pc, &filter);
			filter = (filter & 0xFFFF0000) | 37;
			float startZ = horse->position.z + 90.0f;
			float endZ = feet.z + 60.0f;
			float frac = 1.0f;
			UInt32 hitActor = 0;
			TESObjectREFR* owner = nullptr;
			if (!ProbeRay(horse->position.x, horse->position.y, startZ, feet.x, feet.y, endZ,
					filter, &frac, &hitActor, &owner)) return true;
			if (owner == horse || owner == pc || hitActor == horse->refID || hitActor == pc->refID) return true;
			return frac >= 0.85f;
		}

		void ChooseHorseExitSide(TESObjectREFR* vehicle, const Config& config)
		{
			exitCameraPhase = 0;
			exitCameraHorse = 0;
			if (!vehicle || !vehicle->IsActor()) return;
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			NiVector3 leftFeet, rightFeet;
			float leftYaw = 0, rightYaw = 0;
			bool haveLeft = HorseMount::MountGroundPoint(vehicle, config, false, leftFeet, leftYaw);
			bool haveRight = HorseMount::MountGroundPoint(vehicle, config, true, rightFeet, rightYaw);
			bool leftClear = haveLeft && HorseExitSideClear(pc, vehicle, leftFeet);
			bool rightClear = haveRight && HorseExitSideClear(pc, vehicle, rightFeet);
			bool askLeft = RideControls::Held(RideControls::Action::MoveLeft);
			bool askRight = RideControls::Held(RideControls::Action::MoveRight);
			bool chooseRight = approachRight;
			if (askLeft && !askRight)
				chooseRight = leftClear ? false : (rightClear ? true : false);
			else if (askRight && !askLeft)
				chooseRight = rightClear ? true : (leftClear ? false : true);
			else if (leftClear != rightClear)
				chooseRight = rightClear;
			approachRight = chooseRight;
			HorseMount::SetMountFromRight(chooseRight);
		}

		static bool HorseLanding(TESObjectREFR* horse, NiVector3& feet, float& yaw)
		{
			if (!horse || !horse->IsActor()) return false;
			auto token = RideContinuation::CapturePlayer(horse);
			const Config& config = Access::CurrentConfig();
			if (!HorseMount::MountGroundPoint(horse, config, approachRight, feet, yaw) || !RideContinuation::CurrentPlayer(token)) return false;
			auto move = HorseBoarding::Current(horse->refID);
			if (HorseBoarding::AuthoredExit(move)) {
				float heading = horse->rotation.z + config.mountRiderYaw * .0174532925f;
				HorseBoarding::ExitPoint(move, approachRight, heading, feet);
				if (move == HorseBoarding::Move::Jog) yaw = heading;
			}
			auto* pc = PlayerCharacter::GetSingleton();
			feet.z = pc ? AiRideEnd::StandHeight(pc, horse, feet.x, feet.y, feet.z) : feet.z + 20.f;
			return RideContinuation::CurrentPlayer(token);
		}

		float BeginHorseExitClip()
		{
			exitCameraHorse = 0;
			const auto id = Access::ReadRide().vehicleID;
			float duration = HorseMount::BeginDismountClip();
			if (!(duration > 0) || !id || Access::ReadRide().vehicleID != id) return duration;
			auto* horse = ResolveVehicleRef(id);
			NiVector3 feet;
			float yaw = 0;
			if (HorseLanding(horse, feet, yaw)) {
				exitCameraLanding = {feet.x - horse->position.x, feet.y - horse->position.y, feet.z - horse->position.z};
				exitCameraHorse = id;
			}
			return duration;
		}

		float HorseExitPhase(UInt32 id, NiVector3& landing)
		{
			if (!id || id != exitCameraHorse) return 0;
			landing = exitCameraLanding;
			return exitCameraPhase;
		}

		bool UpdateHorseExit(State& state, float dt)
		{
			const auto id = state.vehicleID;
			auto stillExiting = [&]() {
				return state.phase == 6 && state.vehicleID == id;
			};
			if (state.timer < 0) {
				auto* horse = ResolveVehicleRef(id);
				auto token = RideContinuation::CapturePlayer(horse);
				if (HorseBoarding::CheckDismount(horse, approachRight, false, dt)
					|| !stillExiting() || (horse && !RideContinuation::CurrentPlayer(token))) return false;
				if (HorseBoarding::Current(id) == HorseBoarding::Move::Cancelled) {
					HorseExitLeanTrace::Cancel();
					HorseBoarding::Reset();
					HorseTethers::CancelPending(id);
					exitCameraHorse = 0;
					exitCameraPhase = 0;
					standingExitValid = false;
					state.phase = 0;
					state.timer = 0;
					state.acted = false;
					return false;
				}
				float seconds = horse ? BeginHorseExitClip() : 0;
				if (!stillExiting() || (horse && !RideContinuation::CurrentPlayer(token))) return false;
				state.timer = seconds;
				if (seconds > 0) return false;
			}
			if (state.timer > 0) {
				auto end = HorseBoarding::AdvanceExit(id, HorseMount::ExitClipPhase(), state.timer, dt, exitCameraPhase);
				if (end == HorseBoarding::ClipEnd::Playing) return false;
				if (end == HorseBoarding::ClipEnd::Ordinary) {
					exitCameraHorse = 0;
					exitCameraPhase = 0;
					state.timer = -1.f;
					return false;
				}
			}
			auto* horse = ResolveVehicleRef(id);
			auto token = RideContinuation::CapturePlayer(horse);
			NiVector3 feet;
			float yaw = 0;
			bool landed = HorseLanding(horse, feet, yaw);
			if (!stillExiting() || (horse && !RideContinuation::CurrentPlayer(token))) return false;
			exitCameraPhase = 1.f;
			standingExitValid = landed;
			if (landed) {
				standingExit = feet;
				standingExitYaw = yaw;
			}
			Log("dismount clip done, exit %s", standingExitValid ? "at the standing point" : "at the profile offset");
			state.phase = 2;
			state.timer = 0;
			state.acted = false;
			return true;
		}

	bool FromRight() { return approachRight; }
	float StandingExitYaw() { return standingExitYaw; }
	void SuspendApproach()
	{
		FinishApproach();
	}
	void ResetRequest()
	{
		HorseBoarding::Reset();
		HorseJogLanding::Reset();
		rightRequest = RightRequest();
		idleRequest = IdleRequest();
	}
	bool Requested(const State& state, UInt32 vehicleID)
	{
		return (state.phase != 0 && state.vehicleID == vehicleID) || rightRequest.refID == vehicleID
			|| idleRequest.refID == vehicleID;
	}
	const NiVector3* ConsumeStandingExit()
	{
		bool valid = standingExitValid;
		standingExitValid = false;
		return valid ? &standingExit : nullptr;
	}
	void FinishApproach()
	{
		HorseWalkingCollision::SetApproachHorse(0);
		approachHorseInput = false;
		approachHorseStopped = false;
		approachHorseAlign = false;
		approachWalk = false;
		approachInPlace = false;
		approachLastDistance = -1;
		approachStall = 0;
	}
}
