#include "audio/ContextActionAudio.h"
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameUI.h"
#include "internal/netimmerse.h"
#include "RideTransitionInternal.h"
#include "HorseBoarding.h"
#include "HorseExitLeanTrace.h"
#include "RideControls.h"
#include "camera/FovProbe.h"
#include "RideTransitionAccess.h"
#include "CameraTransitionApi.h"
#include "DriverTransitionApi.h"
#include "ActorPlacementApi.h"
#include "ActorVelocity.h"
#include "VehicleProfiles.h"
#include "VehicleAddonParts.h"
#include "VehicleRefApi.h"
#include "VehicleRecovery.h"
#include "VehicleServiceAccess.h"
#include "SceneApi.h"
#include "OneBody.h"
#include "HorseMount.h"
#include "HorseCareAccess.h"
#include "Boarding.h"
#include "CompanionPassenger.h"
#include "RideContinuation.h"
#include "Log.h"
#include "dynamics/CarTransitionProfile.h"
#include "CarAnim.h"
#include "CycleBoarding.h"
#include "drivables/DoorAnimation.h"
#include <cmath>
#include "DoorDamageRuntime.h"
#include "HorseOwnership.h"
#include "VehicleCombat.h"
#include "HudApi.h"
#include "audio/CueApi.h"
#include "audio/FnvAudioBackend.h"
#include "camera/VehicleCameraState.h"

namespace Drivables::RideTransition
{
	namespace Access = RideTransitionAccess;

	UInt8 PresentDoors(TESObjectREFR* veh, UInt8 requestedMask)
	{
		if (!veh || !veh->baseForm) return 0;
		Config* config = ProfileForVehicle(veh);
		if (!config) return 0;
		UInt32 profileID = DoorProfileID(veh);
		CarTransitionProfile::Profile transition{};
		UInt8 authored = 0;
		if (CarAnim::GetTransitionProfile(profileID, *config, transition)) authored = transition.authoredDoors;
		else if (!config->qualifiedForms && BuiltinVehicleLow(profileID)) authored = DoorDamage::kBoth;
		//an addon's doors are its own parts, its transition says which front ones the clip was made with
		if (auto doors = VehicleAddonParts::FindDoorProfile(profileID))
			authored = (authored & doors->presentMask) | (doors->presentMask & DoorAnimation::kBothRear);
		return requestedMask & DoorDamage::PresentMask(authored, MissingDoorMask(veh->refID));
	}

	bool DoorSoundAllowed(TESObjectREFR* veh, UInt8 requestedMask)
	{
		return PresentDoors(veh, requestedMask) != 0;
	}

	UInt8 DriverDoor(TESObjectREFR* vehicle)
	{
		Config* config = vehicle ? ProfileForVehicle(vehicle) : nullptr;
		CarTransitionProfile::Profile transition{};
		return config && CarAnim::GetTransitionProfile(DoorProfileID(vehicle), *config, transition)
			? transition.driverDoor : DoorAnimation::kFrontLeft;
	}

	bool DriverClipAvailable(TESObjectREFR* veh)
	{
		if (!veh || !veh->baseForm) return false;
		if (CycleBoarding::Available(veh)) return true;
		Config* config = ProfileForVehicle(veh);
		return config && CarAnim::DriverClipAvailable(DoorProfileID(veh), *config, MissingDoorMask(veh->refID));
	}

	void ApplyDoorPose(const State& state, float openFraction)
	{
		if (!std::isfinite(openFraction)) return;
		TESForm* form = state.vehicleID ? LookupForm(state.vehicleID) : nullptr;
		bool hull = form && OneBody::IsHull(form->refID);
		bool liveActor = form && form->IsActor() && !((Actor*)form)->GetDead();
		if (!hull && !liveActor) return;
		TESObjectREFR* vehicle = (TESObjectREFR*)form;
		Config* profile = ProfileForVehicle(vehicle);
		if (!profile || !profile->animatedDoors) return;
		const UInt32 id = vehicle->refID, base = vehicle->baseForm ? vehicle->baseForm->refID : 0;
		const UInt8 mask = PresentDoors(vehicle, state.doorMask);
		const unsigned profileID = DoorProfileID(vehicle);
		for (unsigned side = 0; side < DoorDamage::kCount; ++side) {
			if (!(mask & DoorDamage::SideBit(side))) continue;
			if (LookupForm(id) != vehicle) return;
			if (!vehicle->baseForm || vehicle->baseForm->refID != base) return;
			auto root = (NiAVObject*)GetVehicleNode(vehicle);
			const char* name = VehicleAddonParts::DoorNode(profileID, side);
			if (!root || !name || (MissingDoorMask(id) & DoorDamage::SideBit(side))) continue;
			NiFixedString key = NiFixedString::Intern(name);
			auto door = root->GetObjectByName(&key);
			if (!door) continue;
			float angle = DoorAnimation::LocalAngle(openFraction, !(side & 1));
			float c = std::cos(angle), s = std::sin(angle);
			const float rotation[9] = {c,-s,0,s,c,0,0,0,1};
			memcpy(door->LocalRotate().cr, rotation, sizeof(rotation));
			UpdateSceneObject((UInt8*)door);
		}
		if (LookupForm(id) == vehicle)
			Boarding::DoorPose(vehicle, openFraction, PresentDoors(vehicle, mask), PresentDoors(vehicle, DoorDamage::kAll));
	}

