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
#include "RiderBrain.h"
#include "nvse/GameOSDepend.h"
#include "internal/xinput.h"

namespace Drivables::RideTransition
{
	namespace Access = RideTransitionAccess;
	static bool approachRight = false;
	static bool approachWalk = false;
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
	constexpr float kMountApproachArrive = 6.0f;
	constexpr float kMountApproachStallSeconds = 0.2f;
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
		UInt8* base = (UInt8*)input;
		if (!approachWalk || !base) return;
		UInt8* curr = base + 0x18F8;
		UInt8* binds = base + 0x1B94;
		curr[binds[eCtrlID_Forward]] |= 0x80;
		curr[binds[eCtrlID_Backward]] &= ~0x80;
		curr[binds[eCtrlID_Left]] &= ~0x80;
		curr[binds[eCtrlID_Right]] &= ~0x80;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (*(UInt8*)0x11F35C8) {
			//half stick deflection walks when the game reads the controller instead of keys
			auto* pad = (XINPUT_GAMEPAD_EX*)0x11F35A8;
			pad->sThumbLX = 0;
			pad->sThumbLY = 16384;
		} else if (pc && pc->alwaysRun) curr[binds[eCtrlID_Run]] |= 0x80;
		else curr[binds[eCtrlID_Run]] &= ~0x80;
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
			//the horse stands for the approach, its own walk is asked to stop now rather
			//than at the attach. the player walks on his own legs, the poll hook holds
			//forward for him while the heading steers at the standing point
			StopLivingMountMovement((Actor*)veh);
			//a drawn weapon is holstered on the way, a holster mid ride hides the seated
			//body until it ends
			bool drawn = pc->baseProcess && (pc->baseProcess->IsWeaponOut() || pc->baseProcess->GetWantsWeaponOut());
			if (drawn) {
				pc->SetWantsWeaponOut(false);
				Log("mount approach holsters first");
			}
			//first person has no walk up, a drawn weapon is put away where he stands
			if (!thirdPerson) {
				approachInPlace = drawn;
				if (drawn) state.phase = 5;
				else Access::CullPlayer(pc, true);
				Log("mount approach skipped in first person%s", drawn ? ", waiting for the holster" : "");
				return;
			}
			state.phase = 5;
			approachFeet = standFeet;
			approachYaw = standYaw;
			approachFlags = pc->pcControlFlags;
			approachWalk = true;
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
			bool bicycleApproach = CycleBoarding::Available(mountRef);
			bool carTransitionApproach = IsCar(mountRef) || bicycleApproach;
			Config* mountProfile = mountRef ? ProfileForForm(mountRef->baseForm->refID) : nullptr;
			NiVector3 liveFeet;
			float liveYaw = 0;
			bool livePoint = bicycleApproach ? CycleBoarding::ApproachPoint(mountRef, approachRight, liveFeet, liveYaw)
				: carTransitionApproach      ? StandingPoint(mountRef, liveFeet, liveYaw)
											 : mountRef && mountProfile && HorseMount::MountGroundPoint(mountRef, *mountProfile, approachRight, liveFeet, liveYaw);
			if (livePoint) {
				approachFeet = liveFeet;
				approachYaw = liveYaw;
			}
			if (pc) {
				float dx = approachFeet.x - pc->position.x;
				float dy = approachFeet.y - pc->position.y;
				float dist = sqrtf(dx * dx + dy * dy);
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
				float stallSeconds = carTransitionApproach ? 0.75f : kMountApproachStallSeconds;
				float walkSeconds = carTransitionApproach ? 4.0f : kMountApproachWalkSeconds;
				bool blocked = approachStall > stallSeconds
					|| state.timer > walkSeconds;
				bool finalStep = dist <= arrive
					|| (!bicycleApproach && carTransitionApproach && blocked && dist <= kCarTransitionApproachFallback);
				if (carTransitionApproach && blocked && !finalStep) {
					approachWalk = false;
					SetPlayerControlFlags(pc, approachFlags);
					Log("car transition mount approach blocked %.0f units away after %.2fs",
						dist, state.timer);
					CornerMessage(mountProfile && mountProfile->bicycle ? "Can't reach the bicycle." : "Can't reach the driver's side.");
					Finish(state);
					return;
				}
				if (!finalStep && !blocked) {
					//walking: the heading points at the standing point and the engine walks him there
					float want = atan2f(dx, dy);
					float dyaw = LivingMount::WrapAngle(want - pc->rotation.z);
					approachWalk = !bicycleApproach || std::fabs(dyaw) < .4f;
					float yaw = std::fabs(dyaw) <= turn ? want : pc->rotation.z + (dyaw > 0 ? turn : -turn);
					SetAngleZ(pc, pc->rotation.x, 0, yaw);
				}
				else {
					//arrived: the last stretch closes on the spot, then he turns to the horse
					if (approachWalk) Log("mount approach %s at %.0f units after %.2fs",
						dist > arrive ? "blocked" : "arrived", dist, state.timer);
					approachWalk = false;
					approachStall = 0;
					if (carTransitionApproach) ClearWalkerVelocity(pc);
					if (!bicycleApproach) TeleportActor(pc, ApproachSpot(pc, mountRef, arrive));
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
					if (!bicycleApproach)
						TeleportActor(pc, ApproachSpot(pc, mountRef, carTransitionApproach ? kCarTransitionApproachArrive : kMountApproachArrive));
					if (bicycleApproach)
						SetAngleZ(pc, approachRotation.x, approachRotation.y, approachRotation.z);
					else SetAngleZ(pc, pc->rotation.x, 0, approachYaw);
				}
				Log("mount approach %s after %.2fs", done ? "done" : "timed out", state.timer);
				state.phase = 1;
				state.timer = 0;
				state.acted = false;
			}
			return;
		}

	void UpdateHorseExit(State& state, float dt)
	{
			state.timer -= dt;
			if (state.timer > 0) return;
			//the clip has stood the rider on the ground beside the seat, the exit lands
			//the actor there facing the horse
			TESObjectREFR* veh = ResolveVehicleRef(Access::ReadRide().vehicleID);
			NiVector3 feet;
			float yaw = 0;
			standingExitValid = veh && veh->IsActor() && HorseMount::MountGroundPoint(veh, Access::CurrentConfig(),
				approachRight, feet, yaw);
			if (standingExitValid) {
				standingExit = feet;
				standingExit.z += 20.0f;
				standingExitYaw = yaw;
			}
			Log("dismount clip done, exit %s", standingExitValid ? "at the standing point" : "at the profile offset");
			state.phase = 2;
			state.timer = 0;
			state.acted = false;
			return;
		}

	bool FromRight() { return approachRight; }
	float StandingExitYaw() { return standingExitYaw; }
	void SuspendApproach() { approachWalk = approachInPlace = false; }
	void ResetRequest()
	{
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
		approachWalk = false;
		approachInPlace = false;
		approachLastDistance = -1;
		approachStall = 0;
	}
}