	bool OwnsDoors(const State& state)
	{
		if (Access::ReadRide().ai || (state.phase != 1 && state.phase != 2 && state.phase != 7
			&& state.phase != kCarDismountAudioPhase)) return false;
		if (state.phase == 1 ? !state.enteringCar : !state.exitingCar) return false;
		TESForm* form = state.vehicleID ? LookupForm(state.vehicleID) : nullptr;
		return form && OneBody::IsHull(form->refID)
			&& IsCar((TESObjectREFR*)form);
	}

	void ApplyCarDoors(const State& state)
	{
		if (!OwnsDoors(state)) return;
		//the exit camera handoff still owns the doors, but must not replay the clip
		float open = (state.phase == 2 || state.phase == kCarDismountAudioPhase) ? 0
			: Access::CarDoorOpen(PlayerCharacter::GetSingleton());
		ApplyDoorPose(state, open);
	}

	static void StartExitAnimation(State& state)
	{
		auto continuation = RideContinuation::Capture();
		state.phase = 2;
		state.timer = 0;
		TESObjectREFR* vehicle = ResolveVehicleRef(Access::ReadRide().vehicleID);
		bool doorSound = vehicle && DoorSoundAllowed(vehicle, state.doorMask);
		state.exitingCar = false;
		if (!Access::CurrentConfig().livingMount && !Access::ReadRide().ai && vehicle
			&& DoorSoundAllowed(vehicle, state.doorMask)) {
			PlayAttachedVehicleSound(Access::CurrentConfig().sndDoorExit);
			PlayAttachedVehicleSound(Access::CurrentConfig().sndDoorLayer, 0.45f);
			Log("sim: exit door cue queued");
		}
		if (Access::CurrentConfig().livingMount && !Access::ReadRide().ai) {
#if DRIVABLES_BUILD_MODE == 0
			HorseExitLeanTrace::Begin(vehicle ? vehicle->refID : 0, RideControls::Held(RideControls::Action::Boost));
#endif
			FovProbe::Arm("horse step-down");
			ArmCameraTrace(kCameraTraceDismount);
			auto token = RideContinuation::CapturePlayer(vehicle);
			ChooseHorseExitSide(vehicle, Access::CurrentConfig());
			if (!RideContinuation::CurrentPlayer(token)) return;
			bool checking = HorseBoarding::CheckDismount(vehicle, FromRight(), true, 0);
			if (!RideContinuation::CurrentPlayer(token)) return;
			float seconds = checking ? -1.f : BeginHorseExitClip();
			if (!RideContinuation::CurrentPlayer(token)) return;
			if (checking || seconds > 0) {
				state.phase = 6;
				state.timer = seconds;
			}
		}
		else if (!Access::ReadRide().ai && DriverClipAvailable(vehicle)) {
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			auto continuation = RideContinuation::Capture(pc);
			float seconds = BeginSeatedRiderDismount(pc);
			if (!RideContinuation::Current(continuation)) return;
			if (seconds > 0) {
				state.exitingCar = true;
				ResetDriveByFire();
				state.phase = 7;
				state.timer = 0;
				NiVector3 seat = {};
				vehicle = ResolveVehicleRef(Access::ReadRide().vehicleID);
				if (ResolveDriverBodySeat(vehicle, seat)) Boarding::SeatChange(vehicle, seat, true);
				BeginCompanionDismount();
				Log("car transition dismount clip begins over %.2fs", seconds);
			}
		}
		else if (!Access::ReadRide().ai && IsCar(vehicle))
			Log("car transition exit %08X: driver door absent, get-out skipped", vehicle->refID);
		if (RideContinuation::Current(continuation) && !Access::ReadRide().ai)
			ContextActionAudio::Boarding(state.vehicleID, Access::CurrentConfig(), false, doorSound);
	}

	void BeginExit(State& state)
	{
		if (state.phase) return;
		if (!Access::ReadRide().ai && Access::CurrentConfig().livingMount) {
			Access::CommitCompanionExit();
			return;
		}
		ArmExit(state);
	}

	void ArmExit(State& state)
	{
		state.phase = 2;
		Access::SilenceTyres();
		state.timer = 0;
		state.vehicleID = Access::ReadRide().vehicleID;
		state.doorMask = DriverDoor(ResolveVehicleRef(state.vehicleID)) | CompanionPassengerDoorMask(state.vehicleID);
		state.acted = false;
		TESObjectREFR* vehicle = ResolveVehicleRef(Access::ReadRide().vehicleID);
		if (!Access::ReadRide().ai && !Access::CurrentConfig().livingMount && IsCar(vehicle)) {
			state.exitingCar = DriverClipAvailable(vehicle);
			ArmCameraTrace(kCameraTraceDismount, true);
			TraceCameraHandoff("dismount-request");
			bool engineAudible = Access::BeginExitAudio();
			if (engineAudible || VehicleAudio::FadingOut()) {
				state.phase = kCarDismountAudioPhase;
				Log("car transition engine audio shutdown begins before exit");
				return;
			}
		}
		StartExitAnimation(state);
	}

	void Finish(State& state)
	{
		TraceCameraHandoff("finish-transition-begin");
		UInt32 completedPhase = state.phase;
		if (completedPhase == 3) Access::ClearRecoveryCompletion();
		FinishApproach();
		ApplyDoorPose(state, 0);
		bool controlsHeld = s_cameraTransition.controlsHeld;
		bool revealPlayer = VehicleCamera::RevealPlayerAfterTransition(
			completedPhase, controlsHeld, Access::ReadRide().driving);
		state.phase = 0;
		state.timer = 0;
		state.vehicleID = 0;
		state.doorMask = (UInt8)DoorAnimation::kFrontLeft;
		state.enteringCar = false;
		state.exitingCar = false;
		state.acted = false;
		s_cameraTransition = CameraTransitionState();
		TileFloat(HudTileChild(HudRootTile(), "vehMountSCR"), "alpha", 0);
		PlayerCharacter* pc = controlsHeld || revealPlayer
			? PlayerCharacter::GetSingleton() : nullptr;
		if (controlsHeld && pc)
			Access::ReleaseControls(pc);
		if (revealPlayer && pc) {
			Access::CullPlayer(pc, false);
			Access::SetRevealFrames(5);
			Log("camera transition player revealed at handoff completion");
			HorseMount::PlayerRevealed();
		}
		if (controlsHeld) {
			SetCrosshairVisible(true);
		}
		if (completedPhase == 1 && Access::ReadRide().driving) {
			TESObjectREFR* vehicle = ResolveVehicleRef(Access::ReadRide().vehicleID);
			Access::ShowName(vehicle);
			if (Access::CurrentConfig().livingMount) HorseOwnership::Mounted(vehicle);
		}
		TraceCameraHandoff("finish-transition-end");
	}

	bool CompleteCarExit(State& state)
	{
		if (state.phase != 7 || SeatedRiderTransitionActive()) return false;
		TESObjectREFR* vehicle = ResolveVehicleRef(Access::ReadRide().vehicleID);
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		ArmCameraTrace(kCameraTraceDismount, true);
		TraceCameraHandoff("dismount-clip-end");
		NiVector3 exit;
		float exitYaw = 0;
		bool clipExit = StandingPoint(vehicle, exit, exitYaw);
		bool cameraLerp = vehicle && BeginCameraTransition(2, vehicle, Access::CurrentConfig(),
			pc && !pc->IsThirdPerson());
		TraceCameraHandoff("dismount-camera-begin");
		Log("car transition dismount clip done after %.2fs, %s camera handoff",
			state.timer, cameraLerp ? "smooth" : "immediate");
		state.phase = 2;
		state.timer = 0;
		state.acted = true;
		Access::CommitCarExit(pc, clipExit ? &exit : nullptr, exitYaw, cameraLerp);
		return true;
	}

	void Update(State& state, float dt)
	{
		if (!state.phase) return;
		if (state.phase == 5) { UpdateApproach(state, dt); return; }
		if (state.phase == 6 && !UpdateHorseExit(state, dt)) return;
		if (state.phase == 7) {
			state.timer += dt;
			CompleteCarExit(state);
			return;
		}
		if (state.phase == kCarDismountAudioPhase) {
			state.timer += dt;
			if (state.timer < VehicleAudio::kPostDriveFadeSeconds || VehicleAudio::FadingOut()) return;
			Log("car transition engine loops quiet after %.2fs, starting exit", state.timer);
			StartExitAnimation(state);
			return;
		}
		if (state.phase == 3) {
			UInt8* intfc = (UInt8*)InterfaceManager::GetSingleton();
			//this gate historically reads only the low byte of currentMode
			if (!intfc || *(intfc + 0x0C) != 1 || Access::MenuPaused()) return;
			state.timer += dt;
			float progress = state.timer / kRecoveryFadeDuration;
			float cover = 1.0f - fabsf(progress * 2.0f - 1.0f);
			float alpha = DrivingDynamics::Smooth(cover) * 255.0f;
			TileFloat(HudTileChild(HudRootTile(), "vehMountSCR"), "alpha", alpha);
			if (!state.acted && progress >= 0.5f) {
				state.acted = true;
				Access::CommitRecovery(progress);
				return;
			}
			if (progress >= 1.0f) Finish(state);
			return;
		}
		if (!state.acted && state.phase == 1) {
			TESForm* form = LookupForm(state.vehicleID);
			TESObjectREFR* veh = form && (OneBody::IsHull(form->refID) || form->IsActor())
				? (TESObjectREFR*)form : nullptr;
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			if (pc && veh && state.enteringCar) {
				auto continuation = RideContinuation::Capture(pc);
				HolsterCarDriverWeapon(pc);
				if (!RideContinuation::Current(continuation)) return;
				Log("car transition mount starts visible from standing point");
			}
		}
		if (!state.acted) {
			state.acted = true;
			state.timer = 0;
			if (state.phase == 1) {
				TESForm* form = LookupForm(state.vehicleID);
				bool hull = form && OneBody::IsHull(form->refID);
				Actor* actor = form && form->IsActor() ? (Actor*)form : nullptr;
				bool liveActor = actor && !actor->GetDead();
				if (hull || liveActor) {
					TESObjectREFR* veh = (TESObjectREFR*)form;
					UInt32 profileID = hull
						? OneBody::ProfileFormForHull(veh->refID)
						: veh->baseForm->refID;
					Config* profile = ProfileForForm(profileID);
					if (profile && profile->livingMount && !Access::MountAvailable(actor)) {
						Log("living mount transition refused: state %u dead %u",
							actor ? (UInt32)actor->lifeState : 0xFFFFFFFF,
							actor && actor->GetDead() ? 1u : 0u);
						Finish(state);
						return;
					}
					const Config& transitionConfig = profile ? *profile : Access::DefaultConfig();
					PlayerCharacter* pc = PlayerCharacter::GetSingleton();
					bool sourceFirstPerson = pc && !pc->IsThirdPerson();
					bool heldCarTransitionCamera = state.enteringCar
						&& s_cameraTransition.active && s_cameraTransition.mode == 1
						&& s_cameraTransition.hold;
					if (heldCarTransitionCamera) {
						s_cameraTransition.hold = false;
						s_cameraTransition.targetReady = false;
						s_cameraTransition.targetFrames = 0;
						s_cameraTransition.time = 0;
						Log("car transition mount camera released into get-in");
					} else if (!(transitionConfig.livingMount && sourceFirstPerson)) {
						BeginCameraTransition(1, veh, transitionConfig, sourceFirstPerson);
						if (transitionConfig.livingMount && s_cameraTransition.active)
							s_cameraTransition.duration = HorseMount::MountClipSeconds(veh->refID);
					}
					if (IsCar(veh))
						ArmCameraTrace(kCameraTraceMount, true);
					else if (transitionConfig.livingMount)
						ArmCameraTrace(kCameraTraceHorse, true);
					UInt32 refID = veh->refID;
					auto generation = VehicleProfiles::LifetimeGeneration();
					bool doorSound = DoorSoundAllowed(veh, state.doorMask);
					Access::CommitEntry(veh, dt);
					auto ride = Access::ReadRide();
					if (generation == VehicleProfiles::LifetimeGeneration() && ride.driving && !ride.ai && ride.vehicleID == refID)
						ContextActionAudio::Boarding(refID, Access::CurrentConfig(), true, doorSound);
					return;
				}
			}
			else if (Access::ReadRide().driving) {
				TESObjectREFR* veh = ResolveVehicleRef(Access::ReadRide().vehicleID);
				PlayerCharacter* pc = PlayerCharacter::GetSingleton();
				bool sourceFirstPerson = pc && !pc->IsThirdPerson();
				bool cinematic = !Access::CurrentConfig().livingMount
					&& BeginCameraTransition(2, veh, Access::CurrentConfig(), sourceFirstPerson);
				if (cinematic) {
					s_cameraTransition.controlsHeld = true;
					if (pc) Access::HoldControls(pc);
					Log("camera transition player held hidden for dismount");
				}
				else if (Access::CurrentConfig().livingMount && !Access::ReadRide().ai)
					ArmCameraTrace(kCameraTraceHorse, true);
				Access::CommitExit(pc, cinematic, ConsumeStandingExit(), dt);
				return;
			}
		}
		FinishFrame(state, dt);
	}

	void FinishFrame(State& state, float dt)
	{
		if (s_cameraTransition.active) {
			if (state.phase == 1 && s_cameraTransition.bicycleMount
				&& s_cameraTransition.duration != CameraTransitionState::kBicycleMountSeconds) {
				s_cameraTransition.duration = CameraTransitionState::kBicycleMountSeconds;
				Log("bicycle mount camera shortened to %.2fs", s_cameraTransition.duration);
			}
			state.timer += dt;
			if (!OwnsDoors(state))
				ApplyDoorPose(state, DoorAnimation::OpenFraction(
					state.timer, s_cameraTransition.duration));
			if (s_cameraTransition.targetReady) {
				float rate = state.phase == 1 && SeatedRiderTransitionSeconds() > 0
					? Access::CarRate() : 1.0f;
				s_cameraTransition.time += dt * rate;
				if (s_cameraTransition.time > s_cameraTransition.duration)
					s_cameraTransition.time = s_cameraTransition.duration;
			}
			bool carTransitionDone = state.phase == 1
				&& SeatedRiderTransitionSeconds() > 0
				&& !SeatedRiderTransitionActive()
				&& s_cameraTransition.targetReady
				&& s_cameraTransition.time >= s_cameraTransition.duration;
			if (carTransitionDone)
				s_cameraTransition.active = false;
			else {
				float timeout = state.phase == 1 && SeatedRiderTransitionSeconds() > 0
					? s_cameraTransition.duration + 0.75f : 2.5f;
				if (state.timer <= timeout) return;
				Log("camera transition timed out, releasing live camera");
				s_cameraTransition.active = false;
			}
		}
		if (state.phase == 1 && SeatedRiderTransitionActive()) return;
		Finish(state);
	}

	void UpdateAiRecovery(State& state, float dt)
	{
		state.timer += dt;
		if (!state.acted && state.timer >= kRecoveryFadeDuration * 0.5f) {
			state.acted = true;
			Access::CommitAiRecovery();
			return;
		}
		FinishAiRecovery(state);
	}
	void FinishAiRecovery(State& state)
	{
		if (state.timer >= kRecoveryFadeDuration) {
			state.phase = 0;
			state.timer = 0;
			state.acted = false;
		}
	}
	void ResetForWorld(State& state)
	{
		state.phase = 0;
		state.timer = 0;
		state.vehicleID = 0;
		state.acted = false;
		state.enteringCar = false;
		state.exitingCar = false;
		SuspendApproach();
	}
	EntrySnapshot CaptureEntry(const State& state)
	{
		return { state.phase, state.timer, state.acted, state.vehicleID, state.doorMask, state.enteringCar };
	}
	void RestoreEntry(State& state, const EntrySnapshot& entry)
	{
		state.phase = entry.phase;
		state.timer = entry.timer;
		state.acted = entry.acted;
		state.vehicleID = entry.vehicleID;
		state.doorMask = entry.doorMask;
		state.enteringCar = entry.enteringCar;
	}
	void ArmRecovery(State& state)
	{
		state.phase = 3;
		state.timer = 0;
		state.acted = false;
	}
}
