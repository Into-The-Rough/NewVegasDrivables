#include "drivables/FormName.h"
#include "drivables/RideEvents.h"
#include "audio/SoundPlayback.h"
#include "audio/CreatureSounds.h"
#include "drivables/ExhaustFx.h"
#include "drivables/BumperProbe.h"
#include "drivables/HoverGlideRuntime.h"
#include "drivables/WheelClearanceQueries.h"
#include "drivables/ContactSampling.h"
#include "drivables/SteeringRuntime.h"
#include "drivables/PlayerDriveInput.h"
#include "drivables/PlanarMotionRuntime.h"
#include "drivables/DrivetrainRuntime.h"
#include "drivables/DeckRideRuntime.h"
#include "drivables/DeckTricksRuntime.h"
#include "drivables/DeckGrindRuntime.h"
#include "drivables/DeckSlopeRuntime.h"
#include "drivables/DeckAir.h"
#include "drivables/SteadyFrame.h"
#include "drivables/DrivingMap.h"
#include "drivables/DrivingHUD.h"
#include "drivables/DrivingHudAccess.h"
#include "drivables/DashboardRuntime.h"
#include "drivables/DashboardAccess.h"
#include "drivables/DynamicsDiagnostics.h"
#include "drivables/DriveSceneDiagnostics.h"
#include "drivables/WheelGuardDiagnostics.h"
#include "drivables/VehicleProfiles.h"
#include "drivables/UserSettings.h"
#include "drivables/VehicleHooks.h"
#include "drivables/VehiclePathing.h"
#include "drivables/NativeTravellerFollow.h"
#include "drivables/TravellerCrowd.h"
#include "drivables/VehicleAddonRig.h"
#include "drivables/VehicleProfilesAccess.h"
#include "drivables/ProfileConfig.h"
#include "drivables/ParkedKickFx.h"
#include "drivables/VehicleDamageFrame.h"
#include "drivables/VehicleFlames.h"
#include "drivables/FlameProjectileHooks.h"
#include "drivables/ProjectileImpactHooks.h"
#include "drivables/HopperContactSound.h"
#include "drivables/ExplosionDamage.h"
#include "drivables/ExplosionDamageAccess.h"
#include "drivables/ProjectileImpactAccess.h"
#include "drivables/HoodDamageApi.h"
#include "drivables/HoodDamageRuntime.h"
#include "drivables/HoodDamageAccess.h"
#include "drivables/GlassDamageRuntime.h"
#include "drivables/VehiclePersistence.h"
#include "drivables/GlassDamageAccess.h"
#include "drivables/VehicleProjectileAccess.h"
#include "drivables/VehicleFlameAccess.h"
#include "audio/BankLoopRuntime.h"
#include "audio/VehicleAudioFrame.h"
#include "drivables/ParachuteRuntime.h"
#include "drivables/WingsuitRuntime.h"
#include "drivables/ParachuteAccess.h"
#include "drivables/CompanionParachutes.h"
#include "drivables/ActorAnimationApi.h"
#include "drivables/CameraSettings.h"
#include "drivables/HeadlightRuntime.h"
#include "drivables/HeadlightAccess.h"
#include "drivables/DoorDamageRuntime.h"
#include "drivables/DoorDamageAccess.h"
#include "drivables/RoadsideDestruction.h"
#include "dynamics/RoadsideContact.h"
#include "drivables/VehicleServiceRuntime.h"
#include "drivables/VehicleIntroduction.h"
#include "drivables/BoardPickup.h"
#include "drivables/BoardPlacement.h"
#include "drivables/CarriedBoard.h"
#include "drivables/VehicleServiceAccess.h"
#include "drivables/VehicleInteraction.h"
#include "drivables/VehicleInteractionAccess.h"
#include "drivables/VehicleServiceTransactionsAccess.h"
#include "drivables/VehicleInspection.h"
#include "drivables/VehicleInspectionAccess.h"
#include "drivables/SpawnRetirement.h"
#include "drivables/LooseBodies.h"
#include "drivables/HorseGunfire.h"
#include "drivables/HorseTethers.h"
#include "drivables/HorseTetherRest.h"
#include "drivables/HorseLead.h"
#include "drivables/CowboyLasso.h"
#include "drivables/CowboyLassoAccess.h"
#include "drivables/HorseWhistle.h"
#include "drivables/HorseWhistleAccess.h"
#include "drivables/HorseStaminaRuntime.h"
#include "drivables/HorseGaitPolicy.h"
#include "drivables/HorseLook.h"
#include "drivables/RideCameraInput.h"
#include "drivables/HorseFalls.h"
#include "drivables/AiRiderThrow.h"
#include "drivables/SeatBodyRelease.h"
#include "drivables/PilotAim.h"
#include "drivables/SeatBoarding.h"
#include "drivables/SpentRide.h"
#include "drivables/PlayerSeat.h"
#include "drivables/RouteRecorder.h"
#include "drivables/JourneyPackages.h"
#include "drivables/RiderWalks.h"
#include "drivables/HorseTravel.h"
#include "drivables/HorseObstacleRuntime.h"
#include "drivables/HorseImpactAudio.h"
#include "drivables/MountedMelee.h"
#include "drivables/MountProxyPair.h"
#include "drivables/MountCombat.h"
#include "drivables/SealedCab.h"
#include "drivables/HullShots.h"
#include "drivables/TravellingShots.h"
#include "drivables/MountShots.h"
#include "drivables/RiderOutfit.h"
#include "drivables/MountInput.h"
#include "drivables/RideControls.h"
#include "drivables/Hints.h"
#include "drivables/Showtime.h"
#include "drivables/RaceLapRecords.h"
#include "drivables/Records.h"
#include "drivables/StuntXP.h"
#include "drivables/StuntCourse.h"
#include "drivables/CrushArena.h"
#include "drivables/JumpReadout.h"
#include "drivables/LoopReadout.h"
#include "drivables/StuntDiagnostics.h"
#include "drivables/JumpAssist.h"
#include "drivables/SupportRide.h"
#include "drivables/SupportContactDiagnostics.h"
#include "drivables/SupportMeshWelding.h"
#include "drivables/SupportEnergyDiagnostics.h"
#include "drivables/SupportImpulseDiagnostics.h"
#include "drivables/SupportHullFriction.h"
#include "drivables/LoopCamera.h"
#include "drivables/RockBack.h"
#include "dynamics/JumpAssistCore.h"
#include "drivables/PresentationFeed.h"
#include "drivables/Showroom.h"
#include "drivables/PadOwnership.h"
#include "drivables/PipBoyRide.h"
#include "drivables/PipBoyPoseTrace.h"
#include "drivables/PipBoyRideAccess.h"
#include "drivables/MountDialogue.h"
#include "drivables/HorseFriendlyFire.h"
#include "drivables/EventReference.h"
#include "drivables/HorseGunPose.h"
#include "drivables/HorsePetApproach.h"
#include "nvse/GameAPI.h"
#include "drivables/RideNavigation.h"
#include "drivables/RideNavigationAccess.h"
#include "drivables/RideIntent.h"
#include "drivables/MountMotion.h"
#include "drivables/MountSwimPolicy.h"
#include "drivables/MountTemperament.h"
#include "drivables/MountAbility.h"
#include "drivables/EngineDemand.h"
#include "drivables/HopperRuntime.h"
#include "drivables/DrivingSeat.h"
#include "drivables/CycleRiderPresentation.h"
#include "camera/DeckCameraDiagnostics.h"
#include "drivables/RideContinuation.h"
#include "drivables/IdleQueue.h"
#include "camera/DrivingFov.h"
#include "camera/FovProbe.h"
#include "drivables/HorseExitAnchor.h"
#include "drivables/HorseExitLeanTrace.h"
#include "camera/DrivingCameraMotion.h"
#include "camera/ChaseOrbit.h"
#include "camera/DrivingCameraClearance.h"
#include "camera/VatsRiderAnchor.h"
#include "drivables/VehicleRefApi.h"
#include "nvse/GameExtraData.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "nvse/GameSound.h"
#include "drivables/HorsePetting.h"
#include "drivables/HorseCommandRuntime.h"
#include "drivables/HorseCareAccess.h"
#include "nvse/nvse/SafeWrite.h"
#include "Drivables.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/PatchContactInput.h"
#include "dynamics/PatchDynamicsStep.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/RestingSuspension.h"
#include "drivables/RestingVehicle.h"
#include "drivables/MountSuspension.h"
#include "drivables/SuspensionSprings.h"
#include "drivables/RoadSupportRuntime.h"
#include "drivables/WheelSurfaceRuntime.h"
#include "drivables/MaterialApi.h"
#include "drivables/SuspensionRuntime.h"
#include "drivables/RestingVehicleAccess.h"
#include "dynamics/ParkedTyre.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/SuspensionContactShadow.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "dynamics/WheelSurfaceFx.h"
#include "dynamics/AiSteering.h"
#include "dynamics/RouteMarks.h"
#include "dynamics/CarTransitionProfile.h"
#include "drivables/CarAnim.h"
#include "dynamics/HopperDynamics.h"
#include "dynamics/HoverDynamics.h"
#include "dynamics/HoverBikePolish.h"
#include "drivables/HoverBikeFx.h"
#include "drivables/HotPipe.h"
#include "drivables/Kickstart.h"
#include "drivables/Roost.h"
#include "drivables/MotorcycleWhip.h"
#include "drivables/RiderFitness.h"
#include "audio/FnvAudioBackend.h"
#include "audio/StartupTrace.h"
#include "audio/PostLoadFade.h"
#include "audio/VehicleHorn.h"
#include "audio/FnvImpactBackend.h"
#include "audio/BicycleAudioState.h"
#include "audio/TyreAudioState.h"
#include "camera/CameraMotionPolicy.h"
#include "camera/VehicleCameraState.h"
#include "drivables/ConfigKeys.h"
#include "drivables/RideKeyBindings.h"
#include "drivables/ThermalView.h"
#include "drivables/MissileCamera.h"
#include "drivables/ShipWeapons.h"
#include "drivables/MissileFlightRuntime.h"
#include "drivables/DrivingWeapons.h"
#include "drivables/TankTurret.h"
#include "drivables/TankFlamer.h"
#include "drivables/APCRearRamp.h"
#include "drivables/TankFlameStream.h"
#include "drivables/Tracks.h"
#include "drivables/TrackBeltSupport.h"
#include "drivables/TrafficDraw.h"
#include "drivables/RoadObstacles.h"
#include "drivables/Trailer.h"
#if DRIVABLES_RAIL
#include "drivables/RailNetwork.h"
#include "drivables/TrainCab.h"
#include "drivables/TrainPassengers.h"
#include "drivables/TrainRuntime.h"
#endif
#include "drivables/CargoPiles.h"
#include "drivables/DrivenBodyMonitor.h"
#include "drivables/MountedPlayerController.h"
#include "drivables/VehicleWarpGuards.h"
#include "drivables/DrivingWeaponsAccess.h"
#include "drivables/MissileRideAccess.h"
#include "dynamics/VertibirdHardpoints.h"
#include "drivables/DashboardPolicy.h"
#include "drivables/RecoveryHeuristic.h"
#include "drivables/VehicleBailout.h"
#include "drivables/BicycleFall.h"
#include "drivables/RiderKnockdown.h"
#include "drivables/CompanionParachutePolicy.h"
#include "drivables/VehicleRadio.h"
#include "drivables/CamTrim.h"
#include "drivables/FlightQuery.h"
#include "drivables/FlightShadow.h"
#include "drivables/FlightBoundary.h"
#include "drivables/RiderMelee.h"
#include "drivables/ParkedDiscovery.h"
#include "drivables/BoatRuntime.h"
#include "drivables/BoatRuntimeAccess.h"
#include "drivables/ParkedDiscoveryAccess.h"
#include "drivables/VehicleRootPose.h"
#include "drivables/RiderMeleeAccess.h"
#include "drivables/FlightBoundaryAccess.h"
#include "drivables/Plane.h"
#include "drivables/VertibirdHUDPolicy.h"
#include "drivables/AiAltitude.h"
#include "drivables/Rotorcraft.h"
#include "drivables/Searchlight.h"
#include "dynamics/RotorWash.h"
#include "drivables/GrassShield.h"
#include "drivables/CreosoteCrush.h"
#include "drivables/CarCrush.h"
#include "drivables/CarCrushContact.h"
#include "drivables/CarCrushClimb.h"
#include "drivables/VehicleDirt.h"
#include "drivables/LiveryParts.h"
#include "drivables/PedestrianImpact.h"
#include "drivables/PedestrianAvoidance.h"
#include "drivables/OneBody.h"
#include "drivables/MotorcycleParking.h"
#include "drivables/WreckPhysics.h"
#include "drivables/OneBodyPolicy.h"
#include "drivables/VehicleServicePolicy.h"
#include "drivables/VehicleCargo.h"
#include "drivables/AiVehiclePolicy.h"
#include "drivables/AiRideEnd.h"
#include "drivables/RideStopRuntime.h"
#include "drivables/RideExit.h"
#include "drivables/RobbedRider.h"
#include "drivables/RideClaims.h"
#include "drivables/RideApi.h"
#include "drivables/RideRequests.h"
#include "drivables/RideReadiness.h"
#include "drivables/RideRequestsAccess.h"
#include "drivables/Racing.h"
#include "drivables/RaceParkedVehicles.h"
#include "drivables/Horde.h"
#include "drivables/HordePerformance.h"
#include "drivables/HordeChallenge.h"
#include "drivables/RaceCrowd.h"
#include "drivables/RaceTravel.h"
#include "drivables/RaceConditions.h"
#include "drivables/RoadWetness.h"
#include "drivables/WheelSpray.h"
#include "drivables/WetRoads.h"
#include "drivables/RaceFloodlights.h"
#include "drivables/GlassRain.h"
#include "drivables/CompanionHold.h"
#include "drivables/OrganicHits.h"
#include "drivables/RunOverPush.h"
#include "dynamics/RaceCycle.h"
#include "drivables/RaceWeapons.h"
#include "drivables/RaceDynamite.h"
#include "drivables/RaceCorridor.h"
#include "drivables/Traffic.h"
#include "drivables/Encounters.h"
#include "drivables/RiderBrain.h"
#include "drivables/MountedTravellers.h"
#include "drivables/TravellerLedger.h"
#include "drivables/JourneyLedger.h"
#include "drivables/RiderJourneys.h"
#include "drivables/DriveBy.h"
#include "drivables/InsaneMode.h"
#include "drivables/RideMischief.h"
#include "drivables/SeatFire.h"
#include "drivables/SeatedCorpse.h"
#include "drivables/ConfigMenu.h"
#include "drivables/EngineUI.h"
#include "drivables/HeadlightPolicy.h"
#include "drivables/RearLampPolicy.h"
#include "drivables/RearLights.h"
#include "drivables/DoorAnimation.h"
#include "drivables/DoorDamage.h"
#include "drivables/DoorCrash.h"
#include "drivables/BonnetDamage.h"
#include "drivables/BonnetDebris.h"
#include "drivables/Bumpers.h"
#include "drivables/BumperContacts.h"
#include "drivables/HullStrikes.h"
#include "drivables/TrackedRollTrace.h"
#include "drivables/BodyDeformation.h"
#include "drivables/PlaneDamage.h"
#include "drivables/Boots.h"
#include "drivables/BootAccess.h"
#include "drivables/BonnetFlight.h"
#include "drivables/BonnetProfiles.h"
#include "drivables/BonnetShotGate.h"
#include "drivables/VehicleGlass.h"
#include "drivables/VehicleDamageFx.h"
#include "drivables/Boarding.h"
#include "drivables/VehicleWater.h"
#include "drivables/VehicleWaterRuntime.h"
#include "drivables/HornReactions.h"
#include "drivables/Siren.h"
#include "drivables/Repulsor.h"
#include "drivables/TractorBeam.h"
#include "drivables/SaucerFx.h"
#include "drivables/Balloon.h"
#include "drivables/HangGlider.h"
#include "drivables/BoostFx.h"
#include "drivables/HordePickups.h"
#include "drivables/HordeBoundary.h"
#include "drivables/BeamStation.h"
#include "drivables/VehicleDamageVisuals.h"
#include "drivables/LivingMount.h"
#include "drivables/AiMountReins.h"
#include "drivables/RideBoarding.h"
#include "drivables/HorseAppearance.h"
#include "drivables/HorseCoat.h"
#include "drivables/HorseCoatCache.h"
#include "drivables/HorseCommandMenu.h"
#include "drivables/HorseOwnership.h"
#include "drivables/HorseTakeover.h"
#include "drivables/WildHorses.h"
#include "drivables/VehicleAccess.h"
#include "drivables/VehicleGarage.h"
#include "drivables/VehicleRemoval.h"
#include "drivables/VehicleReference.h"
#include "src/MountStrike.h"
#include "drivables/ScrapyardCrusher.h"
#include "drivables/ScrapyardCrusherTally.h"
#include "drivables/VehicleAwards.h"
#include "drivables/AwardNotification.h"
#include "drivables/WorldDistribution.h"
#include "drivables/ArenaLights.h"
#include "drivables/DeckSpinRuntime.h"
#include "drivables/DeckGrabRuntime.h"
#include "drivables/BuriedHighwayman.h"
#include "drivables/IndustrialDiscovery.h"
#include "drivables/IndustrialControls.h"
#include "camera/CameraHeading.h"
#include "drivables/BucketLoader.h"
#include "drivables/CoveredVehicle.h"
#include "drivables/PrimmDeathCar.h"
#include "drivables/RaceRewards.h"
#include "drivables/TrafficGates.h"
#include "drivables/HuntSquads.h"
#include "drivables/WorldSites.h"
#include "drivables/TrafficLeftovers.h"
#include "drivables/TrafficEvents.h"
#include "drivables/RideAssault.h"
#include "drivables/ArenaVehicleAccess.h"
#include "drivables/WorldDistributionPolicy.h"
#include "drivables/VehicleAccessSavePolicy.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <map>
#include <tuple>
#include <type_traits>
#include <new>
#include <set>
#include <algorithm>
#include <intrin.h>
#include <float.h>
#include <cstddef>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include "drivables/CoreState.h"
#include "drivables/EasyBikes.h"
#include "drivables/RolloverPoseAccess.h"
#include "drivables/VehiclePoseDiagnostics.h"
#include "drivables/RideTransitionAccess.h"
#include "drivables/CombatSurrogatePolicy.h"
#include "drivables/ParkedVehicles.h"
#include "drivables/HavokPhysics.h"
#include "drivables/CycleAnim.h"
#include "drivables/DeckAnim.h"
#include "drivables/RiderAnim.h"
#include "drivables/SeatNodeEpoch.h"
#include "drivables/HorseMount.h"
#include "drivables/HorseBoarding.h"
#include "drivables/HorseJogLanding.h"
#include "drivables/HorseMotion.h"
#include "drivables/HorseMovingCare.h"
#include "drivables/HorseHoofContact.h"
#include "drivables/HorseInertia.h"
#include "drivables/HorseAnimClock.h"
#include "drivables/HorseAnimTrace.h"
#include "drivables/HorseCrap.h"
#include "drivables/HorseDroppings.h"
#include "drivables/HorseReactions.h"
#include "drivables/HorseVoice.h"
#include "drivables/HorsePresence.h"
#include "drivables/HorseCamp.h"
#include "drivables/HorseStandingGround.h"
#include "drivables/HorseLantern.h"
#include "drivables/HungParts.h"
#include "drivables/KitHorn.h"
#include "drivables/KitFits.h"
#include "drivables/KitShop.h"
#include "drivables/GarageManage.h"
#include "drivables/CrashMarker.h"
#include "drivables/BombSight.h"
#include "drivables/FlightPathMarker.h"
#include "drivables/CompanionPassenger.h"
#include "drivables/SeatOccupancy.h"
#include "drivables/RideCrews.h"
#include "drivables/CompanionMounts.h"
#include "drivables/CompanionMountCatchup.h"
#include "drivables/CompanionCatchupAccess.h"
#include "drivables/VehicleCombat.h"
#include "drivables/VehicleRecovery.h"
#include "drivables/VehicleDelivery.h"
#include "drivables/PlayerRidePersistence.h"
#include "drivables/DrivingPause.h"
#include "drivables/WorldClock.h"
#include "drivables/DrivingPauseAccess.h"
#include "drivables/HullPersistence.h"
#include "drivables/Tyres.h"
#include "drivables/TyreSparks.h"
#include "drivables/FlatTyreFeel.h"
#include "drivables/ExitClearance.h"
#include "drivables/HullClearance.h"
#include "drivables/BrakeGlow.h"
#include "drivables/AirCombat.h"
#include "drivables/GroundGunnery.h"
#include "drivables/DriveState.h"
#include "drivables/MissileWarning.h"
#include "drivables/HeapWatch.h"
#include "drivables/InboundSlow.h"
#include "drivables/AirChase.h"
#include "drivables/AiUnstick.h"
#include "drivables/HuntRouting.h"
#include "drivables/PatrolRoads.h"
#include "drivables/LaneRuntime.h"
#include "src/TrafficYield.h"
#include "drivables/PuncturedTyre.h"
#include "drivables/MotorcycleContact.h"
#include "drivables/MotorcycleDrama.h"
#include "drivables/MotorcycleDramaFx.h"
#include "drivables/MaterialApi.h"
#include "dynamics/TyreDeformation.h"
#include "dynamics/TruckStance.h"
#include "drivables/DriveCamera.h"
#include "drivables/PoseShadow.h"
#include "drivables/ParkedPose.h"
#include "drivables/RoadsideSafety.h"
#include "drivables/RoadsideSigns.h"
#include "drivables/RoadsideMailbox.h"
#include "drivables/HorseGateTransit.h"
#include "drivables/HorseGateTransitAccess.h"
#include "drivables/RideTravelWatch.h"
#include "drivables/HopperGateTransit.h"
#include "drivables/HopperGateTransitAccess.h"
#include "drivables/HitchingRails.h"
#include "drivables/WorldSupplies.h"
#include "drivables/CoolantLoot.h"

namespace {
	constexpr UInt32 kSettingValue_KnockbackAgilBase = 0x11CE664;
	constexpr UInt32 kSettingValue_KnockbackAgilMult = 0x11CEA6C;
	constexpr UInt32 kSettingValue_KnockbackDamageBase = 0x11CF9C0;
	constexpr UInt32 kSettingValue_KnockbackDamageMult = 0x11CFA20;
	constexpr UInt32 kInventoryWeightQueryFlag = 0x11E0898;
	constexpr UInt32 kRefFlag_InitiallyDisabled = 0x800;
}

//xnvse declares these primitives, but their implementations live in sdk objects this minimal plugin does not link
bool BaseExtraList::HasType(UInt32 type) const
{
	return (m_presenceBitfield[type >> 3] & (1 << (type & 7))) != 0;
}

double ExtraContainerChanges::Data::GetInventoryWeight() const
{
	Data* data = const_cast<Data*>(this);
	data->totalWgCurrent = -1.0f;
	PlayerCharacter* player = PlayerCharacter::GetSingleton();
	if (!player) return -1.0;
	UInt8& queryFlag = *(UInt8*)kInventoryWeightQueryFlag;
	UInt8 previousFlag = queryFlag;
	queryFlag = 1;
	double weight = ThisCall<double>(0x4D0900, data, (UInt8)player->isHardcore);
	queryFlag = previousFlag;
	return weight;
}

bool TESObjectREFR::GetDisabled() const
{
	TESObjectREFR* ref = const_cast<TESObjectREFR*>(this);
	if ((flags & kRefFlag_InitiallyDisabled) && !CdeclCall<bool>(0x5AA680, ref))
		return true;
	return CdeclCall<bool>(0x5AA630, ref);
}

bool Actor::GetIsGhost() const
{
	if (baseProcess && baseProcess->cachedValues)
		return (baseProcess->cachedValues->flags
				   & BaseProcess::CachedValues::kCached_IsGhost)
			!= 0;
	return extraDataList.HasType(kXData_ExtraGhost);
}

float __vectorcall Actor::AdjustPushForce(float baseForce)
{
	float agility = avOwner.GetActorValue(kAVCode_Agility);
	float agilityScale = agility * 10.0f * *(float*)kSettingValue_KnockbackAgilMult
		+ *(float*)kSettingValue_KnockbackAgilBase;
	float forceScale = baseForce * *(float*)kSettingValue_KnockbackDamageMult
		+ copysignf(*(float*)kSettingValue_KnockbackDamageBase, baseForce);
	return forceScale * agilityScale;
}

void Actor::SetWantsWeaponOut(bool wantsWeaponOut)
{
	ThisCall<int>(0x8A6840, this, (UInt8)wantsWeaponOut);
}

//sdk gameobjects.cpp is not linked; preserve jip's playanimgroup call sequence
void Actor::PlayAnimGroup(UInt32 groupID)
{
	AnimData* anim = GetAnimData();
	if (!anim) return;
	UInt32 id = refID, baseID = baseForm ? baseForm->refID : 0;
	std::uintptr_t root = (std::uintptr_t)GetRefNiNode(), animation = (std::uintptr_t)anim;
	auto current = [&]() -> Actor* {
		auto form = Drivables::LookupForm(id);
		if (!form || !form->IsActor()) return nullptr;
		auto actor = (Actor*)form;
		if (actor->IsDeleted() || actor->GetDisabled() || !actor->baseForm || !actor->baseProcess
			|| actor->baseForm->refID != baseID || (std::uintptr_t)actor->GetRefNiNode() != root
			|| (std::uintptr_t)actor->GetAnimData() != animation) return nullptr;
		return actor;
	};
	constexpr UInt32 kModified_Animation = 0x10000000;
	ThisCall<void>(0x84A690, BGSSaveLoadGame::GetSingleton(), this, kModified_Animation, 0);
	UInt16 fullID = ThisCall<UInt16>(Drivables::kAddr_GetGroupIDVariant, this, groupID, 0, 0, anim);
	ThisCall<void>(Drivables::kAddr_AnimDataPlayGroup, anim, (UInt32)fullID, 1, (UInt32)-1, (UInt32)-1);
	auto actor = current();
	if (!actor) return;
	anim = actor->GetAnimData();
	if (anim->animGroupIDs[AnimData::kSequence_Movement] != fullID) return;
	Drivables::QueueAnimAction(actor, kAnimAction_Force_Script_Anim, anim->animSequence[AnimData::kSequence_Movement]);
	if (auto live = current()) live->SetAltered(true);
}

float s_moveAwayDistance = 300.0F;

__declspec(naked) BackUpPackage* Actor::AddBackUpPackage(TESObjectREFR* targetRef,
	TESObjectCELL* targetCell, UInt32 flags)
{
	__asm
		{
		push	ebp
		mov		ebp, esp
		push	ecx
		push	ecx
		push	0
		mov		eax, [ecx+0x108]
		cmp		eax, 3
		jz		done
		cmp		eax, 5
		jz		done
		mov		ecx, [ecx+0x68]
		test	ecx, ecx
		jz		done
		cmp		byte ptr [ecx+0x28], 0
		jnz		done
		mov		[ebp-8], ecx
		mov		eax, [ecx]
		call	dword ptr [eax+0x27C]
		test	eax, eax
		jz		noPackage
		cmp		byte ptr [eax+0x20], 0x1A
		jz		done
	noPackage:
		push	0x8C
		CALL_EAX(0x401000)
		add		esp, 4
		test	eax, eax
		jz		done
		mov		ecx, eax
		CALL_EAX(0x9ED030)
		mov		[ebp-0xC], eax
		push	dword ptr [ebp+8]
		push	dword ptr [ebp+0xC]
		push	dword ptr [ebp-4]
		mov		ecx, eax
		CALL_EAX(0x9ED0D0)
		mov		ecx, [ebp-0xC]
		cmp		dword ptr [ebp+0xC], 0
		jnz		haveCell
		mov		eax, [ebp+8]
		mov		edx, [eax+0x30]
		mov		[ecx+0x80], edx
		mov		edx, [eax+0x34]
		mov		[ecx+0x84], edx
		mov		edx, [eax+0x38]
		mov		[ecx+0x88], edx
	haveCell:
		mov		dword ptr [ecx+0x18], 0x30
		mov		eax, [ebp+0x10]
		or		dword ptr [ecx+0x1C], eax
		mov		ecx, [ebp-8]
		mov		eax, [ecx]
		call	dword ptr [eax+0x28]
		push	1
		push	1
		push	dword ptr [ebp-0xC]
		mov		ecx, [ebp-4]
		mov		eax, [ecx]
		call	dword ptr [eax+0x2F4]
	done:
		mov		s_moveAwayDistance, 0x43960000
		mov		eax, [ebp-0xC]
		leave
		retn	0xC
		}
}

namespace Drivables {
	constexpr float kTumbleDamageBudgetFraction = 0.45f;
	constexpr UInt32 kAddr_MoveToInternal = 0x5CCB20; //cdecl (ref, target, dx, dy, dz)
	constexpr UInt32 kAddr_LookupFormByID = 0x4839C0; //cdecl, bare retn
	static NiAVObject* __fastcall CreatureLoad3DHook(Actor* actor, void* edx, bool backgroundLoad);
	constexpr UInt32 kRetAddr_EngineMoveCall = 0x886E5C; //after the call edx at 0x886E5A in the actor movement update
	constexpr UInt32 kVtbl_BSFadeNode = 0x10A8F90;
	constexpr UInt32 kIntfcMgrOff_CrosshairRef = 0xFC;
	//player teleport = full Cmd_SetPos worker sequence (0x5C0740): position field, charCtrl warp, node sync
	constexpr UInt32 kAddr_CharCtrlWarp = 0x5620E0; //thiscall(charCtrl, NiVector3*), realigned frame
	constexpr UInt32 kAddr_CharCtrlSkipWarp = 0x5C0860; //thiscall(charCtrl), true = hkState 4, don't warp
	constexpr UInt32 kAddr_ResetSim = 0xC6BD00; //cdecl(node, flag), bhkNPCCollisionObject::ResetSim
	constexpr UInt32 kAddr_HUDMainMenu = 0x11D96C0;
	constexpr UInt32 kAddr_TileSetFloat = 0xA012D0; //thiscall(tile, traitID, float, bool)
	constexpr UInt32 kAddr_TraitNameToID = 0xA01860; //cdecl(name)
	constexpr UInt32 kTileValue_visible = 0xFA3;
	constexpr UInt32 kAddr_BSWin32Audio = 0x11F6D98;
	constexpr UInt32 kAddr_SoundSetPosition = 0xAD8B60;

	constexpr UInt32 kAddr_CharCtrlState = 0x5C0880; //thiscall(cc), 5 = in water
	constexpr UInt32 kFormID_HighwaymanBaseLow = 0x00000B03;
	constexpr UInt32 kAddr_QueueUIMessage = 0x7052F0; //cdecl(text, icon, iconPath, sound, time, u8)
	//thiscall(cc, NiVector3* dispGameUnits, float seconds): stores push at cc+0x500 (hk,
	//scaled by flt_1267BCC) + duration +0x524, replace-if-larger; the state machine ADDS
	//it to the walked velocity every frame at 0xC6D5C0 - the engine's own push channel
	typedef void(__cdecl* MoveToFn)(TESObjectREFR*, TESObjectREFR*, float, float, float);
	typedef bool(__thiscall* RootMotionFn)(UInt8*, NiVector3*, Actor*, UInt32, UInt32);
	typedef double(__thiscall* CameraRiderPrepareFn)(PlayerCharacter*);
	typedef int(__thiscall* CameraUpdateFn)(void*, void*);

	static const SetLocationFn SetLocation = (SetLocationFn)kAddr_SetLocationOnReference;
	bool HorsePettingActive(UInt32 refID);
	const SetAngleFn SetAngleZ = (SetAngleFn)kAddr_SetAngleOnReference;
	const LookupFormFn LookupForm = (LookupFormFn)kAddr_LookupFormByID;
	const MoveToFn MoveToRefRaw = (MoveToFn)kAddr_MoveToInternal;

	//the grip scale is applied where the envelope is resolved, not baked into the
	//config, so the authored value survives and always matches its own lateralGripScale
	static float LateralGripScale(const Config& c)
	{
		return DrivingDynamics::Clamp(c.lateralGripScale, 0.5f, 1.5f);
	}

	Config s_cfgGlobal;

	VehicleSessionState s_playerSession;
	VehicleSessionState s_aiSessions[kMaxAiSessions];
	UInt32 s_aiSessionCap = kMaxAiSessions;
	thread_local VehicleSessionState* s_cur = &s_playerSession;
	static bool s_prevExitKey = false, s_prevSpawnKey = false;
	static UInt8 s_savedControlFlags = 0;
	NiVector3 s_savedPlayerRotation = {};
	bool s_savedPlayerRotationValid = false;
	bool s_dbDrawn = false; //drive-by drawn mode, suspends the enforced driver holster

	//every registered vehicle whose Move virtual runs, regardless of gate or thread
	volatile UInt32 s_liveVehicles[16] = {};
	static volatile UInt32 s_liveVehicleIdx = 0;

	static void RecordLiveVehicle(UInt32 refID)
	{
		if (!refID) return;
		for (int i = 0; i < 16; i++)
			if (s_liveVehicles[i] == refID) return;
		s_liveVehicles[(UInt32)InterlockedIncrement((volatile LONG*)&s_liveVehicleIdx) & 15] = refID;
	}

	static float s_simDbgTimer = 0;
	//idle, low and high engine layers mix with road, wind, squeal and dirt loops
	//volumes use dB attenuation while pitch percentages glide per frame
	static bool s_landingGearKeyPrev = false;
	static void StopMissileFlights();
	static float s_dbgZ[4] = {};

	//carrier and presentation state. velocities are m/s (70 units/m), spring lengths game units
	void ResetTandemPresentation(float groundZ)
	{
		SuspensionSprings::ResetTandem(s_cur->springs, s_cur->contacts, s_cfg, groundZ);
	}
	constexpr UInt32 kCarDismountAudioPhase = RideTransition::kCarDismountAudioPhase;

	//runs after every device poll while the player walks up to a horse: forward is
	//held down for him, the run key too when he always runs so the walk clip plays,
	//and the other movement keys are dropped so nothing fights the approach
	void InjectMountApproachInput(UInt8* base)
	{
		HorseJogLanding::Inject((OSInputGlobals*)base);
		InjectHorsePettingInput((OSInputGlobals*)base);
		HorseLead::InjectInput((OSInputGlobals*)base);
		CowboyLasso::InjectInput((OSInputGlobals*)base);
		BootAccess::InjectInput((OSInputGlobals*)base);
		WingsuitRuntime::CaptureInput((OSInputGlobals*)base);
		ChuteInput::Capture((OSInputGlobals*)base);
		RideTransition::InjectApproachInput((OSInputGlobals*)base);
	}

	static bool s_prevJumpKey = false;
	static float s_kerbClimbCooldown = 0;
	static bool s_prevResetKey = false;
	static UInt32 s_dbgMiss = 0;
	float s_dbgSuspImpZ = 0, s_dbgSuspTx = 0, s_dbgSuspTy = 0;
#define s_dbgPlusMax (BodyHeaveRuntime::diagnostics.penetrationMax)
#define s_dbgBodyConstraint (BodyHeaveRuntime::diagnostics.constraints)
#define s_dbgBodyTarget (BodyHeaveRuntime::diagnostics.target)
#define s_dbgBodySettled (BodyHeaveRuntime::diagnostics.settled)
	static bool s_fxLogged = false;
	//the visual body is a real mass on the springs

	void ReleaseSlowmo()
	{
		JumpSlowMotion::Release(s_cur->jumpSlowMotion, s_cfg);
	}
	static float s_sprungVisBlend = 0;
	static float s_mountSettle = 0; //seconds after entry where mount transients are not crashes
	float s_impactShakeMult = 0, s_impactShakeTime = 0, s_impactShakeDuration = 0;
	float s_impactShakePitch = 0, s_impactShakeRoll = 0;
	bool s_impactShakeApplied = false;
	float s_dbgTripScore = 0;
	float s_savedChaseMax = 0, s_savedVanityMin = 0;
	float s_savedShoulderX = 0, s_savedShoulderZ = 0;
	bool s_camPinned = false;
	static UInt32 s_dbgWall = 0, s_dbgWallActorReject = 0, s_dbgRampReject = 0, s_dbgAssist = 0;
	float s_dbgGndStep = 0; //largest enveloped ground move in a telemetry window
	UInt32 s_dbgRealityCuts = 0;
	UInt32 s_dbgZCaps = 0, s_dbgAirTethers = 0;
	static float s_dbgPushXY = 0, s_dbgPushZ = 0;
	UInt32 s_dbgRoadPost = 0;
	UInt32 s_dbgLandCapture = 0;
	float s_dbgRoadPlane = 0, s_dbgRoadGap = 0;
	UInt32 s_dbgRoadGapFrames = 0;
	float s_dbgAirUp = 1.0f, s_dbgAirGap = 0, s_dbgAirContactGap = 0;
	UInt32 s_dbgAirChassis = 0;
	float s_dbgRailAmp = 0;
	UInt32 s_dbgRailFrames = 0;

	using ContactPatch = DrivingDynamics::ContactPatch;

	bool s_prevLightKey = false;
	static UInt32 s_lastHealthQ = 4;

	RecentHit s_recentHits[16];
	UInt32 s_recentHitCount = 0;

	//movement|fight|rollover|sneak, look/pov/pipboy stay player-owned
	constexpr UInt8 kDrivingControlMask = 0x69;
	constexpr UInt8 kLegacyDrivingControlMask = 0x6D;
	//a ride that captures input leaves movement free so combat still reaches the rider, it holds sneak only
	constexpr UInt8 kExposedRideControlMask = PlayerCharacter::kControlFlag_Sneak;

	//the player sits sealed in a closed ground cab as the live target, decided at mount
	static bool s_playerCabSeat = false;

	static bool CapturesPlayerInput(const Config& c) { return CapturesRideInput(c) || s_playerCabSeat; }

	static UInt8 RideControlMask(const Config& c) { return CapturesPlayerInput(c) ? kExposedRideControlMask : kDrivingControlMask; }

	//external locks as they stand with the ride's own sneak hold put back, 0x5A03D0 reads player+0x680
	static UInt8 ExternalControlFlags()
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc) return s_savedControlFlags;
		return (pc->pcControlFlags & ~kExposedRideControlMask) | (s_savedControlFlags & kExposedRideControlMask);
	}

	static UInt32 s_mainThreadId = 0;

	static bhkCharacterController* __fastcall CreatureMoveHook(Actor* actor, void*, float dt, NiVector3* delta, UInt32 flags);
	static char __fastcall CreatureActivateHook(TESForm* creaForm, void*, TESObjectREFR* target, TESObjectREFR* activator, UInt8 arg3, TESForm* arg4, UInt32 arg5);
	static void BeginMount(TESObjectREFR* veh, bool atDoor = false, bool prepared = false);
	void SuspendHorseFollowForWhistle(UInt32 refID);
	void ReleaseHorseWaitForInteraction(UInt32 refID);
	static char __fastcall ContainerActivateHook(TESForm* contForm, void*, TESObjectREFR* target, TESObjectREFR* activator, UInt8 arg3, TESForm* arg4, UInt32 arg5);
	static char __fastcall ActivatorActivateHook(TESForm* actiForm, void*, TESObjectREFR* target, TESObjectREFR* activator, UInt8 arg3, TESForm* arg4, UInt32 arg5);
	static char __fastcall NpcActivateHook(TESForm* npcForm, void*, TESObjectREFR* target, TESObjectREFR* activator, UInt8 arg3, TESForm* arg4, UInt32 arg5);

	bool WheelClearancePlayerTelemetry() { return s_cur == &s_playerSession; }

	static SceneQueries::Context CurrentSceneQueryContext()
	{
		return {s_hkBody, DrivablesFrame(), IsWorkerVehicleBase, NiVector3(0, 0, 1),
			LooseBodies::SeeThrough};
	}

	//the session of the craft the player flies, or of the ai craft it rides in as a passenger
	static const VehicleSessionState* PlayerFlight()
	{
		if (s_playerSession.driving && s_playerSession.driveActive) return &s_playerSession;
		const VehicleSessionState* ride = SessionForVehicle(PlayerSeat::Vehicle());
		return ride && IsAiBank(ride) && ride->driving && ride->aiDriving ? ride : nullptr;
	}

	bool LoadedAreaFlightFix::ReadOwnedFlight(Flight& flight)
	{
		if (GetCurrentThreadId() != s_mainThreadId) return false;
		const auto* bank = PlayerFlight();
		if (!(bank && bank->vehRefID && bank->hkWorldObj
				&& (bank->hkLive || bank->hkFollowLive)
				&& (bank->flightAuthority || (bank->cfg.fixedWing && bank->hkLive)))) return false;
		flight = {bank->vehRefID, (bhkRigidBody*)bank->hkWorldObj, bank->cfg.fixedWing != 0};
		return true;
	}

	static SoundPlayback::Source CurrentSoundSource();

	void PlayOneShotVol(const char* file, float vol, const NiVector3* at)
	{
		SoundPlayback::PlayOneShotVol(CurrentSoundSource(), file, vol, at);
	}

	static void PlayOneShot(const char* file) { PlayOneShotVol(file, 1.0f); }

	static VehicleAudio::PostLoadFade s_loadAudioFade;
	float PlayerLoadAudioGain() { return s_loadAudioFade.gain; }

	static SoundPlayback::Source CurrentSoundSource()
	{
		return {s_cur->vehRefID, s_cur->aiDriving, s_cur->driving, s_cur->passiveMotion,
			s_cur->audio.bankGain, s_loadAudioFade.gain, s_cur == &s_playerSession};
	}

	void SetLoopVolDb(SoundHandle& h, float db)
	{
		SoundPlayback::SetLoopVolDb(CurrentSoundSource(), h, db);
	}
	void SetLoopPitchPct(SoundHandle& h, float pct)
	{
		SoundPlayback::SetLoopPitchPct(h, pct);
	}

	float Approach(float cur, float target, float rate, float dt)
	{
		float t = rate * dt;
		if (t > 1.0f) t = 1.0f;
		return cur + (target - cur) * t;
	}
	float Remap(float v, float inA, float inB, float outA, float outB)
	{
		float t = (v - inA) / (inB - inA);
		if (t < 0) t = 0;
		else if (t > 1.0f) t = 1.0f;
		return outA + (outB - outA) * t;
	}
	float WrapDegrees(float angle)
	{
		angle = fmodf(angle, 360.0f);
		if (angle > 180.0f) angle -= 360.0f;
		else if (angle < -180.0f) angle += 360.0f;
		return angle;
	}
	void QueueCollisionDamage(float speed, bool tumble, float energyKJ)
	{
		//the rigid shell never routes through the car consequence system, contact is
		//braking and ordinary physics
		if (s_cur->flightAuthority) return;
		if (speed <= s_fCollVel) return;
		s_fCollVel = speed;
		s_fCollTumble = tumble;
		s_fCollEnergyKJ = energyKJ;
	}
	static void SetPlayerCulled(PlayerCharacter* pc, bool culled);

	//any exposed rider comes off, a skateboard, a unicycle or a wheelchair as much as a bike, a hover bike absorbs it
	//and a horse has its own falls
	static bool AiThrowsRider(const Config& config)
	{
		return HasExposedRider(config) && !config.hoverBike && !config.livingMount;
	}

	static bool HoverBikeAbsorbsImpact()
	{
		return UsesHoverBikeThrusters(s_cfg) && s_engineOn && s_cur->flightAuthority;
	}

	static bool PulseImpactBlur(TESObjectREFR* veh, float strength)
	{
		if (strength < 0.25f) return true;
		if (!CameraMotionPolicy::AllowsImpactBlur(s_cfg.cameraMotion,
				s_cfg.cameraImpactEffectsEnabled)) return true;
		if (TESForm* imod = LookupForm(0x166)) {
			Actor* actor = veh && veh->IsActor() ? (Actor*)veh : nullptr;
			const auto continuation = RideContinuation::Capture(actor);
			const auto playerContinuation = RideContinuation::CapturePlayer(veh);
			const auto profiles = VehicleProfiles::LifetimeGeneration();
			const auto phase = s_mountPhase;
			const bool coast = s_bailoutCoastPending.active;
			const auto proxy = s_hkProxyID, follower = s_hkFollowID;
			const auto body = s_hkBody;
			const auto root = s_hkRoot;
			const auto worldObj = s_hkWorldObj;
			const auto proxyRef = s_hkRef;
			//0x5299a0: cdecl(imod, strength, target); xnvse dispatches onapplyimod inside it
			void* applied = CdeclCall<void*>(0x5299A0, imod, strength, nullptr);
			if (playerContinuation.selected) {
				if (!RideContinuation::CurrentPlayer(playerContinuation)) return false;
				if (actor && (actor->baseProcess != continuation.process || (continuation.animation && (!continuation.process || actor->baseProcess->GetAnimData() != continuation.animation)))) return false;
			} else if (!RideContinuation::Current(continuation)) return false;
			if (VehicleProfiles::LifetimeGeneration() != profiles
				|| s_mountPhase != phase || s_bailoutCoastPending.active != coast
				|| s_hkProxyID != proxy || s_hkFollowID != follower
				|| s_hkBody != body || s_hkRoot != root
				|| s_hkWorldObj != worldObj || s_hkRef != proxyRef) return false;
			if (body) {
				UInt8* currentWorldObj = nullptr;
				NiAVObject* currentRoot = nullptr;
				TESObjectREFR* currentRef = nullptr;
				if (HkResolveBodyByID(proxy, &currentWorldObj, &currentRoot, &currentRef) != body
					|| currentWorldObj != worldObj || currentRoot != root
					|| currentRef != proxyRef) return false;
			}
			Log("evt: IMPACT blur %.2f applied %d", strength, applied ? 1 : 0);
		}
		return true;
	}

	static bool RespondToDrivingImpact(TESObjectREFR* veh, float strength)
	{
		if (s_cur->passiveMotion) return true;
		if (s_aiDriving) {
			if (strength >= 0.25f && DrivingDynamics::Finite(strength) && AiThrowsRider(s_cfg)) s_impactBailoutPending = true;
			return true;
		}
		ReleaseSlowmo();
		if (s_mountSettle > 0 || !DrivingDynamics::Finite(strength)) return true;
		bool absorbed = HoverBikeAbsorbsImpact();
		bool eject = EasyBikes::Thrown(strength) && HasExposedRider(s_cfg) && !absorbed;
		float visual = strength * s_cfg.impactBlur;
		if (!DrivingDynamics::Finite(visual) || visual < 0) visual = 0;
		if (visual > 1.0f) visual = 1.0f;
		if (!eject && visual < 0.25f) return true;
		if (!HavokBody::PermitPhysicalRolloverBlur(s_hkRollover)) return true;
		//decide consequences before native feedback; its return value is not a crash test
		if (eject) s_impactBailoutPending = true;
		else if (absorbed && strength >= 0.25f)
			Log("hoverbike: absorbed impact %.2f, rider retained", strength);
		return PulseImpactBlur(veh, visual);
	}

	void PlayRandomFromFolder(const char* folder, float vol, const NiVector3* at)
	{
		SoundPlayback::PlayRandomFromFolder(CurrentSoundSource(), folder, vol, at);
	}

	//per-vehicle slot, a trailing backslash means a folder of random variants
	//world events stay at their initial position; moving mechanisms use the attached route

	void PlayVehicleSound(const char* path, float vol)
	{
		SoundPlayback::PlayVehicleSound(CurrentSoundSource(), path, vol);
	}

	void PlayAttachedVehicleSound(const char* path, float vol)
	{
		SoundPlayback::PlayAttachedVehicleSound(CurrentSoundSource(), path, vol);
	}
	void PlayAttachedVehicleSoundFixedPitch(const char* path, float vol)
	{
		SoundPlayback::PlayAttachedVehicleSound(CurrentSoundSource(), path, vol, false);
	}

	void PlayerMessage(const char* msg)
	{
		((void(__cdecl*)(const char*, UInt32, const char*, const char*, float, UInt8))kAddr_QueueUIMessage)(msg, 0,
			"Interface\\Icons\\Message Icons\\glow_message_vaultboy_neutral.dds", nullptr, 2.5f, 0);
	}

	//feedback about the current bank's ride, an ai pass runs headless so only the
	//player's own ride reaches the hud. a message about an ai ride the player
	//commanded goes through PlayerMessage
	void CornerMessage(const char* msg)
	{
		if (IsAiBank(s_cur)) return;
		PlayerMessage(msg);
	}

	static void ShowVehicleName(TESObjectREFR* veh)
	{
		const char* name = s_cfg.livingMount
			? HorseOwnership::DisplayName(veh)
			: veh && veh->baseForm ? FormFullName(veh->baseForm)
								   : nullptr;
		if (!name || !*name) {
			const char* action = strchr(s_cfg.promptText, ' ');
			name = action && action[1] ? action + 1 : nullptr;
		}
		Showtime::Mounted(veh, s_cfg, name);
	}

	static float VehicleHealthPct(TESObjectREFR* veh);

	namespace DashboardAccess {
		float Fuel(UInt32 refID, const Config& config) { return Persist(refID, config).fuel; }
		UInt32 Tier(UInt32 refID, const Config& config) { return Persist(refID, config).tier; }
		float HealthPercent(TESObjectREFR* vehicle) { return VehicleHealthPct(vehicle); }
		float GroundAltitude(TESObjectREFR* veh)
		{
			float altitude = -1.0f;
			//parked or fresh from a load the shell has no datum yet
			UInt32 hudFi = VehicleFilterInfo(veh, 37);
			float hudGz = 0;
			if (ProbeGround(veh->position.x, veh->position.y,
					veh->position.z + 60.0f, hudFi, &hudGz,
					nullptr, nullptr, veh, nullptr)
				&& std::isfinite(hudGz)
				&& std::isfinite(veh->position.z))
				altitude = (std::max)(0.0f, (veh->position.z - hudGz) / 70.0f);
			return altitude;
		}
	}

	static void ResetClusterState()
	{
		if (s_cur == &s_playerSession) DashboardRuntime::Reset();
	}

	UInt8* HudRootTile()
	{
		UInt8* hud = *(UInt8**)0x11D96C0; //HUDMainMenu singleton, Menu::tile at +0x04
		return hud ? *(UInt8**)(hud + 4) : nullptr;
	}

	UInt8* HudTileChild(UInt8* tile, const char* name)
	{
		if (!tile) return nullptr;
		for (UInt8* n = *(UInt8**)(tile + 4); n; n = *(UInt8**)n) {
			UInt8* child = *(UInt8**)(n + 8);
			if (child) {
				const char* cn = *(const char**)(child + 0x20);
				if (cn && !_stricmp(cn, name)) return child;
			}
		}
		return nullptr;
	}

	void TileFloat(UInt8* tile, const char* trait, float v)
	{
		if (!tile) return;
		UInt32 id = ((UInt32(__cdecl*)(const char*, UInt32))0xA00940)(trait, 0xFFFFFFFF);
		((void(__thiscall*)(UInt8*, UInt32, float, bool))0xA012D0)(tile, id, v, true);
	}

	void TileFloat(UInt8* tile, UInt32 trait, float v)
	{
		if (tile) ((void(__thiscall*)(UInt8*, UInt32, float, bool))kAddr_TileSetFloat)(tile, trait, v, true);
	}

	//read-only, kTileTraitMissing when no xml or caller has registered the name
	UInt32 TileTraitID(const char* trait)
	{
		return ((UInt32(__cdecl*)(const char*))kAddr_TraitNameToID)(trait);
	}

	bool TileGetFloat(UInt8* tile, UInt32 trait, float& out)
	{
		if (!tile || trait == kTileTraitMissing) return false;
		Tile::Value* value = ((Tile::Value * (__thiscall*)(UInt8*, UInt32))0xA00F30)(tile, trait);
		if (!value) return false;
		out = value->num;
		return true;
	}

	void TileString(UInt8* tile, const char* trait, const char* s)
	{
		if (!tile) return;
		UInt32 id = ((UInt32(__cdecl*)(const char*, UInt32))0xA00940)(trait, 0xFFFFFFFF);
		((void(__thiscall*)(UInt8*, UInt32, const char*, bool))0xA01350)(tile, id, s, true);
	}

	static void BeginHorseStamina(Actor* horse, bool playerRide)
	{
		HorseStaminaRuntime::Begin(s_livingMountStamina, horse, s_cfg, playerRide, s_vehRefID);
	}

	static void RememberHorseStaminaRest(Actor* horse)
	{
		HorseStaminaRuntime::Remember(horse, s_cfg, s_livingMountStamina, !s_aiDriving);
	}

	static float RestingHorseStaminaNow(Actor* horse, float* restCredit = nullptr, const Config* profile = nullptr)
	{
		return HorseStaminaRuntime::Resting(horse, profile ? *profile : s_cfg, restCredit);
	}

	static float RestoreHorseFeedStamina(Actor* horse, float amount)
	{
		return HorseStaminaRuntime::Feed(horse, amount, s_cfg);
	}

	static HorseStamina::Output UpdateHorseStamina(LivingMount::Input& command,
		bool grounded, bool swimming, bool actionLocked, bool panic, float dt, bool playerRide, float loadDrain)
	{
		float drainScale = playerRide ? loadDrain * HorseTetherRest::StepRiding(s_vehRefID, dt) : 1.0f;
		HorseStaminaRuntime::Frame frame = {s_vehRefID, s_cur->planarMotion.speed, dt,
			grounded, swimming, actionLocked, panic, playerRide,
			s_cur->rideSource == kRide_Race, s_cfgGlobal.horseGaitLadder,
			s_cfgGlobal.horseRecoverySounds, PlayAttachedVehicleSound, drainScale};
		return HorseStaminaRuntime::Update(s_livingMountStamina, command,
			s_livingMountGait, s_cfg, frame);
	}

	UInt32 SiblingFormID(TESObjectREFR* veh, UInt32 lowID);

	namespace VehicleInteractionAccess {
		bool NpcDrivesVehicle(UInt32 vehicleID)
		{
			VehicleSessionState* bank = SessionForVehicle(vehicleID);
			return bank && IsAiBank(bank) && bank->driving && bank->aiNpc.RefID();
		}
		bool Lent(UInt32 vehicleID)
		{
			VehicleSessionState* bank = SessionForVehicle(vehicleID);
			return bank && IsAiBank(bank) && bank->lent;
		}
		bool LentAt(unsigned slot) { return s_aiSessions[slot].lent; }
		bool AiRideHandsOver(UInt32 vehicleID)
		{
			VehicleSessionState* bank = SessionForVehicle(vehicleID);
			return bank && AiRideEnd::HandsOver({IsAiBank(bank) && bank->driving, bank->aiNpc.RefID() != 0, bank->rideSource == kRide_Companion, bank->rideSource == kRide_Race});
		}
		UInt32 ActiveRiderAt(unsigned slot)
		{
			return s_aiSessions[slot].driving ? s_aiSessions[slot].aiNpc.RefID() : 0;
		}
		UInt32 RiderAt(unsigned slot) { return s_aiSessions[slot].aiNpc.RefID(); }
		UInt32 VehicleAt(unsigned slot) { return s_aiSessions[slot].vehRefID; }
		bool PlayerRideBlocksPrompt()
		{
			return s_playerSession.driving || s_playerSession.transition.phase || PlayerSeat::Rides();
		}
		void QueueProximityRob(unsigned slot, UInt32 riderID)
		{
			VehicleSessionState& bank = s_aiSessions[slot];
			if (!bank.aiHandoverMountID) {
				bank.aiHandoverMountID = bank.vehRefID;
				bank.aiHandoverRob = true;
				Log("rob: proximity activate rider %08X of %08X", riderID, bank.vehRefID);
			}
		}
	}

	namespace DrivingHudAccess {
		bool Driving() { return s_playerSession.driving; }
		//aircraft keep the map on the pip-boy control, every other ride opens the native pip-boy
		bool FlyingVehicle()
		{
			return s_playerSession.driving
				&& (s_playerSession.cfg.fixedWing || IsVtolAircraft(s_playerSession.cfg));
		}
		bool ChartVehicle()
		{
			return FlyingVehicle() || (s_playerSession.driving && s_playerSession.cfg.tracked != 0);
		}
		UInt32 VehicleID() { return s_playerSession.vehRefID; }
		bool BicycleMovementOwned()
		{
			const VehicleSessionState& player = s_playerSession;
			return player.driving && player.driveActive && player.cfg.bicycle
				&& !player.cfg.motorcycle && !player.cfg.livingMount
				&& !(s_savedControlFlags & PlayerCharacter::kControlFlag_Movement);
		}
		bool PassengerSeated() { return PlayerSeat::Vehicle() != 0; }
	}

	namespace PipBoyRideAccess {
		bool PlayerSeated() { return s_playerSession.driving; }
		bool Enabled() { return s_cfgGlobal.seatedPipBoyInstant != 0; }
	}

	static unsigned s_cycleAPGeneration = 0;
	static unsigned s_playerRideGeneration = 0;

	RideContinuation::Token RideContinuation::Capture(Actor* actor, AnimData* animation,
		bool firstPerson)
	{
		Token token;
		token.bank = s_cur;
		token.generation = s_cycleAPGeneration;
		token.vehicleID = s_vehRefID;
		token.vehicle = token.vehicleID ? ResolveVehicleRef(token.vehicleID) : nullptr;
		token.driving = s_driving;
		token.active = s_driveActive;
		token.actor = actor;
		token.actorID = actor ? actor->refID : 0;
		token.process = actor ? actor->baseProcess : nullptr;
		token.animation = animation       ? animation
			: actor && actor->baseProcess ? actor->baseProcess->GetAnimData()
										  : nullptr;
		token.firstPerson = firstPerson;
		return token;
	}

	bool RideContinuation::Current(const Token& token)
	{
		if (s_cur != token.bank || s_cycleAPGeneration != token.generation
			|| s_vehRefID != token.vehicleID || s_driving != token.driving
			|| s_driveActive != token.active) return false;
		if (token.vehicleID && ResolveVehicleRef(token.vehicleID) != token.vehicle) return false;
		if (!token.actor) return true;
		if (LookupForm(token.actorID) != token.actor
			|| token.actor->baseProcess != token.process) return false;
		if (!token.animation) return true;
		if (token.firstPerson) {
			PlayerCharacter* player = PlayerCharacter::GetSingleton();
			return player == token.actor && player->animData1stPerson == token.animation;
		}
		return token.process && token.actor->baseProcess->GetAnimData() == token.animation;
	}

	RideContinuation::PlayerToken RideContinuation::CapturePlayer(TESObjectREFR* vehicle)
	{
		return {s_cur == &s_playerSession, s_playerRideGeneration, s_vehRefID,
			vehicle, s_driving, s_driveActive};
	}

	bool RideContinuation::CurrentPlayer(const PlayerToken& token)
	{
		return token.selected && token.vehicle && token.vehicleID
			&& s_cur == &s_playerSession && s_playerRideGeneration == token.generation
			&& s_vehRefID == token.vehicleID && s_driving == token.driving
			&& s_driveActive == token.active && ResolveVehicleRef(token.vehicleID) == token.vehicle;
	}

	float CycleActionPoints()
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || pc->GetDead()) return 0;
		float ap = pc->avOwner.GetActorValue(kAVCode_ActionPoints);
		return std::isfinite(ap) && ap > 0 ? ap : 0;
	}
	bool SpendCycleActionPoints(float cost)
	{
		if (!std::isfinite(cost) || cost <= 0 || CycleActionPoints() < cost) return false;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc) return false;
		unsigned generation = s_cycleAPGeneration;
		pc->DamageActionPoints(cost);
		return generation == s_cycleAPGeneration;
	}

	static void HideDrivingHUD()
	{
		DrivingHUD::Hide(s_cfg);
	}

	static void RestoreDrivingHUD()
	{
		DrivingHUD::Restore();
	}

	static void HideDashboard()
	{
		if (s_cur != &s_playerSession) return;
		DashboardRuntime::Hide();
		BombSight::Hide();
		FlightPathMarker::Hide();
	}

	static void StopBankLoops()
	{
		MotorcycleDramaFx::HideLight();
		SessionAudio::Stop(s_cur->audio, !s_aiDriving);
	}

	static void PlaceBankLoops(const NiVector3& at)
	{
		SessionAudio::Place(s_cur->audio, at);
	}

	namespace PlayerPresentation {
		enum class Owner {
			Player,
			Other
		};

		static void StopAudio(Owner owner, bool audioFade)
		{
			if (owner != Owner::Player) return;
			VehicleHorn::Reset();
			if (audioFade) VehicleAudio::RequestStop();
			else VehicleAudio::HardStop();
			VehicleAudio::ClearSelection();
			VehicleImpact::Teardown();
		}
	}

	static void StopEngineLoop(PlayerPresentation::Owner presentation, bool audioFade = false)
	{
		StopBankLoops();
		s_cur->audio.tyreAudio = TyreAudio::State();
		PlayerPresentation::StopAudio(presentation, audioFade);
		s_engineOn = false;
		s_cur->audio.frame.dismountAudioStarted = false;
		s_engStartTimer = 0;
		s_boostActive = false;
	}

	static void PlayLifecycleSound(const char* path)
	{
		EngineDemand::PlayLifecycleSound(s_cfg, CurrentSoundSource(), path);
	}

	void StartLoopFile(SoundHandle* h, const char* file, float vol)
	{
		SoundPlayback::StartLoopFile(CurrentSoundSource(), h, file, vol);
	}

	void StopLoopHandle(SoundHandle& handle)
	{
		SoundPlayback::StopLoopHandle(!s_cur->aiDriving, handle);
	}

	//the profile mixer is a single instance owned by the player session, the ai pass
	//must read it as absent even while the player's selection is live
	static bool ProfileAudio() { return EngineDemand::ProfileAudio(CurrentSoundSource()); }

	static void StartVehicleLoops()
	{
		EngineDemand::Start(s_cur->engineDemand, s_cur->audio, s_cfg,
			{s_cur->drivetrain.rpm, s_dynamics.engineOmega, s_boostActive}, CurrentSoundSource(), s_cur->wheelSurfaceRuntime.surface);
	}

	static void EngineCut(const char* reason)
	{
		EngineDemand::Cut(s_cur->engineDemand, s_cur->audio, s_cfg,
			{s_cur->drivetrain.rpm, s_dynamics.engineOmega, s_boostActive}, CurrentSoundSource(), reason);
	}

	static void TryIgnite()
	{
		EngineDemand::Ignite(s_cur->engineDemand, s_cur->audio, s_cfg, CurrentSoundSource());
	}

	Actor* ResolveVehicle()
	{
		TESForm* form = ResolveVehicleRef();
		if (!form || !form->IsActor()) return nullptr;
		return (Actor*)form;
	}

	TESObjectREFR* ResolveVehicleRef(UInt32 refID)
	{
		if (!refID) return nullptr;
		TESForm* form = LookupForm(refID);
		if (!form || (!form->IsActor() && form->typeID != kFormType_TESObjectREFR))
			return nullptr;
		return (TESObjectREFR*)form;
	}

	TESObjectREFR* ResolveVehicleRef() { return ResolveVehicleRef(s_vehRefID); }

	//xnvse declares GetCharacterController, but its GameObjects.cpp implementation is not linked by this minimal project
	void QueueAnimAction(Actor* actor, int action, BSAnimGroupSequence* sequence)
	{
		if (!actor || !actor->baseProcess) return;
		if (actor->baseProcess->processLevel) {
			static UInt32 withheld = 0;
			if (!(withheld++ & 0xFF))
				Log("anim action: %d withheld from %08X in process level %u, %u so far", action, actor->refID, actor->baseProcess->processLevel, withheld);
			return;
		}
		ThisCall<void>(kAddr_QueueAnimAction, actor, action, sequence);
	}

	UInt8* GetCharCtrl(Actor* actor)
	{
		UInt8* process = *(UInt8**)((UInt8*)actor + 0x68);
		if (!process || *(process + 0x28) > 1) return nullptr;
		return *(UInt8**)(process + 0x138);
	}

	void ResetFallTime(Actor* actor, UInt8* rawCtrl)
	{
		if (!actor || !rawCtrl) return;
		//matches jip ResetFallTime; clearing the timer without refreshing the height still permits native fall damage
		bhkCharacterController* charCtrl = (bhkCharacterController*)rawCtrl;
		charCtrl->startingHeight = actor->position.z;
		charCtrl->fallTimeElapsed = 0;
	}

	void ResetFallTime(Actor* actor)
	{
		ResetFallTime(actor, GetCharCtrl(actor));
	}

	static UInt32 s_updateFrame = 0;
	UInt32 DrivablesFrame() { return s_updateFrame; }
	float CurrentSessionAudioGain() { return s_cur->audio.bankGain; }
	unsigned CurrentSessionImpactProfile() { return s_cur->cfg.impactProfileIndex; }
	const char* CurrentSessionBodyKnockFolder() { return s_cur->cfg.sndBodyKnock; }
	const char* CurrentSessionChassisCrashFolder() { return s_cur->cfg.sndChassisCrash; }

	void MoveToRef(TESObjectREFR* ref, TESObjectREFR* target,
		float x, float y, float z)
	{
		if (ref && ref->refID == s_playerSession.vehRefID && s_playerSession.cfg.livingMount) {
			HorseTravel::Invalidate();
			HorseObstacleRuntime::Reset();
			HorseImpactAudio::Reset();
		}
		if (ref && target && IsWorkerVehicleBase(ref->baseForm)) {
			float wdx = target->position.x + x - ref->position.x;
			float wdy = target->position.y + y - ref->position.y;
			float wdz = target->position.z + z - ref->position.z;
			if (wdx * wdx + wdy * wdy + wdz * wdz > 500.0f * 500.0f)
				Log("warp: MoveToRef %08X %.0f/%.0f/%.0f -> %.0f/%.0f/%.0f caller %p",
					ref->refID, ref->position.x, ref->position.y, ref->position.z,
					target->position.x + x, target->position.y + y,
					target->position.z + z, _ReturnAddress());
		}
		NiVector3 before;
		before.x = before.y = before.z = 0;
		if (ref) before = ref->position;
		MoveToRefRaw(ref, target, x, y, z);
		SeatNodeEpoch::Begin();
		//the engine moves the ref and its node, a hull's parked body stays behind and would drag the ref back on the next ride
		if (ref && OneBody::IsHull(ref->refID)) {
			float dx = ref->position.x - before.x, dy = ref->position.y - before.y, dz = ref->position.z - before.z;
			if (dx * dx + dy * dy + dz * dz > 50.0f * 50.0f)
				OneBody::Relocate(ref, ref->position, ref->rotation.z + 1.57079633f);
		}
	}

	//a detonation queued from inside the physics step, resolved at a safe point in
	//Update where the pilot can be thrown clear before the hull is destroyed
	static UInt32 s_pendingDetonateRefID = 0;

	static void QueueVehicleDetonation(UInt32 refID)
	{
		if (!s_pendingDetonateRefID) s_pendingDetonateRefID = refID;
	}

	//setpos worker sequence keeps position, controller and render node in sync
	void TeleportActor(Actor* actor, const NiVector3& pos)
	{
		if (actor && actor->refID == s_playerSession.vehRefID && s_playerSession.cfg.livingMount) {
			HorseTravel::Invalidate();
			HorseObstacleRuntime::Reset();
			HorseImpactAudio::Reset();
		}
		if (actor && IsWorkerVehicleBase(actor->baseForm)) {
			float wdx = pos.x - actor->position.x;
			float wdy = pos.y - actor->position.y;
			float wdz = pos.z - actor->position.z;
			if (wdx * wdx + wdy * wdy + wdz * wdz > 500.0f * 500.0f)
				Log("warp: TeleportActor %08X %.0f/%.0f/%.0f -> %.0f/%.0f/%.0f caller %p",
					actor->refID, actor->position.x, actor->position.y,
					actor->position.z, pos.x, pos.y, pos.z, _ReturnAddress());
		}
		SetLocation(actor, &pos);
		if (UInt8* cc = GetCharCtrl(actor))
			if (!((bool(__thiscall*)(UInt8*))kAddr_CharCtrlSkipWarp)(cc))
				((void(__thiscall*)(UInt8*, const NiVector3*))kAddr_CharCtrlWarp)(cc, &pos);
		UInt8* renderState = *(UInt8**)((UInt8*)actor + 0x64);
		UInt8* node = renderState ? *(UInt8**)(renderState + 0x14) : nullptr;
		if (node) {
			((void(__thiscall*)(UInt8*, const NiVector3*))kAddr_NiNodeSetLocalTranslate)(node, &pos);
			((void(__cdecl*)(UInt8*, UInt32))kAddr_ResetSim)(node, 1);
			UpdateSceneObject(node);
		}
	}

	//xnvse declares this jip primitive in an sdk object this minimal plugin does not link
	TESObjectREFR* SceneNodeGetParentRef(UInt8* node)
	{
		while (node) {
			if (*(UInt32*)node == kVtbl_BSFadeNode) {
				TESObjectREFR* owner = *(TESObjectREFR**)(node + 0xCC);
				if (owner) return owner;
			}
			node = *(UInt8**)(node + 0x18);
		}
		return nullptr;
	}

	//property list at +0x78, then the parent BSFadeNode whose +0xCC owns the reference

	static bool LivingMountAvailable(Actor* mount)
	{
		return mount && mount->parentCell && !mount->GetDead()
			&& !HorseFalls::Holds(mount->refID) && !mount->GetHasKnockedState()
			&& mount->lifeState == Actor::kLifeState_Alive;
	}

	//a mount that has turned on the player is not a ride, judged by the engine's own
	//hostility evaluation (aggression, faction reaction, teammate) plus a live combat target
	bool LivingMountHostile(Actor* mount)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!mount || !pc) return false;
		if (mount->GetCombatTarget() == pc) return true;
		SInt32 reaction = 0;
		return ((bool(__thiscall*)(Actor*, Actor*, UInt8, SInt32*, UInt8))0x8B06D0)( //Actor::IsHostileTo
			mount, pc, 0, &reaction, 0);
	}

	static bool LivingMountStartStateSupported(Actor* mount)
	{
		return mount && mount->parentCell && !mount->GetDead()
			&& !HorseFalls::Holds(mount->refID) && !mount->GetHasKnockedState()
			&& (mount->lifeState == Actor::kLifeState_Alive
				|| mount->lifeState == Actor::kLifeState_Restrained);
	}

	static bool LivingMountTakeable(Actor* mount)
	{
		return mount && AiRideEnd::Takeable(LivingMountAvailable(mount), LivingMountStartStateSupported(mount), VehicleInteractionAccess::AiRideHandsOver(mount->refID));
	}

	//restrained = AI inert but damageable, knocked state corrupts saves
	void SetVehicleLifeState(Actor* veh, UInt32 target)
	{
		UInt32 cur = veh->lifeState;
		if (cur == target) return;
		if (cur != 0 && cur != Actor::kLifeState_Unconscious && cur != Actor::kLifeState_Restrained) return;
		((void(__thiscall*)(Actor*, UInt32))kAddr_SetLifeState)(veh, target);
		veh->StopCombat(nullptr);
		((void(__thiscall*)(Actor*))0x87FAA0)(veh);
		if (UInt8* cc = GetCharCtrl(veh)) {
			memset(cc + 0x4F0, 0, 12); //velocity
			ResetFallTime(veh, cc);
		}
		Log("vehicle %08X lifeState %u -> %u", veh->refID, cur, target);
	}

	static void EnsureActivatePrompt(TESObjectREFR* refr)
	{
		Config* profile = ProfileForVehicle(refr);
		EnsureActivatePromptFor(refr, profile ? *profile : s_cfgGlobal);
	}

	void SetActorGhost(Actor* actor, bool on)
	{
		if (!actor) return;
		bool extra = actor->extraDataList.HasType(kXData_ExtraGhost);
		bool effective = actor->GetIsGhost();
		if (extra == on && effective == on) return;
		//the native setter updates extra ghost and the process cache used by damage
		ThisCall(0x8ACF10, actor, on);
		if (extra != on || effective != on)
			Log("actor ghost: ref %08X base %08X requested %u extra %u->%u effective %u->%u cell %08X",
				actor->refID, actor->baseForm ? actor->baseForm->refID : 0, on,
				extra, actor->extraDataList.HasType(kXData_ExtraGhost), effective, actor->GetIsGhost(),
				actor->parentCell ? actor->parentCell->refID : 0);
	}

	bool ActorHasGhost(Actor* actor)
	{
		return actor && actor->extraDataList.HasType(kXData_ExtraGhost);
	}

	static void SetPlayerGhost(PlayerCharacter* pc, bool on)
	{
		SetActorGhost(pc, on);
	}

	bool ActorInWater(Actor* actor)
	{
		UInt8* cc = GetCharCtrl(actor);
		return cc && ((UInt32(__thiscall*)(UInt8*))kAddr_CharCtrlState)(cc) == 5;
	}

	static float VehicleHealthPct(TESObjectREFR* veh)
	{
		float base = VehicleBaseHealth(veh);
		return base > 0 ? VehicleCurrentHealth(veh) / base * 100.0f : 100.0f;
	}

	static float VehicleHealthFraction(TESObjectREFR* veh)
	{
		float base = VehicleBaseHealth(veh);
		if (base <= 0) return 1.0f;
		float fraction = VehicleCurrentHealth(veh) / base;
		if (fraction < 0) return 0;
		return fraction > 1.0f ? 1.0f : fraction;
	}

	UInt8 VehicleTyreMask(UInt32 refID)
	{
		auto found = s_tyreStateMap.find(refID);
		return found != s_tyreStateMap.end() ? found->second : 0;
	}

	static bool DamageVehicle(TESObjectREFR* veh, float amount, bool allowFire = true)
	{
		if (!veh || amount <= 0) return true;
		if (veh->IsActor()) {
			auto continuation = RideContinuation::Capture((Actor*)veh);
			//jip health-damage callbacks run synchronously inside this actor virtual
			((Actor*)veh)->DamageHealthAndFatigue(amount, 0, (Actor*)veh);
			return RideContinuation::Current(continuation);
		} else if (OneBody::IsHull(veh->refID)) OneBody::Damage(veh->refID, amount, allowFire);
		return true;
	}

	//true when the jump assist forgives a wheels-down landing, curve keeps the realistic one otherwise
	static bool AssistLandingCurve(LandingDamage::Curve& curve)
	{
		return s_hkFrame.upDot >= JumpAssistCore::kWheelsDownUp
			&& JumpAssistCore::WheelsDownLanding(s_cfgGlobal.jumpAssist, curve.safe, curve.wreck);
	}

	static LandingDamage::Result TrackLandingDamage(TESObjectREFR* veh,
		DrivingDynamics::LandingContactEvent event, float verticalSpeed, float dt, bool supported)
	{
		LandingDamage::Result result;
		result.scaled = s_cfg.oneBody && HasCarStorage(s_cfg) && UsesTyreContact(s_cfg)
			&& !s_cur->flightAuthority;
		result.speed = LandingDamage::Advance(s_cur->landingDamage, event,
			verticalSpeed, result.scaled, dt, supported);
		LandingDamage::Curve curve;
		AssistLandingCurve(curve);
		result.fraction = LandingDamage::Fraction(result.speed, curve);
		if (!result.scaled || result.speed <= curve.safe) return result;
		float requested = LandingDamage::Amount(result.speed, VehicleBaseHealth(veh),
			s_cfg.crashDamageMult, curve);
		result.amount = LandingDamage::Authorize(s_cur->landingDamage, requested);
		if (result.amount > 0)
			Log("landing damage: ref %08X peak %.2f up %.2f safe %.1f wreck %.1f fraction %.3f requested %.1f mult %.3f phase %s added %.1f charged %.1f",
				veh->refID, result.speed, s_hkFrame.upDot, curve.safe, curve.wreck,
				LandingDamage::Fraction(result.speed, curve), requested, s_cfg.crashDamageMult,
				event == DrivingDynamics::kLandingContactCommit ? "settled" : "impact",
				result.amount, s_cur->landingDamage.charged);
		return result;
	}

	bool MountWaterBlocked(TESObjectREFR* vehicle, const Config& config,
		Actor* rider)
	{
		if (!config.boat && rider && ActorInWater(rider)) return true;
		if (UsesHullWaterDamage(config))
			return VehicleWaterRuntime::MountBlocked(vehicle, config);
		return vehicle && vehicle->IsActor() && ActorInWater((Actor*)vehicle);
	}

	UInt32 SiblingFormID(TESObjectREFR* veh, UInt32 lowID)
	{
		if (!lowID) return 0;
		if (const Config* profile = ProfileForVehicle(veh); profile && profile->qualifiedForms)
			return lowID;
		return veh && veh->baseForm
			? (veh->baseForm->refID & 0xFF000000) | lowID
			: lowID;
	}

	static TESObjectREFR* PlaceVehicleDeathEffect(TESObjectREFR* anchor, UInt32 lowID)
	{
		TESForm* form = LookupForm(SharedVehicleForm(lowID));
		if (!form || form->typeID != kFormType_BGSExplosion) return nullptr;
		return ((TESObjectREFR * (__cdecl*)(TESObjectREFR*, TESForm*, UInt32, UInt32, UInt32, float)) kAddr_PlaceAtMe)(anchor, form, 1, 0, 0, 0);
	}

	namespace ExposedEngineFx {
		void Impact(TESObjectREFR* veh, const NiVector3& position, float strength)
		{
			DamageVisuals::Impact(veh, position, strength, s_updateFrame,
				{ProfileForVehicle, VehicleHealthFraction});
		}
	}

	float PrepareHullFireDamage(UInt32 refID, UInt32 profileForm, float health, float amount)
	{
		return VehicleFlames::PrepareDamage(refID, profileForm, health, amount);
	}

	static void UpdateVehicleDamageSmoke(TESObjectREFR* veh, const Config& config,
		float healthFraction, bool engineOn = false)
	{
		bool enabled = config.damageFx && IsMotorized(config);
		VehicleFlames::RestoreCritical(veh, config, healthFraction);
		DamageVisuals::UpdateSmoke(veh, enabled, healthFraction, engineOn, s_updateFrame);
	}

	static void SwapHulkWithMotion(const VehicleReference& source, const WreckPhysics::Snapshot& motion)
	{
		TESObjectREFR* veh = source.Get();
		if (!veh || veh->GetDisabled()) return;
		UInt32 sourceID = source.id;
		auto current = [&]() {
			veh = source.Get();
			return veh && !veh->GetDisabled();
		};
		bool submerged = VehicleWaterRuntime::TakeWreckCause(sourceID);
		//the hull outlives its vehicle otherwise: the reconciler treats it as owned and
		//refuses to sweep it, and a ghosted one is stranded below the world
		ParkedHullDrop(sourceID);
		if (!current()) return;
		s_parkedPoses.erase(sourceID);
		s_parkedMotion.erase(sourceID);
		ParkedFrozenRemove(sourceID);
		s_tyreStateMap.erase(sourceID);
		s_tyreLeakMap.erase(sourceID);
		s_tyreVisualBase.erase(sourceID);
		ForgetDoorDamage(sourceID);
		if (!current()) return;
		VehicleWaterRuntime::Forget(sourceID);
		DamageVisuals::ClearEngine(veh);
		if (!current()) return;
		DamageVisuals::StopSmoke(veh);
		if (!current()) return;
		VehicleFlames::Forget(sourceID);
		if (!current()) return;
		ParkedKickFx::Forget(sourceID);
		DamageVisuals::StopFlames(veh);
		if (!current()) return;
		Config* p = ProfileForVehicle(veh);
		bool explosive = !submerged && p
			&& (!p->humanPowered || p->detonatesOnShot)
			&& !IsHangGlider(*p);
		UInt32 hulkID = SiblingFormID(veh, p ? p->hulkLow : 0x000ADC);
		CowboyLasso::OnVehicleDestroyed(sourceID, explosive);
		if (!current()) return;
		bool blast = explosive && PlaceVehicleDeathEffect(veh, 0x000B39);
		if (!current()) return;
		TESForm* hulk = LookupForm(hulkID);
		TESObjectREFR* wreck = hulk
			? ((TESObjectREFR * (__cdecl*)(TESObjectREFR*, TESForm*, UInt32, UInt32, UInt32, float)) kAddr_PlaceAtMe)(veh, hulk, 1, 0, 0, 0)
			: nullptr;
		if (!source.CurrentWorld()) return;
		VehicleReference placed(wreck);
		if (!current()) return;
		wreck = placed.Get();
		bool fire = explosive && PlaceVehicleDeathEffect(wreck ? wreck : veh, 0x000B3A);
		if (!current()) return;
		wreck = placed.Get();
		bool flames = false;
		if (wreck && explosive) {
			flames = DamageVisuals::PlayWreckFlames(wreck);
			if (!flames && placed.Get()) DamageVisuals::QueueFlames(placed.id);
		}
		if (!current()) return;
		if (OneBody::IsHull(sourceID)) OneBody::ForgetHull(sourceID);
		if (!current()) return;
		VehicleGarage::MarkDestroyed(sourceID);
		if (!current()) return;
		((void(__thiscall*)(TESObjectREFR*))kAddr_RefrDisable)(veh);
		wreck = placed.Get();
		if (wreck && !wreck->GetDisabled()) WreckPhysics::Begin(wreck, motion);
		Log("vehicle %08X wrecked, hulk %u blast %u fire %u flames %u submerged %u",
			sourceID, wreck ? 1u : 0u, blast ? 1u : 0u, fire ? 1u : 0u,
			flames ? 1u : 0u, submerged ? 1u : 0u);
	}

	void HulkSwap(TESObjectREFR* veh)
	{
		if (!veh || VehicleRemoval::Active(veh->refID)) return;
		VehicleReference source(veh);
		VehicleRemoval removal(source.id);
		IndustrialControls::Stop(source.id);
		if (!source.Get()) return;
		BucketLoader::Forget(source.id);
		if (TESObjectREFR* current = source.Get())
			SwapHulkWithMotion(source, WreckPhysics::Capture(current));
	}

	//always-havok drive. the vehicle's motion is owned by a dynamic convex-hull proxy spawned
	//at mount, the tuned planar solver runs unchanged as a force oracle whose velocity deltas
	//become impulses, and the creature is warped to the body every frame as the visual and
	//game-logic shell. 0x9B0C50/0x9B0CF0 are a verified pair, both wake the body then call
	//hkpMotion vtbl +0x4C/+0x54

	//a parked vehicle has only the actor capsule, which cannot describe a car. the
	//capsule reaches halfWidth from the centre while the body reaches halfLength, so
	//the ends are open by the difference: 222 units on the flatbed, 95 on the buggy.
	//a fixed hull at the parked pose gives it the authored shape instead
	std::map<UInt32, UInt32> s_parkedHull; //vehicle refID -> hull refID
	std::vector<UInt32> s_parkedHullQueue; //spawns are deferred out of the move hook
	std::set<UInt32> s_parkedHullSkip; //no proxy form, do not retry every frame
	std::map<UInt32, UInt32> s_parkedHullArm; //hull placed, waiting on its 3D

	using WheelPose::kMountVisualDuration;
	//rigid body havok velocity is gu/s * ~0.1398, twice the charctrl constant. measured in
	//game via free-fall gravity (g read 19.2 nominal), the calibration keeps refining it live
	//the contact callback runs from havok's job queue: bhkWorld::Update steps the world
	//through a thread pool, so everything it touches is read-only, volatile or interlocked
	UInt32 s_snagProbeCount = 0;

	//the same walk the engine does at 0xCACF80 and 0xCFD800: the cdBody parent chain ends at
	//the hkpCollidable, its broad phase type gates the owner deref, and m_ownerOffset is a
	//signed byte that hex-rays renders as a dword

	//no logging, no allocation, no form access: this is called from inside the solver

	//slot 4 is contactPointAddedCallback, and every slot of the engine's own hkpContactListener
	//vtable at 0x104DD7C is this same one-arg thiscall stub bar the destructor at slot 3

	//the same hkSmallArray 0xC9C540 appends to, walked the same way: data at +0x200, UInt16
	//size at +0x204. pointer equality on the body proves the memory is live, this proves the
	//entry in it is ours, and a recycled address needs both

	//RefrDisable, a cell purge and a load all free the entity out from under us, and
	//removeContactListener writes array[-1] when it cannot find the listener, so the detach
	//re-resolves the proxy and scans its array rather than trusting the caller. abandoning the
	//entry costs nothing: it points at a dll static and the ev+0x0C gate ignores other bodies

	float HoverAscendLift() { return s_playerSession.hoverAscend; }
	float HoverVerticalCommand() { return s_playerSession.hoverVertCmd; }

	void ApplyChassisLeanBody(TESObjectREFR* veh)
	{
		ChassisPresentation::Motion motion = {s_cur->planarMotion.speed, s_heading, s_cur->planarMotion.fvWX, s_cur->planarMotion.fvWY,
			s_fVertVel, s_fSpeedAlpha, s_hkFrameDt, s_cur->wheelSurfaceRuntime.surface};
		ChassisPresentation::Support support = {s_cur->springs.fGndZ, s_cur->springs.fWheelSupport, s_cur->springs.fSpringLen,
			s_hkLenRest, s_cur->mountSuspension.hkRigDrop, s_cur->mountSuspension.rigDropAuto, s_cur->mountSuspension.restingHeaveRest,
			s_cur->mountSuspension.restingLeanX, s_cur->mountSuspension.restingLeanY, s_cur->wheelClearance.wheelClearanceLift,
			s_cur->springs.fCalibrated, s_cur->mountSuspension.restingWheelPose};
		ChassisPresentation::Rider rider = {s_cur->motorcyclePitch,
			s_cur->hoverDodge, s_cur->deckRide.flipTime, s_cur->deckRide.manualTime, s_cur->cyclePresentation.wheelieTime,
			s_bicycleLean, s_hoverAscend, s_cur->passiveMotion, s_cur->flightAuthority,
			s_rollover, s_hkRollover.active, s_cur->flight.supportEverSeen, s_cur->flight.supportGap,
			s_cur == &s_playerSession ? BeamStation::Hold() : 0,
			s_cfg.hopper ? &s_cur->hopper.feel : nullptr};
		rider.whipYaw = MotorcycleWhip::Yaw();
		rider.spinYaw = s_cfg.deckPropulsion && s_cur == &s_playerSession ? DeckSpinRuntime::Yaw() : 0;
		rider.grindSink = s_cfg.deckPropulsion ? DeckGrindRuntime::DrawnSink(s_hkFrameDt) : 0;
		rider.whipRoll = MotorcycleWhip::Roll();
		ChassisPresentation::Apply(s_cur->chassisPresentation, veh, s_hkRoot, s_hkLeanDiag,
			s_cfg, motion, support, rider);
	}

	static bool HasMountedHeadlights() { return HasMountedHeadlights(s_cur->headlights); }
	static void ClearMountedHeadlights() { ClearMountedHeadlights(s_cur->headlights); }
	static bool NpcHeadlightsCast(TESObjectREFR* veh)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || !veh || !IsAiBank(s_cur)) return false;
		float distance2[kMaxAiSessions];
		for (UInt32 i = 0; i < kMaxAiSessions; i++) {
			const VehicleSessionState& bank = s_aiSessions[i];
			distance2[i] = -1;
			if (!bank.driving || (&bank != s_cur && !bank.headlights.lightsOn)) continue;
			TESForm* form = &bank == s_cur ? veh : LookupForm(bank.vehRefID);
			if (!form || !form->GetIsReference()) continue;
			const NiVector3& at = ((TESObjectREFR*)form)->position;
			float dx = at.x - pc->position.x, dy = at.y - pc->position.y, dz = at.z - pc->position.z;
			distance2[i] = dx * dx + dy * dy + dz * dz;
		}
		return HeadlightPolicy::NpcCasts(distance2, kMaxAiSessions, (UInt32)(s_cur - s_aiSessions));
	}

	static bool SetHeadlights(TESObjectREFR* veh, bool on)
	{
		return SetHeadlights(s_cur->headlights, s_cfg, s_vehRefID, veh, on);
	}
	static void RefreshHeadlightRenderData(TESObjectREFR* veh)
	{
		RefreshHeadlightRenderData(s_cur->headlights, s_cfg, s_vehRefID, s_fAlpha,
			s_fSteerDeg, {s_hkBody, 0, nullptr}, veh);
	}

	//the frame the ride last hid the player's body, cleared when it shows it
	static UInt32 s_bodyCulledFrame = 0;

	bool PlayerBodyCulledThisFrame() { return s_bodyCulledFrame && s_bodyCulledFrame == DrivablesFrame(); }

	static void SetPlayerCulled(PlayerCharacter* pc, bool culled)
	{
		s_bodyCulledFrame = culled ? DrivablesFrame() : 0;
		UInt8* rs = *(UInt8**)((UInt8*)pc + 0x64);
		UInt8* node = rs ? *(UInt8**)(rs + 0x14) : nullptr;
		if (node) ((NiAVObject*)node)->SetHidden(culled);
	}

	static void SetPlayerTransitionCulled(PlayerCharacter* pc, bool culled)
	{
		//togglepov writes +0x64c before the ordinary third-person field catches up
		bool thirdPerson = *((UInt8*)pc + 0x64C) != 0;
		VehicleCamera::PlayerNodeVisibility visibility = VehicleCamera::PlayerVisibilityFor(
			culled, thirdPerson);
		SetPlayerCulled(pc, visibility.worldHidden);
		if (NiNode* firstPerson = pc->node1stPerson)
			firstPerson->SetHidden(visibility.firstPersonHidden);
	}

	void SetCrosshairVisible(bool visible)
	{
		UInt8* hud = *(UInt8**)kAddr_HUDMainMenu;
		if (!hud) return;
		UInt8* reticle = *(UInt8**)(hud + 0x12C);
		if (reticle) ((void(__thiscall*)(UInt8*, UInt32, float, bool))kAddr_TileSetFloat)(reticle, kTileValue_visible, visible ? 1.0f : 0.0f, true);
		//JIP dynamic crosshair draws its own dot under a "JDC" child of the HUD root
		UInt8* root = *(UInt8**)(hud + 4);
		if (root) {
			for (UInt8* n = *(UInt8**)(root + 4); n; n = *(UInt8**)n) {
				UInt8* child = *(UInt8**)(n + 8);
				const char* nm = child ? *(const char**)(child + 0x20) : nullptr; //Tile::name.m_data
				if (nm && !_stricmp(nm, "JDC")) {
					UInt32 trait = ((UInt32(__cdecl*)(const char*))kAddr_TraitNameToID)("_JDCVisible");
					((void(__thiscall*)(UInt8*, UInt32, float, bool))kAddr_TileSetFloat)(child, trait, visible ? 1.0f : 0.0f, true);
					break;
				}
			}
		}
	}

	//the engine setter (0x95F590) re-derives the hud state after every write, a raw write leaves it stale
	void SetPlayerControlFlags(PlayerCharacter* pc, UInt8 flags)
	{
		if (!pc || pc->pcControlFlags == flags) return;
		pc->pcControlFlags = flags;
		HUDMainMenu::UpdateVisibilityState();
	}

	bool RideHorseTethered(UInt32 horseRefID) { return HorseTethers::Contains(horseRefID); }
	bool TetherRideHorse(UInt32 horseRefID, UInt32 postRefID)
	{
		return HorseTethers::Attach(horseRefID, postRefID, AnySessionDriving,
			CurrentSceneQueryContext());
	}
	bool ReleaseRideHorseTether(UInt32 horseRefID) { return HorseTethers::ReleaseRide(horseRefID); }

	bool HorseIsTethered(Actor* horse)
	{
		return horse && HorseTethers::Contains(horse->refID);
	}

	//loaded saves restore sequences into any of the 8 track slots at animData+0xE0
	void FreezeAllSequences(Actor* veh)
	{
		Config* profile = veh && veh->baseForm ? ProfileForForm(veh->baseForm->refID) : nullptr;
		if (profile && !profile->creatureAnims) return;
		UInt8* ad = GetVehicleAnimData(veh);
		if (!ad) return;
		for (int i = 0; i < 8; i++)
			if (UInt8* seq = *(UInt8**)(ad + 0xE0 + i * 4))
				*(float*)(seq + 0x28) = 0.001f;
	}

	//xnvse's Actor::PlayAnimGroup implementation unit is not linked by this trimmed target
	static bool PlayVehicleAnim(Actor* veh, UInt32 groupID)
	{
		return MountAnimation::Play(s_cur->mountAnimation, veh, groupID);
	}

	//the horse tracks the rider on its back unless the neck stays with the clip
	static void ClearMountHeadTrack(Actor* mount)
	{
		if (!s_cfgGlobal.mountClearHeadTrack || !mount || !mount->baseProcess
			|| mount->baseProcess->processLevel != 0) return;
		mount->baseProcess->ClearAllHeadTrackTargets();
	}

	void ResetMountKickContext()
	{
		MountTemperament::Reset(s_cur->mountTemperament);
		s_livingMountSwimming = false;
		s_livingMountSwimClip = 0xFF;
		s_livingMountSwimSwitch = 0;
		s_livingMountSwimEnter = 0;
		s_livingMountSplashPending = 0;
	}

	void DeliverMountKick(Actor* mount, PlayerCharacter* pc, bool front)
	{
		MountStrike::Deliver(mount, pc, front, s_heading, s_cfg.mountKickDamage);
	}

	static bool PresentLivingMountAnim(Actor* mount, UInt32 groupID)
	{
		return MountAnimation::Present(s_cur->mountAnimation, mount, groupID);
	}

	int MaterialSurfaceType(int material)
	{
		return material < 0 ? -1 : CdeclCall<int>(0x83A910, material);
	}

	using SceneQueries::ResolveGroundTraceMaterial;

	bool ProbeGroundSelected(float x, float y, float z, UInt32 filterInfo,
		float* outZ, int* outMaterial,
		TESForm** outBaseForm, TESObjectREFR* ignoreA, TESObjectREFR* ignoreB,
		UInt32* outOwnerRefID, UInt8** outHkBody, NiVector3* outNormal,
		GroundContactTrace* outTrace, const GroundProbePolicy* policy)
	{
		return SceneQueries::ProbeGroundSelected(
			CurrentSceneQueryContext(),
			{{x, y, z}, filterInfo, ignoreA, ignoreB, policy},
			{outZ, outMaterial, outBaseForm, outOwnerRefID, outHkBody, outNormal, outTrace});
	}

	bool ProbeGround(float x, float y, float z, UInt32 filterInfo, float* outZ,
		int* outMaterial, TESForm** outBaseForm, TESObjectREFR* ignoreA,
		TESObjectREFR* ignoreB, UInt32* outOwnerRefID, UInt8** outHkBody,
		NiVector3* outNormal, GroundContactTrace* outTrace)
	{
		return ProbeGroundSelected(x, y, z, filterInfo, outZ, outMaterial,
			outBaseForm, ignoreA, ignoreB, outOwnerRefID, outHkBody,
			outNormal, outTrace, nullptr);
	}

	bool ProbeRotorSurface(const NiVector3& hub, UInt32 filterInfo, float* outZ,
		int* outMaterial, TESObjectREFR* hull, TESObjectREFR* proxy, NiVector3* normal,
		bool& complete)
	{
		GroundProbePolicy policy;
		policy.above = 0;
		policy.below = RotorWash::kReach;
		GroundContactTrace trace;
		bool hit = ProbeGroundSelected(hub.x, hub.y, hub.z, filterInfo, outZ,
			outMaterial, nullptr, hull, proxy, nullptr, nullptr, normal, &trace, &policy);
		complete = !trace.busy && !trace.budget && !trace.invalid;
		return hit;
	}

	using SuspensionRuntime::SuspensionCompressionLimit;
	using SuspensionRuntime::SuspensionDroopLimit;
	using SuspensionRuntime::SuspensionRenderDroopLimit;
	using SuspensionShadowWheelFrame = SuspensionRuntime::WheelFrame;

	static void ResetSuspensionContactShadow(TESObjectREFR* veh)
	{
		if (s_cur != &s_playerSession || s_aiDriving) return;
		SuspensionRuntime::Reset(veh);
	}

	static void UpdateSuspensionContactShadow(TESObjectREFR* veh, PlayerCharacter* pc,
		UInt32 filterInfo, float dt)
	{
		const Config& c = s_cfg;
		bool eligible = veh && s_cur == &s_playerSession && !s_aiDriving
			&& !s_cur->passiveMotion && HkActive() && s_hkRoot && s_hkRef && s_cur->springs.fCalibrated
			&& UsesWheelWidthGuard(c) && !c.tandemRear
			&& !s_landingGate.flight && !s_rollover && s_hkFrame.upDot >= 0.55f;
		bool still = fabsf(s_cur->planarMotion.speed) < 7.0f && fabsf(s_fVertVel) < 0.15f
			&& !s_hkMountVisualActive && !s_hkMountAlignValid;
		SuspensionRuntime::Update(veh, pc, c, CurrentSceneQueryContext(), filterInfo, dt,
			{eligible, s_hkRoot, s_cur->springs.fSpringLen, s_cur->springs.fWheelSupport,
				{s_dynamics.patch[0].steer, s_dynamics.patch[1].steer}, still});
	}

	bool ProbeTandemSideGround(TESObjectREFR* veh, TESObjectREFR* ignoreB, const Config& c,
		float sh, float ch, float pz, UInt32 filterInfo, float lateral, float* ground)
	{
		return RoadSupportRuntime::ProbeTandem(veh, ignoreB, c, sh, ch, pz,
			filterInfo, lateral, ground, {CurrentSceneQueryContext});
	}

	//pitch/roll above Bip01, wheels and suspension hang beneath so the whole body leans.
	//actor node transforms are yaw-only from rotation.z, ref-field x/y never render
	static UInt8* ApplyChassisLean(TESObjectREFR* veh, float pitch, float roll, float zOff,
		float fwdOff = 0, float latOff = 0);

	//rest heights belong to a 3D instance, not to a drive session. Re-learning them per mount reads
	//back whatever the suspension left behind and bakes it in as the new rest, and the error
	//compounds on every remount. A fresh skeleton is the only state where the current local z is
	//the authored rest, so rebind only when the root actually changes.
	void BindNodeRest(UInt8* root)
	{
		MountSuspension::Bind(s_cur->mountSuspension, root);
	}

	static void RestoreNodeRest(UInt8* root)
	{
		MountSuspension::Restore(s_cur->mountSuspension, root);
	}
	float RestZ(UInt8* node, const char* name)
	{
		return MountSuspension::RestZ(s_cur->mountSuspension, node, name);
	}

	static void CaptureHkMountPresentation(TESObjectREFR* veh)
	{
		MountSuspension::Capture(s_cur->mountSuspension, s_cur->springs,
			s_cur->chassisPresentation, s_cur->wheelClearance, s_cfg, veh);
	}

	static void UpdateRearLamps(TESObjectREFR* veh, UInt8 state)
	{
		if (s_cur->rearLampState == state) return;
		if (s_cfg.qualifiedForms) {
			const auto continuation = RideContinuation::Capture();
			if (RearLights::SetLampState(veh, state) && RideContinuation::Current(continuation))
				s_cur->rearLampState = state;
			return;
		}
		UInt8* root = GetVehicleNode(veh);
		if (!root) return;
		struct LampNode {
			const char* name;
			UInt8 mask;
		};
		const LampNode nodes[] = {
			{"BrakeLights", RearLampPolicy::kBrake},
			{"ReverseLights", RearLampPolicy::kReverse},
		};
		for (const LampNode& lamp : nodes) {
			UInt8* node = ((UInt8 * (__cdecl*)(UInt8*, const char*))
					kAddr_GetObjectByName)(root, lamp.name);
			if (!node) continue;
			((NiAVObject*)node)->SetHidden((state & lamp.mask) == 0);
			UpdateSceneObject(node);
		}
		s_cur->rearLampState = state;
		RearLights::Apply(veh);
	}

	//stateless per-vehicle smoothing, the node's own scale is the state
	static void ScaleNodeToward(UInt8* root, const char* name, float target,
		float rate, float dt)
	{
		UInt8* n = ((UInt8 * (__cdecl*)(UInt8*, const char*)) kAddr_GetObjectByName)(root, name);
		if (!n) return;
		float cur = ((NiAVObject*)n)->m_transformLocal.scale;
		float blend = rate * dt;
		if (blend > 1.0f) blend = 1.0f;
		((NiAVObject*)n)->m_transformLocal.scale = cur + (target - cur) * blend;
		UpdateSceneObject(n);
	}

	static void UpdateFlightAudio(TESObjectREFR* veh, float dt)
	{
		FlightAudio::Update(s_cur->audio, s_cfg,
			{s_vehRefID, s_mountPhase, s_cur->planarMotion.speed, s_dmgHpFrac,
				s_cur->rotorDamageTime, s_cur->chassisPresentation.hoverLeanRoll,
				s_cur->flight.supportGap, s_engineOn, s_aiDriving && PlayerSeat::Vehicle() != s_vehRefID, s_cur->flightAuthority},
			dt);
	}

	static void UpdateGearAudio(float dt)
	{
		FlightAudio::UpdateGear(s_cur->flightAudio, s_cur->audio, s_cfg,
			s_vehRefID, s_mountPhase, dt);
	}

	static bool UpdateRotorcraftContact(TESObjectREFR* veh, float dt)
	{
		if (!IsVtolAircraft(s_cfg)) return true;
		if (!std::isfinite(dt) || dt <= 0 || dt > 0.2f) {
			s_cur->rotorDamage = RotorcraftDamage::State();
			StopLoopHandle(s_cur->audio.sndFlightScrape);
			s_cur->rotorScrapeGain = 0;
			return true;
		}
		const FlightPlanner::State& flight = s_cur->flight;
		const FlightPlanner::Snapshot& snap = flight.snap;
		RotorcraftDamage::Input in;
		in.hull = veh->refID;
		in.generation = snap.tokens.bodyGeneration;
		in.world = snap.tokens.world;
		in.x = snap.position.x;
		in.y = snap.position.y;
		in.z = snap.position.z;
		in.scale = veh->scale;
		in.gap = flight.supportGap;
		in.restGap = OneBody::GearMinimumGap(veh->refID, &in.gearDown);
		//a balloon comes down on its basket and a hang glider on its A-frame wheels
		if (IsBalloon(s_cfg) || IsHangGlider(s_cfg)) in.gearDown = true;
		if (in.gearDown && flight.landingSite.status == LandingFootprint::kSafe)
			in.gap = flight.landingSite.gap;
		in.valid = s_cur->flightAuthority && s_cur->flightCmdValid && snap.hasBody && flight.admitted
			&& flight.mode != FlightPlanner::kStartOverlap && !s_mountPhase;
		in.support = flight.supportContactValid && flight.supportAge <= 0.08f
			&& !flight.trafficThisFrame;
		const FlightShell::Vec3 normal = in.support
			? flight.supportNormal
			: FlightShell::Vec3{0, 0, 1};
		in.inwardSpeed = (std::max)(0.0f, -(snap.velocity.x * normal.x + snap.velocity.y * normal.y + snap.velocity.z * normal.z));
		in.planarSpeed = std::hypot(snap.velocity.x, snap.velocity.y);
		in.verticalSpeed = snap.velocity.z;
		RotorcraftDamage::Contact contact = RotorcraftDamage::Update(s_cur->rotorDamage, in, dt);
		s_cur->rotorDamageTime = std::fmod(s_cur->rotorDamageTime + dt, RotorDynamics::kTau / 2.1f);
		s_dmgHpFrac = VehicleHealthFraction(veh);
		RotorDynamics::Output rotor = Rotorcraft::Get(veh->refID);
		s_cur->rotorAloft = !in.support || in.gap > in.restGap + 16.0f;
		RotorcraftDamage::Performance damage = RotorcraftDamage::Evaluate(s_dmgHpFrac,
			s_cur->rotorDamageTime, rotor.speed, s_cur->rotorAloft, veh->refID);
		s_cur->rotorFallAge = s_cur->rotorAloft && damage.stage >= 3 ? 0 : s_cur->rotorFallAge + dt;
		if (s_cur->rotorDamageStage != (int)damage.stage) {
			s_cur->rotorDamageStage = damage.stage;
			Log("vertibird damage %08X: stage %u hp %.3f lift %.3f yaw %.3f",
				veh->refID, damage.stage, s_dmgHpFrac, damage.lift, damage.yaw);
			if (!s_aiDriving && damage.stage)
				CornerMessage(!UsesRotorcraftPresentation(s_cfg)
						? (damage.stage == 3          ? "Critical lift damage. Losing altitude."
								  : damage.stage == 2 ? "Lift damage. Lift reduced; yaw unstable."
													  : "Airframe damaged. Vibration increasing.")
						: damage.stage == 3 ? "Critical rotor damage. Losing lift."
						: damage.stage == 2 ? "Rotor damage. Lift reduced; yaw unstable."
											: "Airframe damaged. Rotor vibration increasing.");
			//a passenger is told what its pilot would read off the panel
			if (s_aiDriving && damage.stage && PlayerSeat::Vehicle() == veh->refID)
				CornerMessage(damage.stage == 3 ? "The craft is losing lift. It is going down."
						: damage.stage == 2     ? "The craft is badly damaged."
												: "The craft is taking damage.");
		}
		if (contact.touchdown) {
			VehicleImpact::Contact landing;
			landing.isLanding = true;
			landing.inwardSpeed = contact.speed;
			landing.energyKJ = 0.5f * s_cfg.mass * contact.speed * contact.speed * 0.001f;
			landing.x = veh->position.x;
			landing.y = veh->position.y;
			landing.z = veh->position.z;
			VehicleImpact::SubmitContact(landing);
			bool hard = contact.damageFraction > 0.001f;
			//the balloon and hang glider voice their own touchdowns
			if (!IsBalloon(s_cfg) && !IsHangGlider(s_cfg))
				PlayVehicleSound(hard || contact.belly
						? "Data\\Sound\\fx\\drivables\\vertibird\\impact\\hard.wav"
						: "Data\\Sound\\fx\\drivables\\vertibird\\impact\\touchdown\\",
					0.30f + 0.45f * contact.shake);
			if (!s_aiDriving && !ThermalView::Active())
				TriggerCameraShake(contact.shake * 0.65f, 0.18f + contact.shake * 0.25f, -0.7f, 0);
			Log("vertibird contact %08X: %s inward %.2f planar %.2f gap %.2f gear %u damage %.4f",
				veh->refID, contact.belly ? "belly" : "touchdown", contact.speed,
				in.planarSpeed, in.gap, in.gearDown ? 1u : 0u, contact.damageFraction);
		}
		bool scraping = contact.scrape > 0;
		if (scraping != s_cur->rotorScraping) {
			s_cur->rotorScraping = scraping;
			Log("vertibird scrape %08X: %s speed %.2f gap %.2f",
				veh->refID, scraping ? "begin" : "end", in.planarSpeed, in.gap);
		}
		s_cur->rotorScrapeRetry -= dt;
		if (scraping && s_cur->audio.sndFlightScrape.soundKey == 0xFFFFFFFF
			&& s_cur->rotorScrapeRetry <= 0) {
			s_cur->rotorScrapeRetry = 3.0f;
			StartLoopFile(&s_cur->audio.sndFlightScrape,
				"Data\\Sound\\fx\\drivables\\vertibird\\impact\\belly_scrape_lp.wav", 0);
		}
		s_cur->rotorScrapeGain = Approach(s_cur->rotorScrapeGain, contact.scrape, 12.0f, dt);
		SetLoopVolDb(s_cur->audio.sndFlightScrape, s_cur->rotorScrapeGain > 0.01f ? -12.0f + 8.0f * s_cur->rotorScrapeGain : -100.0f);
		if (!scraping && s_cur->rotorScrapeGain <= 0.01f)
			StopLoopHandle(s_cur->audio.sndFlightScrape);
		float multiplier = std::isfinite(s_cfg.crashDamageMult)
			? (std::max)(0.0f, s_cfg.crashDamageMult) / RotorcraftDamage::kReferenceCrashMultiplier
			: 0;
		float amount = contact.damageFraction * VehicleBaseHealth(veh) * multiplier;
		if (amount <= 0) return true;
		//the hull damage api queues its wreck; actor damage can dispatch arbitrary callbacks
		bool actor = veh->IsActor();
		DamageVehicle(veh, amount);
		if (actor) return false;
		s_dmgHpFrac = VehicleHealthFraction(veh);
		return s_dmgHpFrac > 0;
	}

	static void UpdateHoverJets(TESObjectREFR* veh, float dt)
	{
		UInt8* root = GetVehicleNode(veh);
		if (!root) return;
		float spd = s_cfg.topSpeed > 1.0f ? fabsf(s_cur->planarMotion.speed) / s_cfg.topSpeed : 0;
		float thrust = fabsf(s_actions.throttle) + (s_actions.boost ? 0.5f : 0);
		if (s_hoverAscend > 1.0f) thrust += 0.3f;
		if (spd > thrust) thrust = spd;
		if (thrust > 1.0f) thrust = 1.0f;
		float target = 0.6f + 1.8f * thrust;
		//cores are the afterburner, near-dark at idle and punching past the outer jet
		float core = 0.3f + 2.4f * thrust;
		ScaleNodeToward(root, "##JetL", target, 8.0f, dt);
		ScaleNodeToward(root, "##JetR", target, 8.0f, dt);
		ScaleNodeToward(root, "##JetLCore", core, 8.0f, dt);
		ScaleNodeToward(root, "##JetRCore", core, 8.0f, dt);
	}

	static void ResetTireFxNodes(UInt8* root)
	{
		WheelSurfacePresentation::Reset(s_cur->wheelSurfacePresentation, root);
	}
	UInt8* NodeWheel(UInt8* root, const char* name, float spinAng, float travel)
	{
		return WheelPose::Node(s_cfg, s_tyreDeflate, root, name, spinAng, travel);
	}

	void PoseSuspensionWheels(UInt8* root, const float railTravel[4],
		SuspensionWheelVisualFrame& frame)
	{
		WheelPose::Place(s_cur->wheelPose, s_cur->chassisPresentation, s_cfg,
			{s_cur->springs.fWheelXl, s_fPhHit, s_cur->springs.fGndZ, s_cur->springs.fWheelSupport,
				s_cur->springs.tandemWheelXl, s_tandemPhHit, s_tandemGndZ, s_cur->springs.tandemWheelSupport,
				s_airPresentation.wheelOffset, s_tyreDeflate, s_hkFrameDt, s_cur->passiveMotion},
			root, railTravel, frame);
	}

	static void TraceSuspensionBump(TESObjectREFR* veh, float dt)
	{
		if (s_cur != &s_playerSession) return;
		SuspensionRuntime::TraceBump(veh, s_cfg, s_hkBumpFrame, s_cur->springs.fWheelSupport, s_fVertVel, dt);
	}

	static bool PoseSuspensionAuthorityWheels(TESObjectREFR* veh, UInt8* root,
		float dt, SuspensionWheelVisualFrame& frame, const char*& failure)
	{
		return SuspensionRuntime::Pose(veh, root, s_cfg, dt,
			{s_tyreDeflate, s_wheelAng, s_rearWheelAng, s_fPhHit, s_cur->springs.fGndZ, s_cur->springs.fWheelSupport},
			frame, failure);
	}

	void TraceWheelTravelEnvelope(TESObjectREFR* veh, UInt8* root,
		const SuspensionWheelVisualFrame& visual, bool authorityPose,
		const char* authorityFailure, float dt)
	{
		if (s_cur != &s_playerSession) return;
		SuspensionRuntime::TraceEnvelope(veh, root, s_cfg, visual, authorityPose,
			authorityFailure, dt, s_tyreDeflate, s_cur->springs.suspensionReachSupport, s_cur->springs.suspensionReachExcess);
	}

	void TraceSuspensionRenderShadow(TESObjectREFR* veh,
		const SuspensionWheelVisualFrame& visual, const float postClearance[4],
		const bool postValid[4], float dt)
	{
		SuspensionRuntime::TraceRender(veh, s_cfg, visual, postClearance, postValid, dt,
			s_tyreDeflate, {s_cur->mountSuspension.hkRigDrop, s_hkLeanTrim, s_hkPresZ});
	}

	static bool PoseMotorcycleContacts(TESObjectREFR* veh, TESObjectREFR* ignore,
		UInt32 filterInfo, SuspensionWheelVisualFrame& frame)
	{
		return WheelPose::Contacts(s_cur->wheelPose, s_cfg, s_cur->motorcyclePitch,
			{s_airborne, s_rollover, s_hkRollover.active, s_hkFrame.upDot},
			veh, ignore, filterInfo, frame);
	}

	namespace MotorcycleDramaFx {
		static unsigned CurrentLightSlot()
		{
			if (s_cur == &s_playerSession) return 0;
			for (unsigned i = 0; i < kMaxAiSessions; ++i)
				if (s_cur == &s_aiSessions[i]) return i + 1;
			return kMaxAiSessions + 1;
		}
		static Binding CurrentBinding()
		{
			return {CurrentSoundSource(), s_cur->audio.motorcycleScrapeSound,
				s_cur->audio.motorcycleScrapeRetry, CurrentLightSlot()};
		}
		void HideLight() { HideLight(CurrentLightSlot()); }
		void Reset(NiAVObject* root)
		{
			Reset(s_cur->motorcycleFx, CurrentBinding(), root);
		}
		void Update(TESObjectREFR* vehicle, float dt)
		{
			auto binding = CurrentBinding();
			auto& state = s_cur->motorcycleFx;
			if (!PrepareFrame(state, binding, vehicle, dt)) return;
			MotorcycleDrama::Input input;
			input.dt = dt;
			input.throttle = s_actions.throttle;
			input.brake = s_actions.brake;
			input.handbrake = s_actions.handbrake;
			float range = s_cfg.engineRedlineRPM - s_cfg.engineIdleRPM;
			input.rpm = range > 0 ? (s_cur->drivetrain.rpm - s_cfg.engineIdleRPM) / range : 0;
			input.speed = DrivingDynamics::SteeringReferenceSpeed(s_dynamics.forward, s_dynamics.left);
			input.burnout = s_dynamics.donut.active;
			input.active = state.root && s_engineOn && !s_mountPhase && !s_cur->passiveMotion
				&& !s_cur->audio.frame.dismountAudioStarted && !s_rollover && !s_hkRollover.active;
			Present(state, binding, vehicle, input,
				{s_cur->hkLive, s_cur->hkBody, s_cur->airborne}, s_cur->drivetrain.rpm);
		}
	}

	namespace RestingVehicle {
		unsigned TyreMask(unsigned id)
		{
			auto found = s_tyreStateMap.find(id);
			return found == s_tyreStateMap.end() ? 0 : found->second;
		}

		bool CurrentLift(unsigned id, float& lift)
		{
			VehicleSessionState* bank = SessionForVehicle(id);
			if (!bank && s_cur->passiveMotion && s_cur->vehRefID == id) bank = s_cur;
			if (!bank || !bank->mountSuspension.restingWheelPose) return false;
			lift = bank->wheelClearance.wheelClearanceLift;
			return true;
		}

		void InvalidateTyreVisual(unsigned id) { s_tyreVisualBase.erase(id); }
		SceneQueries::Context QueryContext() { return CurrentSceneQueryContext(); }

	}

	static bool LandscapeHeightAt(TESObjectREFR* ref, float x, float y, float* outZ)
	{
		TESObjectCELL* cell = ref ? ref->parentCell : nullptr;
		if (!cell || cell->IsInterior() || !cell->worldSpace || !outZ) return false;
		TES* tes = TES::GetSingleton();
		NiPoint2 point = {x, y};
		return tes && tes->GetTerrainHeight(&point, outZ);
	}

	void ForgetVehicleRef(UInt32 refID)
	{
		BucketLoader::Forget(refID);
		Bumpers::Forget(refID);
		Boots::Forget(refID);
		BootAccess::Forget(refID);
		KitFits::Forget(refID);
		RearLights::Forget(refID);
		if (!refID) return;
		Tracks::Forget(refID);
		TrackBeltSupport::Forget(refID);
		VehicleFlames::Forget(refID);
		TESForm* form = LookupForm(refID);
		if (form && form->typeID == kFormType_TESObjectREFR) {
			TESObjectREFR* vehicle = (TESObjectREFR*)form;
			DamageVisuals::StopSmoke(vehicle);
			DamageVisuals::StopFlames(vehicle);
		} else DamageVisuals::ForgetSmoke(refID);
		HorseTethers::Forget(refID);
		HorseTetherRest::Forget(refID);
		HorseLead::Interrupt(refID, "forgotten");
		CowboyLasso::Forget(refID);
		VehicleAccess::Forget(refID);
		ForgetVehicleService(refID);
		ParkedDiscovery::Forget(refID);
		for (int i = 0; i < 16; i++)
			if (s_liveVehicles[i] == refID) s_liveVehicles[i] = 0;
		if (s_pendingStopRefID == refID) s_pendingStopRefID = 0;
		Trailer::Forget(refID);
		//a rider walking to this ride, or holding any order aimed at it, lets go before the ride does
		RiderWalks::StopTo(refID);
		JourneyPackages::EndFor(refID);
		//a deleted temp ref's id recycles, per-vehicle state must not follow it onto
		//an unrelated future spawn
		s_parkedPoses.erase(refID);
		s_parkedMotion.erase(refID);
		ForgetDoorDamage(refID);
		s_tyreStateMap.erase(refID);
		s_tyreLeakMap.erase(refID);
		GlassDamage::Forget(refID);
		ForgetLampDamage(refID);
		HoodDamage::Forget(refID);
		VehiclePersistence::Forget(refID);
		HorseAppearance::Forget(refID);
		HorseOwnership::Forget(refID);
		WildHorses::Forget(refID);
		HorseStaminaRuntime::Forget(refID);
	}

	//split wheels sag only the rubber: the _Tire shapes are skinned to a dedicated
	//TyreXX bone (identity child of the wheel bone), scaling that bone is the only
	//write the skinned render path honours

	const char* DefaultGlassSound() { return s_cfgGlobal.sndGlass; }

	const char* DefaultHeadlampSound() { return s_cfgGlobal.sndHeadlamp; }
	void DamageMountedLamp(TESObjectREFR* veh, UInt32 side, UInt8 dead, bool announce)
	{
		VehicleSessionState* bank = SessionForVehicle(veh->refID);
		if (bank && bank->driving && bank->headlights.lightsOn) {
			SetHeadlightSideVisible(veh->refID, side, false);
			if (HeadlightPolicy::AllBroken(dead, Headlamps(bank->cfg) == 1)) {
				BankScope scope(bank);
				SetHeadlights(veh, false);
				if (announce && bank == &s_playerSession)
					CornerMessage(Headlamps(bank->cfg) == 1 ? "The headlamp is shattered." : "Both headlamps are shattered.");
			}
		}
	}

	bool DoorDamageEnabled() { return s_cfgGlobal.doorDamage; }
	bool DoorDamagePlayerDriving(UInt32 id) { return s_playerSession.driving && s_playerSession.vehRefID == id; }
	void DoorLaunchVelocity(UInt32 id, float& x, float& y)
	{
		if (VehicleSessionState* bank = SessionForVehicle(id)) {
			x = bank->planarMotion.fvWX * 70.0f;
			y = bank->planarMotion.fvWY * 70.0f;
		}
	}

	template<class T>
	static void MoveVehicleState(std::map<UInt32, T>& values, UInt32 source, UInt32 destination)
	{
		auto found = values.find(source);
		if (found == values.end()) return;
		values[destination] = found->second;
		values.erase(found);
	}

	static TESObjectREFR* ConvertOneBodySeed(Actor* actor)
	{
		if (!actor) return nullptr;
		UInt32 source = actor->refID;
		TESObjectREFR* hull = OneBody::Convert(actor);
		if (!hull) return nullptr;
		UInt32 destination = hull->refID;
		VehiclePersistence::Transfer(source, destination);
		MoveVehicleState(s_tyreStateMap, source, destination);
		MoveVehicleState(s_tyreLeakMap, source, destination);
		GlassDamage::Transfer(source, destination);
		TransferLampDamage(source, destination);
		RearLights::Transfer(source, destination);
		HoodDamage::Transfer(source, destination);
		TransferDoorDamage(source, destination);
		ParkedHullDrop(source);
		s_parkedPoses.erase(source);
		s_parkedMotion.erase(source);
		ParkedFrozenRemove(source);
		s_tyreVisualBase.erase(source);
		NoteSeenVehicle(destination);
		Log("onebody: state %08X transferred to %08X", source, destination);
		return hull;
	}

	namespace ParkedDiscoveryAccess {
		bool Occupied(UInt32 refID) { return AnySessionDriving(refID); }
		void ConvertSeed(Actor* actor) { ConvertOneBodySeed(actor); }
		void UpdateSmoke(TESObjectREFR* vehicle)
		{
			if (Config* profile = ProfileForVehicle(vehicle))
				UpdateVehicleDamageSmoke(vehicle, *profile, VehicleHealthFraction(vehicle));
		}
		UInt8 FlatMask(UInt32 refID) { return s_tyreStateMap[refID]; }
		bool GlassEnabled() { return s_cfgGlobal.glassShatter != 0; }
		bool DoorsEnabled() { return s_cfgGlobal.doorDamage != 0; }
	}

	HoodDamageAccess::Ride HoodDamageAccess::RideFor(UInt32 refID)
	{
		VehicleSessionState* bank = SessionForVehicle(refID);
		return bank ? Ride{bank->driving, bank->planarMotion.fvWX, bank->planarMotion.fvWY} : Ride{};
	}

	void HoodDamageAccess::ResetTearTimer(UInt32 refID)
	{
		if (VehicleSessionState* bank = SessionForVehicle(refID))
			bank->hoodDamage.tearTimer = 0;
	}

	UInt32 HoodDamageAccess::LegacyPropFormID()
	{
		return SharedVehicleForm(0x000B24);
	}

	const char* HoodDamageAccess::DefaultTearSound() { return s_cfgGlobal.sndHoodTear; }

	bool ProjectileImpactAccess::Enabled(Part part)
	{
		switch (part) {
			case Part::Glass: return s_cfgGlobal.glassShatter;
			case Part::Door: return s_cfgGlobal.doorDamage;
			case Part::Hood: return s_cfgGlobal.hoodDamage;
			case Part::Tyres: return s_cfgGlobal.tyrePop;
		}
		return false;
	}

	//projectile impacts carry the exact hit position, the only trigger that works on the
	//player's own potshots, pacified vehicles have ignore-friendly-hits so no health moves
	constexpr UInt32 kHorsePainCooldownMs = 650;
	struct HorsePainGate {
		UInt32 refID = 0;
		UInt32 lastTick = 0;
	};
	static HorsePainGate s_horsePainGates[16];
	static UInt32 s_horsePainEvict = 0;

	static bool AdmitHorsePain(UInt32 refID, UInt32 now)
	{
		if (!refID) return false;
		for (HorsePainGate& gate : s_horsePainGates) {
			if (gate.refID != refID) continue;
			if (now - gate.lastTick < kHorsePainCooldownMs) return false;
			gate.lastTick = now;
			return true;
		}
		for (HorsePainGate& gate : s_horsePainGates) {
			if (gate.refID) continue;
			gate.refID = refID;
			gate.lastTick = now;
			return true;
		}
		HorsePainGate& gate = s_horsePainGates[s_horsePainEvict++ & 15];
		gate.refID = refID;
		gate.lastTick = now;
		return true;
	}

	template<typename Visitor>
	static void VisitKnownVehicleIDs(Visitor&& visit)
	{
		if (s_playerSession.driving) visit(s_playerSession.vehRefID);
		for (UInt32 i = 0; i < kMaxAiSessions; i++)
			if (s_aiSessions[i].driving) visit(s_aiSessions[i].vehRefID);
		ParkedDiscovery::Visit([](UInt32 id, void* context) {
			(*static_cast<std::remove_reference_t<Visitor>*>(context))(id);
		},
			&visit);
		for (auto& pm : s_parkedMotion) visit(pm.first);
		for (int i = 0; i < 16; i++) visit(s_liveVehicles[i]);
		UInt32 after = 0;
		UInt32 hullIDs[64];
		for (;;) {
			UInt32 count = OneBody::CopyHullRefsAfter(after, hullIDs, 64);
			if (!count) break;
			after = hullIDs[count - 1];
			for (UInt32 i = 0; i < count; i++) visit(hullIDs[i]);
		}
	}

	void VehicleFlameAccess::VisitKnown(void (*visit)(UInt32, void*), void* context)
	{
		VisitKnownVehicleIDs([&](UInt32 refID) { visit(refID, context); });
	}

	bool VehicleProjectileAccess::ProbeFlameRay(const NiVector3& from, const NiVector3& to,
		UInt32 filterInfo, float& fraction, TESObjectREFR*& owner)
	{
		return SceneQueries::ProbeRay({s_hkBody, 0, nullptr},
			{from, to, filterInfo, true}, {&fraction, nullptr, &owner});
	}

	//big rigs leave their wheels outside the creature collision, the shot lands on the
	//terrain behind with a foreign ref, sweep the vehicles we know about by distance
	TESObjectREFR* NearestKnownVehicle(const NiVector3& pos, float maxDist)
	{
		TESObjectREFR* best = nullptr;
		float bestD2 = maxDist * maxDist;
		auto consider = [&](UInt32 refID) {
			if (!refID) return;
			TESForm* form = LookupForm(refID);
			TESObjectREFR* veh = form && form->typeID == kFormType_TESObjectREFR
				? (TESObjectREFR*)form
				: nullptr;
			if (!veh || !veh->parentCell || veh->GetDisabled()) return;
			if (veh->IsActor()) {
				if (((Actor*)veh)->GetDead() || !IsRegisteredVehicleActor(veh)) return;
			} else if (!OneBody::IsHull(veh->refID) || OneBody::Health(veh->refID) <= 0)
				return;
			float dx = pos.x - veh->position.x, dy = pos.y - veh->position.y,
				  dz = pos.z - veh->position.z;
			float d2 = dx * dx + dy * dy + dz * dz;
			if (d2 < bestD2) {
				bestD2 = d2;
				best = veh;
			}
		};
		VisitKnownVehicleIDs(consider);
		return best;
	}

	bool VehicleFlameAccess::IsSource(TESObjectREFR* veh, Projectile* proj)
	{
		if (veh && proj && TankFlameStream::IsSource(veh->refID, proj)) return true;
		return veh && proj
			&& proj->sourceRef == (TESObjectREFR*)PlayerCharacter::GetSingleton()
			&& s_playerSession.driving && s_playerSession.vehRefID == veh->refID;
	}

	//the flame cloud spreads about two widths past the impact point

	//a fright while ridden: standing, the horse rears first, then it bolts away from
	//the source for a few seconds with the reins only half heeded. a horse with
	//nobody on it is left to the engine's own flee state
	static void FrightenLivingMount(Actor* mount, const NiVector3* source, float strength,
		const char* why)
	{
		MountTemperament::Frighten(s_cur->mountTemperament, mount, source, strength, why,
			{s_driving, s_cfg.livingMount != 0, s_heading, !s_cfg.mountGhoul});
	}

	bool ExplosionDamageAccess::DamageEnabled() { return s_cfgGlobal.combatDamage; }
	float ExplosionDamageAccess::DamageMultiplier() { return s_cfgGlobal.combatDamageMult; }

	void ExplosionDamageAccess::FrightenRiddenMounts(const NiVector3& origin, float radius)
	{
		//a ridden horse inside the blast is frightened whether or not it was hurt
		VehicleSessionState* banks[1 + kMaxAiSessions];
		banks[0] = &s_playerSession;
		for (UInt32 i = 0; i < kMaxAiSessions; i++) banks[1 + i] = &s_aiSessions[i];
		for (UInt32 i = 0; i < 1 + kMaxAiSessions; i++) {
			VehicleSessionState* bank = banks[i];
			if (!bank->driving || !bank->cfg.livingMount || !bank->vehRefID) continue;
			TESForm* form = LookupForm(bank->vehRefID);
			Actor* mount = form && form->IsActor() ? (Actor*)form : nullptr;
			if (!mount || !mount->parentCell) continue;
			float dx = mount->position.x - origin.x, dy = mount->position.y - origin.y,
				  dz = mount->position.z - origin.z;
			float distance = sqrtf(dx * dx + dy * dy + dz * dz);
			float reach = radius * 1.5f + 200.0f;
			if (distance > reach) continue;
			BankScope scope(bank);
			FrightenLivingMount(mount, &origin, 1.0f - distance / reach * 0.6f, "blast");
		}
	}

	//component fallbacks use the reticle because lodged projectiles can report stale refs

	//average wheel-bottom height above ground, corrected for any Base offset already applied,
	//so it always expresses the rig's rest-pose hover regardless of current state
	float RestHover(TESObjectREFR* veh, const Config& c, const float* ground)
	{
		return MountSuspension::RestHover(s_cur->mountSuspension, veh, c, ground);
	}

	static UInt8* ApplyChassisLean(TESObjectREFR* veh, float pitch, float roll, float zOff,
		float fwdOff, float latOff)
	{
		Config* p = ProfileForVehicle(veh);
		if (p ? p->nodeWheels : s_cfg.nodeWheels) {
			if (UInt8* root = GetVehicleNode(veh)) return NodeLean(root, pitch, roll, zOff, fwdOff, latOff);
			return nullptr;
		}
		ApplyChassisLeanImpl(veh, pitch, roll, zOff);
		return nullptr;
	}

	//registered bases join the player faction at load, making ignore-friendly-hits effective
	static void PacifyVehicle(Actor* veh)
	{
		veh->flags |= TESObjectREFR::kFlags_IgnoreFriendlyHits;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		bool playerTarget = pc && pc->combatTarget == veh;
		if (veh->isInCombat || veh->combatTarget || playerTarget) {
			veh->StopCombat(nullptr);
			if (playerTarget) Log("vehicle %08X removed from player combat targets", veh->refID);
		}
	}

	void ApplyWheelSteer(TESObjectREFR* veh, float steer, float dt)
	{
		WheelPose::Steer(s_cur->wheelPose, s_cfg, veh, steer, dt);
	}

	static void SyncVehicleNode(Actor* veh)
	{
		SyncVehicleNode(veh, veh->rotation.z);
	}

	using StartThreadsFn = int(__thiscall*)(void*);
	using RunTasksFn = float*(__thiscall*)(float*);
	static StartThreadsFn s_originalStartThreads = nullptr;
	static RunTasksFn s_originalRunTasks = nullptr;
	static CallDetour s_parkedStartThreadsDetour;
	static CallDetour s_parkedRunTasksDetour;

	using PlayKnockAnimFn = int(__thiscall*)(Actor*);
	static PlayKnockAnimFn s_originalPlayKnockAnim = nullptr;
	static CallDetour s_knockAnimDetour;

	//Actor::Update's knocked branch fetches the actor's knock or death sequence and
	//plays it unchecked. vehicle rigs author no knock kfs, the fetch returns null and
	//0x48FEF0 dereferences it on the ai worker thread, so the one call site skips
	//registered vehicles. runs on the actor's own servicing thread, reads only the
	//registration and atomic death-hold lists
	static int __fastcall PlayKnockAnimHook(Actor* actor, void*)
	{
		if (actor && (IsWorkerVehicleBase(actor->baseForm) || HorseMount::HoldsDeathRagdoll(actor->refID) || HorseFalls::Holds(actor->refID))) return 0;
		return s_originalPlayKnockAnim(actor);
	}

	static CallDetour s_refUnlinkDetour;
	typedef void(__thiscall* RefUnlinkFn)(void*, TESObjectREFR*);
	static RefUnlinkFn s_originalRefUnlink = nullptr;
	//developer builds only: 0x992920 skips the process unlink while
	//the save/load flag is up, an actor freed then stays listed and a later ref
	//dtor walks the freed entry, so name every actor dying inside the window
	static void __fastcall RefUnlinkLogHook(void* mgr, void*, TESObjectREFR* ref)
	{
		UInt8* slm = *(UInt8**)0x11DDF38; //BGSSaveLoadGame instance
		if (ref && slm && (*(UInt32*)(slm + 0x244) & 2) && ref->IsActor())
			Log("load-window actor dtor: ref %08X base %08X", ref->refID,
				ref->baseForm ? ref->baseForm->refID : 0);
		if (s_originalRefUnlink) s_originalRefUnlink(mgr, ref);
	}

	//ai driver bodies re-pose in the same publication window the companion passenger
	//uses, the drive camera hook only fires while the player drives so an on-foot
	//spectator never saw them
	static void ApplyAiDriverVisuals()
	{
		static UInt32 s_diagCount = 0;
		bool diag = ++s_diagCount >= 240; //dev diagnostic
		if (diag) s_diagCount = 0;
		//a fresh pose frame so the rider deltas restore before they compose again,
		//the camera hook stamps its own frame for the player and any pass it runs
		BeginRiderPoseFrame();
		for (UInt32 i = 0; i < kMaxAiSessions; i++) {
			if (!s_aiSessions[i].driving) continue;
			BankScope scope(&s_aiSessions[i]);
			Actor* driver = CurrentDriverActor();
			bool applied = false;
			if (AiRiderActive(i)) {
				if (driver && driver != (Actor*)PlayerCharacter::GetSingleton())
					ApplyAiRiderVisual(i, driver);
				applied = true;
			} else if (HorseMount::AiActive(i)) applied = true; //the camera hook pins the saddle rider
			else if (s_cur->seatedRiderActive && driver
				&& driver != (Actor*)PlayerCharacter::GetSingleton())
				applied = ApplySeatedRiderVisual(driver);
			//an enclosed hull with no driver seat hides its driver as it hides the player
			else if (driver && driver != (Actor*)PlayerCharacter::GetSingleton() && !HasExposedRider(s_cfg)) {
				if (NiNode* root = driver->GetRefNiNode()) root->SetHidden(true);
			}
			if (diag)
				Log("driver visual diag s%u: active %d drv %08X node %d worldValid %d applied %d",
					i, s_cur->seatedRiderActive ? 1 : 0, driver ? driver->refID : 0,
					driver && driver->GetRefNiNode() ? 1 : 0,
					s_cur->seatedRiderWorldValid ? 1 : 0, applied ? 1 : 0);
		}
	}

	static int __fastcall ParkedStartThreadsHook(void* manager, void*)
	{
		SeatNodeEpoch::Begin();
		Boarding::Present();
		LateUpdateCompanionRide();
		ApplyCompanionPassengerVisual();
		ApplyAiDriverVisuals();
		ParkedDiscovery::StageRoots();
		TraceCameraHandoff("publish-startthreads");
		return s_originalStartThreads(manager);
	}

	static float* __fastcall ParkedRunTasksHook(float* manager, void*)
	{
		SeatNodeEpoch::Begin();
		Boarding::Present();
		LateUpdateCompanionRide();
		ApplyCompanionPassengerVisual();
		ApplyAiDriverVisuals();
		ParkedDiscovery::StageRoots();
		TraceCameraHandoff("publish-runtasks");
		return s_originalRunTasks(manager);
	}

	static TESObjectREFR* GetCrosshairRef()
	{
		UInt8* intfc = *(UInt8**)kAddr_InterfaceManager;
		return intfc ? *(TESObjectREFR**)(intfc + kIntfcMgrOff_CrosshairRef) : nullptr;
	}

	bool KeyHeld(UInt32 scancode)
	{
		if (!scancode || scancode >= 256) return false;
		if (ConsoleIsOpen()) return false; //console open, keys are typing
		return MountInput::KeyHeld(scancode);
	}

	static HorsePetApproach::ReleaseGate s_mountedPatInput;
#if DRIVABLES_RAIL
	bool HorseWhistleDriving() { return s_driving || TrainCab::OwnsInput(); }
#else
	bool HorseWhistleDriving() { return s_driving; }
#endif
	bool HorseWhistleMounting() { return s_mountPhase != 0; }
	bool HorseWhistleRidden(UInt32 id) { return AnySessionDriving(id); }
	void PlayHorseWhistleSound()
	{
		SoundPlayback::PlayRandomFromFolder(CurrentSoundSource(),
			"Data\\Sound\\fx\\drivables\\hap_horse\\whistle\\", 1.0f, nullptr, false);
	}

	void HorseWhistleViewForward(PlayerCharacter* player, float& x, float& y)
	{
		if (s_lastCameraValid) {
			const float* transform = s_lastCameraWorldRotate;
			x = transform[0];
			y = transform[3];
		} else {
			x = sinf(player->rotation.z);
			y = cosf(player->rotation.z);
		}
		float length = sqrtf(x * x + y * y);
		if (length > 0.001f && std::isfinite(length)) {
			x /= length;
			y /= length;
		} else {
			x = sinf(player->rotation.z);
			y = cosf(player->rotation.z);
		}
	}

	void HorseLook::CaptureInput()
	{
		OSInputGlobals* input = OSInputGlobals::GetSingleton();
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		UInt32 vehicle = s_playerSession.driving && s_playerSession.cfg.livingMount
				&& !s_playerSession.transition.phase
			? s_playerSession.vehRefID
			: 0;
		bool allowed = vehicle && input && ui && ui->currentMode == 1
			&& !ConsoleIsOpen() && !ConfigMenu::IsOpen()
			&& !VATSCameraData::Get()->mode && !s_cameraTransition.active;
		bool down = allowed && RideControls::Held(RideControls::Action::FreeLook);
		bool changed = down != state.held;
		state.Capture(vehicle, down, changed || state.owner != vehicle ? GetTickCount() : 0, allowed);
		if (allowed) SuppressMappedControl(input, eCtrlID_TogglePOV);
		if (changed) Log("mount: mapped free look %s", down ? "held" : "released");
	}

	static bool s_mountedCareHoldPending = false;
	static bool s_mountedCareKeyPrev = false;
	static UInt32 s_mountedCareHoldStarted = 0;

	static bool PerformMountedHorseCare()
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!s_driving || !MountAbility::Care(s_cfg)) return false;
		Actor* horse = ResolveWhistleHorse(s_vehRefID);
		if (!player || !horse || player->GetDead() || horse->GetDead()
			|| player->GetHasKnockedState() || horse->GetHasKnockedState()
			|| s_livingMountSwimming || s_livingMountJumping
			|| ActorInWater(player) || ActorInWater(horse)) {
			char message[80];
			CornerMessage(MountNoun::Expand("Wait until you and the {mount} are safe to pet it.", s_cfg.mountNoun, message));
			return true;
		}
		const UInt32 id = horse->refID;
		auto ride = HorseMount::ReactionState(id);
		if (HorseReactions::VoicePreferred(id, ride, player->pcInCombat || horse->IsInCombat(false) || s_cur->mountTemperament.seconds > 0)) {
			auto continuation = RideContinuation::CapturePlayer(horse);
			if (HorseReactions::VoiceCalm(id, player->refID, !s_mountPhase && s_cur->mountTemperament.seconds > 0) && RideContinuation::CurrentPlayer(continuation))
				MountTemperament::Soothe(s_playerSession.mountTemperament);
		} else if (HorseMount::PatActive()) {
			HorseMount::CancelPat("key");
		} else if (!ride.still || HorseReactions::Reassuring(id)) HorseReactions::MovingPat(id, player->refID);
		else if (HorseMount::RequestPat(player)) s_mountedPatInput = {};
		return true;
	}

	static void UpdateMountedHorseCareHold(InterfaceManager* ui)
	{
		bool gameplay = ui && ui->currentMode == 1 && !ui->pipBoyMode
			&& !ConfigMenu::IsOpen() && !ConsoleIsOpen() && !HorseCommandMenu::IsOpen();
		bool mounted = gameplay && s_playerSession.driving && s_playerSession.driveActive
			&& s_playerSession.cfg.livingMount && !s_mountPhase;
		bool held = RideControls::Held(RideControls::Action::HorseCare);
		bool pressed = mounted && held && !s_mountedCareKeyPrev;
		s_mountedCareKeyPrev = held;
		if (!mounted) {
			s_mountedCareHoldPending = false;
			return;
		}
		if (pressed) {
			s_mountedCareHoldPending = true;
			s_mountedCareHoldStarted = GetTickCount();
			return;
		}
		if (!s_mountedCareHoldPending) return;
		if (!held) {
			s_mountedCareHoldPending = false;
			PerformMountedHorseCare();
			return;
		}
		if (GetTickCount() - s_mountedCareHoldStarted >= 350) {
			s_mountedCareHoldPending = false;
			if (Actor* horse = ResolveWhistleHorse(s_playerSession.vehRefID))
				OpenMountedHorseCommandMenu(horse);
		}
	}

	bool TryHorseCareKey()
	{
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (s_driving) {
			if (!s_cfg.livingMount) return false;
			//when triggered by hold-vs-tap handler on horseback, eat initial press so hold can open the wheel
			if (s_mountedCareHoldPending) return true;
			return PerformMountedHorseCare();
		}
		Actor* horse = ResolveWhistleHorse(HorseOwnership::ActiveHorseRefID());
		if (!player || !horse || player->parentCell != horse->parentCell) return false;
		const Config* profile = ProfileForVehicle(horse);
		if (!profile || !MountAbility::Care(*profile)) return false;
		float distance = HorseWhistleDistance(player, horse);
		if (!std::isfinite(distance) || distance > HorsePetApproach::kMaximumDistance) return false;
		BeginHorsePetting(horse);
		Hints::Used("foot.pet");
		return true;
	}

	static UInt32 MountedPatControls(OSInputGlobals* input)
	{
		UInt32 down = 0;
		if (s_actions.throttle > 0.05f) down |= 1u << eCtrlID_Forward;
		if (s_actions.reverse > 0.05f) down |= 1u << eCtrlID_Backward;
		if (s_actions.steer < -0.05f) down |= 1u << eCtrlID_Left;
		if (s_actions.steer > 0.05f) down |= 1u << eCtrlID_Right;
		if (s_actions.boost) down |= 1u << eCtrlID_Run;
		if (RideControls::Held(RideControls::Action::Jump)) down |= 1u << eCtrlID_Jump;
		if (RideControls::Held(RideControls::Action::Horn)) down |= 1u << eCtrlID_Activate;
		if (RideControls::Held(RideControls::Action::WeaponToggle)) down |= 1u << eCtrlID_ReadyItem;
		if (input && RideControls::ControlHeld(eCtrlID_Attack)) down |= 1u << eCtrlID_Attack;
		if (input && RideControls::ControlHeld(eCtrlID_AimBlock)) down |= 1u << eCtrlID_AimBlock;
		return down;
	}

	static void UpdateHorseGunfire()
	{
		HorseGunfire::Shot shots[HorseGunfire::kCapacity];
		unsigned count = HorseGunfire::Drain(shots);
		constexpr UInt32 kSilentSoundLevel = 2;
		for (unsigned i = 0; i < count; i++) {
			TESForm* actorForm = LookupForm(shots[i].actor);
			TESForm* weaponForm = LookupForm(shots[i].weapon);
			if (!actorForm || !actorForm->IsActor() || !weaponForm
				|| weaponForm->typeID != kFormType_TESObjectWEAP) continue;
			Actor* actor = (Actor*)actorForm;
			TESObjectWEAP* weapon = (TESObjectWEAP*)weaponForm;
			if (!actor->parentCell || actor->IsDeleted() || weapon->soundLevel == kSilentSoundLevel
				|| !HorseGunPose::SupportsWeapon(weapon)) continue;
			ContChangesEntry* entry = actor->baseProcess ? actor->baseProcess->GetWeaponInfo() : nullptr;
			if (entry && entry->weapon == weapon
				&& (entry->HasWeaponMod(TESObjectWEAP::kWeaponModEffect_Silence)
					|| entry->HasWeaponMod(TESObjectWEAP::kWeaponModEffect_Suppressor))) continue;
			NiVector3 origin = actor->position;
			TESObjectCELL* cell = actor->parentCell;
			VehicleSessionState* banks[1 + kMaxAiSessions];
			banks[0] = &s_playerSession;
			for (unsigned n = 0; n < kMaxAiSessions; n++) banks[n + 1] = &s_aiSessions[n];
			for (auto* bank : banks) {
				if (!bank->driving || !bank->cfg.livingMount) continue;
				Actor* horse = ResolveWhistleHorse(bank->vehRefID);
				if (!horse || !HorseWhistleSameSpace(actor, horse)) continue;
				float dx = horse->position.x - origin.x, dy = horse->position.y - origin.y;
				float dz = horse->position.z - origin.z;
				float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
				if (distance >= 1800.0f) continue;
				BankScope scope(bank);
				FrightenLivingMount(horse, &origin, 0.55f * (1.0f - distance / 1800.0f), "gunfire");
			}
			RideMischief::OnGunshot(origin, cell, 1800.0f);
			if (HorsePettingRefID()) {
				Actor* horse = ResolveWhistleHorse(HorsePettingRefID());
				if (horse && horse->parentCell == cell) {
					float dx = horse->position.x - origin.x, dy = horse->position.y - origin.y;
					if (dx * dx + dy * dy < 1800.0f * 1800.0f)
						StopHorsePetting(false, "gunfire");
				}
			}
			if (HorseLead::Active()) {
				Actor* horse = ResolveWhistleHorse(HorseLead::HorseRefID());
				if (horse && horse->parentCell == cell) {
					float dx = horse->position.x - origin.x, dy = horse->position.y - origin.y;
					if (dx * dx + dy * dy < 1800.0f * 1800.0f) {
						char message[96];
						HorseLead::Stop("gunfire", true,
							MountNoun::Expand("Your {mount} pulled free at the gunshot.", MountAbility::Noun(ProfileForVehicle(horse)), message));
					}
				}
			}
		}
	}

	bool BeginHorseCommandMount(UInt32 refID)
	{
		Actor* horse = ResolveWhistleHorse(refID);
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!horse || !player || s_driving || s_mountPhase || horse->IsDeleted() || horse->GetDead()
			|| (AnySessionDriving(refID) && !VehicleInteractionAccess::AiRideHandsOver(refID))) {
			Log("horse wheel: ride %08X no longer available", refID);
			return false;
		}
		if (LivingMountHostile(horse)) {
			CornerMessage("It shies away.");
			return false;
		}
		if (ActorInWater(horse) || ActorInWater(player)) {
			CornerMessage("You cannot ride while submerged.");
			return false;
		}
		if (!HorseOwnership::RequestMount(horse)) return false;
		if (HorseLead::Active(refID)) HorseLead::Stop("mount", false);
		if (HorseFeedingRefID() == refID)
			StopHorseFeeding(true, "mount");
		ReleaseHorseWaitForInteraction(refID);
		if (HorseWhistleRefID() == refID)
			ClearHorseWhistle(true, "mount");
		if (HorseFollowRefID() == refID)
			ClearHorseFollowPackage(true, "mount");
		if (HorseIsTethered(horse)) HorseTethers::Release(horse);
		if (!LivingMountTakeable(horse)) {
			Log("horse wheel: ride %08X unavailable after release", refID);
			return false;
		}
		BeginMount(horse);
		return true;
	}

	bool HorseCareDriving() { return s_driving; }
	bool HorseCareMountedRidden(UInt32 refID)
	{
		return refID && s_playerSession.driving && s_playerSession.driveActive
			&& s_playerSession.cfg.livingMount && !s_mountPhase
			&& s_playerSession.vehRefID == refID;
	}
	static char s_careReason[96];

	const char* HorseCareMountedBlockReason(UInt32 refID, bool saddlebags)
	{
		if (!HorseCareMountedRidden(refID)) return "This action is unavailable right now.";
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		Actor* horse = ResolveWhistleHorse(refID);
		if (!pc || !horse || pc->GetDead() || horse->GetDead()
			|| pc->GetHasKnockedState() || horse->GetHasKnockedState()
			|| pc->pcInCombat || horse->IsInCombat(false) || LivingMountHostile(horse))
			return MountNoun::Expand("Wait until you and your {mount} are out of combat.", s_playerSession.cfg.mountNoun, s_careReason);
		if (s_livingMountSwimming || s_livingMountJumping || s_livingMountAirSeconds > 0
			|| ActorInWater(pc) || ActorInWater(horse))
			return MountNoun::Expand("Wait until your {mount} is steady on solid ground.", s_playerSession.cfg.mountNoun, s_careReason);
		float speed = std::fabs(s_playerSession.planarMotion.speed);
		if (saddlebags) {
			float walkMax = s_playerSession.cfg.animSpeedBase > 20.0f
				? s_playerSession.cfg.animSpeedBase + 25.0f
				: 155.0f;
			if (speed > walkMax) return "Slow to a walk or stop to reach the saddlebags.";
		} else {
			float trotMax = s_playerSession.cfg.mountRunAnimSpeed > 20.0f
				? s_playerSession.cfg.mountRunAnimSpeed + 35.0f
				: 280.0f;
			if (speed > trotMax) return "Slow to a trot or stop first.";
		}
		return nullptr;
	}
	bool HorseCareMountedDismount()
	{
		if (!s_playerSession.driving || !s_playerSession.cfg.livingMount || s_mountPhase)
			return false;
		BankScope player(&s_playerSession);
		RideTransition::BeginExit(s_cur->transition);
		return true;
	}
	static bool TryBeginHorseTether(Actor* horse, TESObjectREFR* post);

	bool HorseCareMountedHitch(UInt32 refID)
	{
		if (!HorseCareMountedRidden(refID)) return false;
		Actor* horse = ResolveWhistleHorse(refID);
		TESObjectREFR* post = horse ? HorseTethers::NearestPost(horse) : nullptr;
		return post && TryBeginHorseTether(horse, post);
	}
	bool HorseCareMounting() { return s_mountPhase != 0; }
	bool HorseCareMounting(UInt32 refID)
	{
		return refID && RideTransition::Requested(s_playerSession.transition, refID);
	}
	bool HorseCareStaminaEnabled() { return s_cfg.mountStamina; }
	UInt32 HorseCareMovingHorse()
	{
		return s_playerSession.driving && s_playerSession.cfg.livingMount
				&& std::fabs(s_playerSession.planarMotion.speed) > 30.0f
				&& s_playerSession.mountTemperament.seconds <= 0
			? s_playerSession.vehRefID
			: 0;
	}
	float HorseCareRestingStamina(Actor* horse)
	{
		if (horse && s_playerSession.driving && s_playerSession.cfg.livingMount
			&& s_playerSession.vehRefID == horse->refID && s_playerSession.livingMountStamina.initialized)
			return s_playerSession.livingMountStamina.current;
		return RestingHorseStaminaNow(horse);
	}
	float HorseCareFeedStamina(Actor* horse, float amount)
	{
		if (horse && s_playerSession.driving && s_playerSession.cfg.livingMount
			&& s_playerSession.vehRefID == horse->refID) {
			if (!s_playerSession.cfg.mountStamina) return kHorseStaminaCapacity;
			auto& st = s_playerSession.livingMountStamina;
			if (!st.initialized) HorseStamina::Begin(st, kHorseStaminaCapacity, kHorseStaminaCapacity);
			st.current = HorseStamina::Clamp(st.current + amount, 0.0f, kHorseStaminaCapacity);
			if (st.exhausted && st.current >= kHorseStaminaCapacity * s_playerSession.cfg.mountStaminaResume)
				st.exhausted = false;
			return st.current;
		}
		return RestoreHorseFeedStamina(horse, amount);
	}

	static bool RaceAttackHeld()
	{
		if (s_aiDriving || !s_cfg.bicycle || s_cfg.motorcycle || !Racing::Active()) return false;
		return RideControls::Held(RideControls::Action::Kick);
	}

	static DriveActions SampleDriveActions()
	{
		return PlayerDriveInput::Sample(s_cfg, s_driving, s_cur->planarMotion.speed);
	}

	static DrivingDynamics::Parameters DynamicsParameters()
	{
		return BuildDynamicsParameters(s_cfg, !s_cur->passiveMotion);
	}

	void ResetDynamicsState(UInt32 baseFormID)
	{
		DynamicsDiagnostics::Reset(baseFormID);
		s_cur->loadWindow = DynamicsDiagnostics::LoadWindow();
		s_stability = DrivingDynamics::StabilityState();
		DrivingDynamics::Parameters p = DynamicsParameters();
		DrivingDynamics::Reset(s_dynamics, p);
	}
	bool ResumeRaceMotion(UInt32 vehicle, float speed, float dt)
	{
		VehicleSessionState* bank = SessionForVehicle(vehicle);
		if (!bank || !IsAiBank(bank) || !bank->driving || !bank->driveActive
			|| bank->rideSource != kRide_Race || !bank->cfg.oneBody
			|| !std::isfinite(speed) || speed < 0 || speed > 48 || !std::isfinite(dt) || !(dt > 0)) return false;
		BankScope scope(bank);
		TESObjectREFR* veh = ResolveVehicleRef();
		if (!veh || !HkFramePrep(veh, dt) || !HkActive() || s_hkFrame.upDot < .9f) return false;
		NiNode* root = veh->GetRefNiNode();
		if (!root) return false;
		const NiVector3& visual = root->m_transformWorld.translate;
		float dx = visual.x - veh->position.x, dy = visual.y - veh->position.y;
		float heading = veh->rotation.z + 1.57079633f;
		//native relocation publishes the scene on the next physics step.
		if (dx * dx + dy * dy > 512 * 512 || std::fabs(visual.z - veh->position.z) > 160
			|| s_hkFrame.fwdX * std::sin(heading) + s_hkFrame.fwdY * std::cos(heading) < .995f) return false;
		DrivingDynamics::Parameters p = DynamicsParameters();
		DrivingDynamics::Reset(s_dynamics, p);
		UInt32 gear = 1, count = DrivingDynamics::GearCount(p);
		while (gear < count && DrivingDynamics::RoadCoupledRPM(speed, p.wheelRadiusR, p.gearRatio[gear - 1] * p.finalDrive) > p.shiftUpFullRPM) ++gear;
		s_dynamics.gear = s_dynamics.pendingGear = s_dynamics.shiftFromGear = gear;
		s_dynamics.forward = speed;
		s_dynamics.engineOmega = DrivingDynamics::RPMToOmega(DrivingDynamics::Clamp(
			DrivingDynamics::RoadCoupledRPM(speed, p.wheelRadiusR, p.gearRatio[gear - 1] * p.finalDrive),
			p.engineIdleRPM, p.engineMaxRPM));
		for (UInt32 w = 0; w < DrivingDynamics::kPatchCount; ++w)
			s_dynamics.patch[w].wheelOmega = speed / (w < 2 ? p.wheelRadiusF : p.wheelRadiusR);
		float forward = s_hkFrame.fwdX * s_cur->planarMotion.fvWX + s_hkFrame.fwdY * s_cur->planarMotion.fvWY;
		float left = s_hkFrame.leftX * s_cur->planarMotion.fvWX + s_hkFrame.leftY * s_cur->planarMotion.fvWY;
		HkApplyDriveDeltas(speed, 0, 0, forward, left, 0, 0);
		s_cur->planarMotion.fvWX = s_hkFrame.fwdX * speed;
		s_cur->planarMotion.fvWY = s_hkFrame.fwdY * speed;
		s_heading = s_hkFrame.heading;
		s_cur->planarMotion.speed = speed * 70;
		s_cur->planarMotion.prevSpeedCmd = s_cur->planarMotion.speed;
		s_trueHorizMS = speed;
		s_trueWX = s_cur->planarMotion.fvWX;
		s_trueWY = s_cur->planarMotion.fvWY;
		s_prevPos = veh->position;
		s_fLastX = veh->position.x;
		s_fLastY = veh->position.y;
		s_fLastZ = veh->position.z;
		s_cur->drivetrain.rpm = DrivingDynamics::OmegaToRPM(s_dynamics.engineOmega);
		Log("race: rolling resume car %08X speed %.2f gear %u rpm %.0f", vehicle, speed, gear, s_cur->drivetrain.rpm);
		return true;
	}

	static void StartDriving(TESObjectREFR* veh, bool resume = false);
	static void StopDriving(bool placeAtVehicle, bool audioFade = false,
		bool deferPlayerHandoff = false, bool retainVehicleMotion = false,
		const NiVector3* exitOverride = nullptr);
	static void AiSessionClosed();
	static bool AiRideCanStepOff(VehicleSessionState* bank, bool pullingUp);
	static void AiHorseSeatHold(UInt32 index, Actor* mount, float dt);
	static void SetRiderCapsuleCollision(Actor* rider, Actor* mount, bool ignorePartner);
	static float MountSeatHeight(bool firstPerson, float saddleHeight);

	static bool HopperHighestGroundGap(const TESObjectREFR* veh, float& gap)
	{
		if (!veh || !std::isfinite(veh->position.z)) return false;
		float highest = 0;
		bool valid = false;
		for (int w = 0; w < 4; w++) {
			if (!s_fPhHit[w] || !std::isfinite(s_cur->springs.fGndZ[w])) continue;
			if (!valid || s_cur->springs.fGndZ[w] > highest) highest = s_cur->springs.fGndZ[w];
			valid = true;
		}
		if (!valid) return false;
		gap = veh->position.z - highest;
		return std::isfinite(gap);
	}

	static BailoutSnapshot CaptureBailout(TESObjectREFR* veh)
	{
		BailoutSnapshot snapshot;
		VehicleBailout::Vector3 linear = {s_cur->planarMotion.fvWX, s_cur->planarMotion.fvWY, s_fVertVel};
		VehicleBailout::Vector3 angular;
		if (HkActive()) {
			const hkVector4& av = ((hkpRigidBody*)s_hkBody)->motion.angVelocity;
			angular = {av.x, av.y, av.z};
		} else {
			constexpr float degToRad = 0.0174532925f;
			float sh = sinf(s_heading), ch = cosf(s_heading);
			float roll = s_tumble.rollRate * degToRad;
			float pitch = s_tumble.pitchRate * degToRad;
			angular.x = sh * roll - ch * pitch;
			angular.y = ch * roll + sh * pitch;
			angular.z = s_tumble.yawRate * degToRad;
			float measured = sqrtf(s_trueWX * s_trueWX + s_trueWY * s_trueWY
				+ s_trueVzMS * s_trueVzMS);
			if (VehicleBailout::Finite(measured) && measured > VehicleBailout::Length(linear))
				linear = {s_trueWX, s_trueWY, s_trueVzMS};
		}
		snapshot.outward = {
			sinf(s_heading - 1.57079633f),
			cosf(s_heading - 1.57079633f),
			0};
		float sideUnits = s_cfg.exitSideOffset + VehicleBailout::kSideExtraGameUnits;
		if (veh) {
			snapshot.exitPosition = veh->position;
			snapshot.exitPosition.x += snapshot.outward.x * sideUnits;
			snapshot.exitPosition.y += snapshot.outward.y * sideUnits;
			snapshot.exitPosition.z += 20.0f;
			snapshot.exitPositionValid = true;
		}
		float side = sideUnits / 70.0f;
		VehicleBailout::Vector3 offset = {
			snapshot.outward.x * side,
			snapshot.outward.y * side,
			20.0f / 70.0f};
		snapshot.velocity = VehicleBailout::ExitPointVelocity(linear, angular, offset);
		bool airborne = s_airborne || s_landingGate.flight;
		//a hover craft at the skids is technically airborne but the door is a door,
		//the freefall handoff is for genuine height
		if (airborne && s_cfg.hoverBike && s_cur->flight.supportEverSeen
			&& s_cur->flight.supportGap < 200.0f)
			airborne = false;
		//a routine hop is not a cliff jump, the freefall handoff needs genuine height
		float hopperGap = 0;
		if (airborne && s_cfg.hopper && HopperHighestGroundGap(veh, hopperGap)
			&& HopperDynamics::LowExitHeight(true, hopperGap))
			airborne = false;
		bool unsettled = s_rollover || s_hkRollover.active || HkRolled();
		snapshot.outcome = VehicleBailout::Classify(
			VehicleBailout::Length(snapshot.velocity), unsettled, airborne);
		if (snapshot.outcome.kind == VehicleBailout::kFreefall && s_cfg.hangGlider && veh) {
			//drop cleanly underneath the 640-unit delta wing rather than sideways through the sail
			float drop = 115.0f;
			if (s_cur->flight.supportEverSeen && std::isfinite(s_cur->flight.supportGap)) {
				float g = s_cur->flight.supportGap - 75.0f;
				drop = g < 35.0f ? 35.0f : g > 115.0f ? 115.0f
													  : g;
			}
			snapshot.exitPosition = veh->position;
			snapshot.exitPosition.z -= drop;
			snapshot.velocity.z -= 2.5f;
		}
		snapshot.retainVehicleMotion = snapshot.outcome.kind != VehicleBailout::kSafe
			&& veh && HkActive() && s_hkProxyID != 0;
		return snapshot;
	}

	static void ApplyMovingBailout(BailoutSnapshot snapshot);
	static bool ProcessPendingBailout(Actor* veh, float dt);
	static void StartLivingMount(Actor* mount, bool resume)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!mount || !pc) return;
		if (!CamTrim::InputHookLive()) {
			Log("mount: input poll hook unavailable");
			return;
		}
		s_cur->livingMountFallCooldown = s_cur->livingMountFallLogTimer = 0;
		s_cur->livingMountFallAirborne = false;
		s_cur->livingMountFallPresentation = {};
		HorseFalls::SetRidden(0);
		DrivingPause::ClearPause();
		DrivingPause::CancelTravel();
		DrivingCameraMotion::ResetFollow();
		DrivingCameraMotion::ResetLag();
		DrivingCameraMotion::ResetShake();
		DrivingCameraMotion::ResetAcceleration();
		DrivingCameraMotion::ResetLook();
		DrivingCameraMotion::ResetClipLift();
		DrivingCameraMotion::ResetDirector();
		s_impactShakeMult = s_impactShakeTime = s_impactShakeDuration = 0;
		s_impactShakePitch = s_impactShakeRoll = 0;
		s_impactShakeApplied = false;
		s_recoveryCooldown = 0;
		s_recoveryCooldownNotice = false;
		s_crashFrames = 0;
		s_prevTrueVel = s_crashSpeed = 0;
		s_impactBailoutPending = false;
		s_balanceBailoutPending = false;
		s_riderBalance = VehicleBailout::BalanceLossState();
		ReleaseSlowmo();
		HideDashboard();
		ResetClusterState();
		s_livingMountSavedLifeState = (UInt8)mount->lifeState;
		s_livingMountLifeStateSaved = true;
		SetVehicleLifeState(mount, Actor::kLifeState_Restrained);
		s_vehRefID = mount->refID;
		s_cur->planarMotion.speed = 0;
		s_heading = mount->rotation.z;
		s_fAlpha = s_heading;
		s_prevPos = mount->position;
		s_cur->planarMotion.prevSpeedCmd = 0;
		s_moveWX = s_moveWY = 0;
		s_actions = DriveActions();
		s_curAnimGroup = 0xFF;
		MountMotion::ResetGaits(s_cur->mountMotion, 0xFF);
		s_livingMountSolo = 0xFF;
		s_livingMountSoloTimer = 0;
		s_livingMountSoloCooldown = 0;
		s_livingMountAirSeconds = 0;
		s_livingMountLandTimer = 0;
		s_livingMountSoloHold = 0;
		s_livingMountSoloRate = 0;
		MountTemperament::Reset(s_cur->mountTemperament);
		s_livingMountSwimming = false;
		s_livingMountSwimClip = 0xFF;
		s_livingMountSwimSwitch = 0;
		s_livingMountSwimEnter = 0;
		s_livingMountSplashPending = 0;
		s_livingMountSoloFrequency = 1.0f;
		s_livingMountSoloLength = 0;
		s_livingMountSoloStruck = false;
		s_livingMountKickKeyDown = false;
		s_livingMountSlotEmptySeconds = 0;
		s_livingMountSinceOverlay = 0;
		s_livingMountLastOverlay = "none";
		s_livingMountActionWasLocked = false;
		MountMotion::ResetTurn(s_cur->mountMotion);
		s_livingMountCarryPending = false;
		if (!s_aiDriving) RideControls::EnterRide(RideControls::RideFor(s_cfg), s_cfg, s_cfgGlobal);
		s_livingMountJumpKeyDown = RideControls::Held(RideControls::Action::Jump);
		s_livingMountJumping = false;
		s_livingMountGait = HorseGaitPolicy::kDefaultRung;
		s_livingMountBoostDown = s_livingMountBackDown = false;
		s_livingMountBoostHeld = s_livingMountBackHeld = 0;
		s_livingMountSawAirborne = false;
		s_livingMountPairedAir = false;
		s_livingMountCellSeen = nullptr;
		s_livingMountSoundAirborne = false;
		s_livingMountJumpTime = 0;
		s_cur->mountJump.livingMountJumpBuffered = 0;
		s_cur->livingMountFastHooves = LivingMount::FastHoofState();
		HorseHoofTrace::Reset(s_vehRefID);
		s_combatProxyCount = 0;
		s_combatProxyDropped = 0;
		s_combatProxyTimer = 0;
		s_combatProxyFirstScan = true;
		s_combatProxyReleasing = false;
		s_savedControlFlags = pc->pcControlFlags;
		//movement disabled makes actor::updatecombat skip attackers targeting the player
		MountInput::Begin();
		pc->autoMove = false;
		SetPlayerControlFlags(pc, pc->pcControlFlags | kExposedRideControlMask);
		Log("mount: input capture, player control flags %02X", pc->pcControlFlags);
		s_savedPlayerRotation = pc->rotation;
		s_savedPlayerRotationValid = true;
		if (resume) {
			ChaseOrbit::ResumeHorse(mount->refID, s_cfg.camDistMin);
			MountSeat::Resume(s_cur->mountSeat, mount, pc, s_cfg);
		} else s_cur->mountSeat.resumeHeight = 0;
		DrivingCameraMotion::InitializeMount(pc, s_cfg, s_heading);
		BeginRideCamera(pc, true);
		SetPlayerCulled(pc, resume || !s_cfg.mountRiderAnim || !pc->IsThirdPerson());
		MountedPlayerController::Hold(pc, "living-mount");
		SetPlayerGhost(pc, false);
		SetCrosshairVisible(false);
		ClearActivatePrompt(mount);
		ResetDriveByFire();
		if (pc->baseProcess && (pc->baseProcess->GetWantsWeaponOut() || pc->baseProcess->IsWeaponOut()))
			pc->SetWantsWeaponOut(false);
		PinRideCamera();
		DrivingCameraMotion::SetDistance(s_cfg.camDistMin);
		s_prevExitKey = true;
		s_driving = true;
		s_driveActive = true;
		BeginHorseStamina(mount, true);
		s_cur->audio.bankGain = 1.0f;
		//the same in-ride camera trim the cars have, keyed and saved per profile
		CamTrim::BeginDrive(SectionForVehicle(mount));
		StopLivingMountMovement(mount);
		if (SetLivingMountMoveMode(mount, LivingMount::kIdleGroup))
			s_cur->mountMotion.locomotionGroup = LivingMount::kIdleGroup;
		if (PresentLivingMountAnim(mount, LivingMount::kIdleGroup))
			s_curAnimGroup = LivingMount::kIdleGroup;
		HorseMount::SetMountFromRight(RideTransition::FromRight());
		HorseMount::Begin(pc, mount, !resume);
		CompanionMounts::Begin(mount);
		if (mount->baseForm && HorseAppearance::IsBase(mount->baseForm->refID))
			HorseFalls::SetRidden(mount->refID, resume);
		ArmCameraTrace(kCameraTraceMount);
		QueueVehicleEvent(mount->refID, pc->refID, kVev_Mount);
		s_mountSettle = 1.5f;
		Log("enter living mount %08X (%s), heading %.2f, saved lifeState %u, pov %s",
			mount->refID, mount->GetName(), s_heading, s_livingMountSavedLifeState,
			s_was3rd ? "3rd" : "1st");
	}

	//travellers release the horse to native follow once the mounting clip finishes
	static void StartAiLivingMount(Actor* mount)
	{
		s_livingMountSavedLifeState = (UInt8)mount->lifeState;
		s_livingMountLifeStateSaved = true;
		SetVehicleLifeState(mount, Actor::kLifeState_Restrained);
		s_vehRefID = mount->refID;
		s_cur->planarMotion.speed = 0;
		s_heading = mount->rotation.z;
		s_fAlpha = s_heading;
		s_prevPos = mount->position;
		s_fLastX = mount->position.x;
		s_fLastY = mount->position.y;
		s_fLastZ = mount->position.z;
		s_cur->planarMotion.prevSpeedCmd = 0;
		s_moveWX = s_moveWY = 0;
		s_trueHorizMS = s_trueVzMS = s_trueWX = s_trueWY = 0;
		s_actions = DriveActions();
		s_curAnimGroup = 0xFF;
		MountMotion::ResetGaits(s_cur->mountMotion, 0xFF);
		s_livingMountSolo = 0xFF;
		s_livingMountSoloTimer = 0;
		s_livingMountSoloCooldown = 0;
		s_livingMountAirSeconds = 0;
		s_livingMountLandTimer = 0;
		s_livingMountSoloHold = 0;
		s_livingMountSoloRate = 0;
		MountTemperament::Reset(s_cur->mountTemperament);
		s_livingMountSwimming = false;
		s_livingMountSwimClip = 0xFF;
		s_livingMountSwimSwitch = 0;
		s_livingMountSwimEnter = 0;
		s_livingMountSplashPending = 0;
		s_livingMountSoloFrequency = 1.0f;
		s_livingMountSoloLength = 0;
		s_livingMountSoloStruck = false;
		s_livingMountKickKeyDown = false;
		s_livingMountSlotEmptySeconds = 0;
		s_livingMountSinceOverlay = 0;
		s_livingMountLastOverlay = "none";
		s_livingMountActionWasLocked = false;
		MountMotion::ResetTurn(s_cur->mountMotion);
		s_livingMountCarryPending = false;
		s_livingMountJumpKeyDown = false;
		s_livingMountJumping = false;
		s_livingMountGait = HorseGaitPolicy::kDefaultRung;
		s_livingMountBoostDown = s_livingMountBackDown = false;
		s_livingMountBoostHeld = s_livingMountBackHeld = 0;
		s_livingMountSawAirborne = false;
		s_livingMountPairedAir = false;
		s_livingMountCellSeen = nullptr;
		s_livingMountSoundAirborne = false;
		s_livingMountJumpTime = 0;
		s_cur->mountJump.livingMountJumpBuffered = 0;
		s_cur->livingMountFastHooves = LivingMount::FastHoofState();
		HorseHoofTrace::Reset(s_vehRefID);
		s_cur->mountAnimation.livingMountDeferredGroup = 0xFF;
		s_cur->mountAnimation.livingMountDeferredSeconds = 0;
		s_hopperLaunchMS = 0;
		s_jumpGrace = 0;
		s_driving = true;
		s_driveActive = true;
		BeginHorseStamina(mount, false);
		s_cur->audio.bankGain = 1.0f;
		if (s_cur->rideSource == kRide_Traveller && s_cur->navigation.leaderID && IsAiBank(s_cur))
			NativeTravellerFollow::Begin((unsigned)(s_cur - s_aiSessions), mount);
		StopLivingMountMovement(mount);
		if (SetLivingMountMoveMode(mount, LivingMount::kIdleGroup))
			s_cur->mountMotion.locomotionGroup = LivingMount::kIdleGroup;
		if (PresentLivingMountAnim(mount, LivingMount::kIdleGroup))
			s_curAnimGroup = LivingMount::kIdleGroup;
		Log("ai: enter living mount %08X (%s), heading %.2f, saved lifeState %u",
			mount->refID, mount->GetName(), s_heading, s_livingMountSavedLifeState);
	}

	void ApplyCarTransitionDoorPose()
	{
		RideTransition::ApplyCarDoors(s_cur->transition);
	}

	namespace RideTransitionAccess {
		Ride ReadRide() { return {s_driving, s_aiDriving, s_vehRefID}; }
		const Config& CurrentConfig() { return s_cfg; }
		const Config& DefaultConfig() { return s_cfgGlobal; }
		bool MenuPaused() { return DrivingPause::Paused(); }
		TESObjectREFR* CrosshairRef() { return GetCrosshairRef(); }
		bool MountAvailable(Actor* mount) { return LivingMountAvailable(mount); }
		void SetRevealFrames(UInt32 frames) { s_uncullFrames = frames; }
		void CullPlayer(PlayerCharacter* player, bool culled) { SetPlayerTransitionCulled(player, culled); }
		void HoldControls(PlayerCharacter* player) { SetPlayerControlFlags(player, player->pcControlFlags | kDrivingControlMask); }
		void ReleaseControls(PlayerCharacter* player) { SetPlayerControlFlags(player, player->pcControlFlags & ~(kDrivingControlMask & ~s_savedControlFlags)); }
		void ShowName(TESObjectREFR* vehicle) { ShowVehicleName(vehicle); }
		void ClearRecoveryCompletion()
		{
			s_cur->recovery.pending = {};
			s_cur->recoveryCause = RecoveryPolicy::Cause::Automatic;
		}
		void SilenceTyres() { SessionAudio::SilenceTyreLoops(s_cur->audio); }
		float CarDoorOpen(PlayerCharacter* player) { return CarAnim::TransitionDoorOpen(s_carAnim, player); }
		float CarRate() { return CarAnim::TransitionRate(s_carAnim); }

		bool DeferAiHandover(TESObjectREFR* veh, const Config* mountConfig)
		{
			if (VehicleSessionState* bank = SessionForVehicle(veh->refID))
				if (IsAiBank(bank) && bank->driving) {
					if (bank->rideSource == kRide_Companion) {
						Log("rob: %08X is a companion's horse, no handover", veh->refID);
						return true;
					}
					if (mountConfig && mountConfig->livingMount
						&& HorseTakeover::Request(veh, (unsigned)(bank - s_aiSessions))) return true;
					//the ai is driving this exact car, hand over: its ride ends next frame and
					//the mount retries, deferred so the teardown never runs inside the activate hook
					bank->aiHandoverMountID = veh->refID;
					bank->aiHandoverRob = bank->aiNpc.RefID()
						&& mountConfig && RobbableProfile(*mountConfig) && !bank->lent;
					Log("rob: mount requested on %08X driver %08X rob %u", veh->refID,
						bank->aiNpc.RefID(), bank->aiHandoverRob);
					if (mountConfig && mountConfig->livingMount) {
						if (bank->aiNpc.RefID()) CornerMessage("The rider dismounts.");
					} else if (bank->lent) CornerMessage("Your pilot gives up the controls.");
					else if (!bank->aiHandoverRob) CornerMessage("The other car pulls over.");
					return true;
				}
			return false;
		}

		bool BeginExitAudio()
		{
			bool engineAudible = s_engineOn || s_engStartTimer > 0;
			s_cur->audio.frame.dismountAudioStarted = true;
			VehicleAudio::RequestStop();
			if (engineAudible) {
				//audio only: retain the drivetrain and the existing neutral exit inputs
				StopLoopHandle(s_cur->audio.sndIdle);
				StopLoopHandle(s_cur->audio.sndLow);
				StopLoopHandle(s_cur->audio.sndHigh);
				if (!ProfileAudio() || !VehicleAudio::SelectedHasShutdownSample())
					PlayLifecycleSound(s_cfg.sndDisengage);
			}
			return engineAudible;
		}

		void CommitEntry(TESObjectREFR* veh, float dt)
		{
			TraceCameraHandoff("mount-before-start");
			StartDriving(veh);
			TraceCameraHandoff("mount-after-start");
			float driverSeconds = SeatedRiderTransitionSeconds();
			if (driverSeconds > 0 && s_cameraTransition.active) {
				s_cameraTransition.duration = driverSeconds;
				Log("car transition mount camera follows the %.2fs get-in clip", driverSeconds);
			}
			RideTransition::FinishFrame(s_cur->transition, dt);
		}

		void CommitExit(PlayerCharacter* pc, bool cinematic, const NiVector3* exit, float dt)
		{
			float livePitch = pc ? pc->rotation.x : 0;
			float liveYaw = pc ? pc->rotation.z : 0;
			const UInt32 exitHorse = s_vehRefID;
			const bool horseLanding = exit && s_cfg.livingMount;
			const UInt32 riderID = pc ? pc->refID : 0;
			const UInt32 cellID = pc && pc->parentCell ? pc->parentCell->refID : 0;
			const auto generation = VehicleProfiles::LifetimeGeneration();
			NiVector3 carry{};
			NiVector3 landing{};
			if (s_cfg.livingMount) {
				auto* ref = ResolveVehicleRef(exitHorse);
				auto* horse = ref && ref->IsActor() ? static_cast<Actor*>(ref) : nullptr;
				HorseExitAnchor::Begin(horse, pc);
				if (exit && horse && HorseBoarding::Current(exitHorse) == HorseBoarding::Move::Jog) {
					landing = *exit;
					carry = HorseBoarding::ReleaseVelocity(horse);
				}
			}
			HorseBoarding::Reset();
			StopDriving(true, true, cinematic, false, exit);
			if (horseLanding && !s_driving && VehicleProfiles::LifetimeGeneration() == generation) {
				const auto releaseGeneration = s_playerRideGeneration;
				HorseExitAnchor::Check();
				if (s_playerRideGeneration != releaseGeneration || VehicleProfiles::LifetimeGeneration() != generation)
					return;
			}
#if DRIVABLES_BUILD_MODE == 0
			if (!s_driving && VehicleProfiles::LifetimeGeneration() == generation)
				HorseExitLeanTrace::Released(exitHorse);
#endif
			pc = PlayerCharacter::GetSingleton();
			if (exit && pc && !pc->GetDead())
				SetAngleZ(pc, livePitch, 0, liveYaw);
			if (horseLanding && !s_driving) ApplySeatedRiderExitBlend(PlayerCharacter::GetSingleton());
			if (horseLanding && !s_driving && VehicleProfiles::LifetimeGeneration() == generation)
				FovProbe::HorseExit(exitHorse);
			if ((carry.x || carry.y) && !s_driving && pc && pc->refID == riderID && !pc->GetDead()
				&& pc->parentCell && pc->parentCell->refID == cellID && VehicleProfiles::LifetimeGeneration() == generation
				&& std::fabs(pc->position.z - landing.z) < 24.f
				&& std::hypot(pc->position.x - landing.x, pc->position.y - landing.y) < 8.f) {
				SetWalkerVelocity(pc, carry.x, carry.y, 0);
				HorseJogLanding::Begin(pc, exitHorse, landing, carry);
			}
			RideTransition::FinishFrame(s_cur->transition, dt);
		}

		void CommitCarExit(PlayerCharacter* pc, const NiVector3* exit, float exitYaw, bool cameraLerp)
		{
			if (exit && pc) {
				//place the capsule under the clip's planted feet before its visual pivot is removed
				BeginSeatedRiderExitBlend(pc);
				TeleportActor(pc, *exit);
				SetAngleZ(pc, pc->rotation.x, 0, exitYaw);
				TraceCameraHandoff("dismount-after-teleport");
				Log("car transition dismount clip exit %.1f/%.1f/%.1f", exit->x, exit->y, exit->z);
			}
			TraceCameraHandoff("dismount-before-stop");
			StopDriving(true, true, false, false, exit);
			TraceCameraHandoff("dismount-after-stop");
			if (exit && pc) SetAngleZ(pc, pc->rotation.x, 0, exitYaw);
			if (cameraLerp) ArmCameraTrace(kCameraTraceDismount);
			if (!cameraLerp) RideTransition::Finish(s_cur->transition);
		}

		void CommitRecovery(float progress)
		{
			if (s_driving) {
				PlayerCharacter* pc = PlayerCharacter::GetSingleton();
				MountedPlayerController::Log("recovery-pre", pc);
				RecoverVehicle();
				MountedPlayerController::Hold(pc, "recovery");
			}
			if (progress >= 1.0f) RideTransition::Finish(s_cur->transition);
		}
		void CommitAiRecovery()
		{
			if (s_driving) RecoverVehicle();
			RideTransition::FinishAiRecovery(s_cur->transition);
		}
		void CommitCompanionExit()
		{
			CompanionMounts::Dismount(HorseTethers::PendingPost());
			RideTransition::ArmExit(s_cur->transition);
		}
	}

	static void BeginMount(TESObjectREFR* veh, bool atDoor, bool prepared)
	{
		const char* rampError = nullptr;
		if (!APCRearRamp::CloseForMount(veh, &rampError)) {
			if (!s_aiDriving && rampError) CornerMessage(rampError);
			return;
		}
		RideTransition::Begin(s_cur->transition, veh, atDoor, prepared);
	}

	static bool TryBeginHorseTether(Actor* horse, TESObjectREFR* post)
	{
		if (!horse || !HorseTethers::IsPost(post) || s_mountPhase
			|| !s_playerSession.driving || !s_playerSession.driveActive
			|| !s_playerSession.cfg.livingMount
			|| s_playerSession.vehRefID != horse->refID
			|| horse->IsDeleted() || horse->GetDead())
			return false;
		if (HorseTethers::HasPending()) return true;
		if (!HorseTethers::QueuePending(horse, post)) return false;
		BankScope player(&s_playerSession);
		RideTransition::BeginExit(s_cur->transition);
		return true;
	}

	bool s_dbCrosshair = false;

	//lmb fires the equipped weapon through the engine discharge path while it stays
	//holstered, so the driver pose and its per-frame holster are never contested.
	//0x523150 tolerates a missing fire node, the shot leaves from the actor origin
	//aimed along pc rotation, which already carries the freelook yaw

	static void StartDriving(TESObjectREFR* veh, bool resume)
	{
		if (!APCRearRamp::CloseForMount(veh)) return;
		const Config* mountProfile = ProfileForVehicle(veh);
		if (mountProfile && !VehicleAddonRig::CanMount(veh, *mountProfile)) return;
		if (s_cur == &s_playerSession) {
			++s_playerRideGeneration;
			HorseTravel::Reset();
			HorseObstacleRuntime::Reset();
			HorseImpactAudio::Reset();
			if (veh && mountProfile && mountProfile->livingMount)
				HorseTetherRest::NotifyMountOrUntether(veh->refID, HorseOwnership::DisplayName(veh));
			DeckTricksRuntime::Reset();
			DeckGrindRuntime::Reset();
			DeckSpinRuntime::Reset();
			DeckGrabRuntime::Reset();
		}
		RestoreDriverSway();
		RestoreCompanionSway();
		Boarding::Restore();
		++s_cycleAPGeneration;
		if (!veh || VehicleAccess::Fault(veh->refID) || IsVehicleLocked(veh->refID)) return;
		if (!resume && !MotorcycleParking::Mount(veh, s_aiDriving ? s_cur->rideDriverParamID : 0)) {
			Log("motorcycle: mount refused, neutral stance obstructed");
			return;
		}
		if (!s_aiDriving) {
			VehicleHorn::Silence();
			Siren::Reset();
			StartupTrace::Begin(veh->refID, resume);
			s_loadAudioFade.Begin(false);
		}
		Actor* actor = veh && veh->IsActor() ? (Actor*)veh : nullptr;
		bool directHull = veh && OneBody::IsHull(veh->refID);
		UInt32 profileID = directHull ? OneBody::ProfileFormForHull(veh->refID)
			: veh && veh->baseForm    ? veh->baseForm->refID
									  : 0;
		Config* profile = ProfileForForm(profileID);
		if (!s_aiDriving && profile && CapturesRideInput(*profile) && !CamTrim::InputHookLive()) {
			Log("mount: exposed ride refused, input poll hook unavailable");
			return;
		}
		const auto requestedEntry = RideTransition::CaptureEntry(s_cur->transition);
		bool visibleCarTransitionMount = !s_aiDriving && requestedEntry.phase == 1
			&& requestedEntry.enteringCar;
		//a coasting hull is the player's to take back, its resume rebuilds the player's capsule and controls
		if (s_aiDriving && IsUnoccupiedCoasting(veh->refID)) {
			Log("mount: ai mount of coasting %08X refused until it stops", veh->refID);
			return;
		}
		bool resumeMovingCoast = !s_aiDriving && profile && profile->havokDrive
			&& ResumeUnoccupiedCoast(veh->refID, *s_cur);
		if (resumeMovingCoast) {
			RideTransition::RestoreEntry(s_cur->transition, requestedEntry);
		}
		VehicleHooks::Observe("mount");
		s_cur->audio.frame.dismountAudioStarted = false;
		if (profile && profile->livingMount) {
			if (!actor || !LivingMountStartStateSupported(actor)) {
				Log("living mount refused: actor %u ai %u state %u dead %u",
					actor ? 1u : 0u, s_aiDriving ? 1u : 0u,
					actor ? (UInt32)actor->lifeState : 0xFFFFFFFF,
					actor && actor->GetDead() ? 1u : 0u);
				return;
			}
			s_cfg = *profile;
			if (s_aiDriving) StartAiLivingMount(actor);
			else StartLivingMount(actor, resume);
			return;
		}
		//the driving hull takes over collision, two hulls on one vehicle would fight
		if (actor) ParkedHullGhost(veh->refID);
		//a mid-drive save bakes slope pitch into the actor and the restored tilt starves
		//the front wheel forever, attitude belongs to the lean node so the actor starts level
		if (actor && (veh->rotation.x != 0 || veh->rotation.y != 0)) {
			Log("mount: clearing baked actor tilt %.1f/%.1f",
				veh->rotation.x * 57.2958f, veh->rotation.y * 57.2958f);
			veh->rotation.x = 0;
			veh->rotation.y = 0;
		}
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		//the arm light shines through the car interior once the player is culled,
		//magicTarget +0x94, spell magicItem +0x18, 0x824400 dispels the active effect
		if (pc && !s_aiDriving) {
			UInt8* pipLight = *(UInt8**)0x11C358C;
			if (pipLight) {
				UInt8* magicTarget = (UInt8*)pc + 0x94;
				UInt8* magicItem = pipLight + 0x18;
				if (ThisCall<bool>(0x822B90, magicTarget, magicItem, 1))
					ThisCall<char>(0x824400, magicTarget, magicItem, 0, 0);
			}
		}
		if (profile) s_cfg = *profile;
		if (!s_aiDriving) {
			s_loadAudioFade.Begin(resume && IsMotorized(s_cfg));
			if (s_loadAudioFade.gain == 0)
				StartupTrace::Mark("post-load loop fade armed (500ms)");
			ResetClusterState();
			bool dashboardBoot = requestedEntry.phase == 1 && IsMotorized(s_cfg) && !s_cfg.boat
				&& _stricmp(s_cfg.hudStyle, "holo") && HasRoadDashboard(s_cfg)
				&& DashboardPolicy::RoadVisible(s_cfg.roadDashboardMode);
			DashboardRuntime::BeginBoot(dashboardBoot);
			if (dashboardBoot) Log("hud: dashboard boot armed");
		}
		if (!s_aiDriving) {
			RideControls::EnterRide(RideControls::RideFor(s_cfg), s_cfg, s_cfgGlobal);
			ClearMountedHeadlights();
			s_headlightAutoTimer = 0;
			s_headlightManualOverride = false;
			s_lightsOn = false;
			s_prevLightKey = RideControls::Held(RideControls::Action::Lights);
		}
		UpdateRearLamps(veh, RearLampPolicy::kOff);
		s_cur->rearLampState = 0;
		//a rolled walker rig must be righted before the mount presentation is captured,
		//or the aligner holds the sideways stance through the whole ride
		if (actor && CanonicalParkedEnabled()) ParkedPoseRightForMount(actor);
		ResetSuspensionContactShadow(veh);
		for (int w = 0; w < 6; w++)
			s_cur->wheelClearance.wheelClipTelemetry[w] = HavokBody::WheelClipTelemetry();
		if (!resumeMovingCoast) CaptureHkMountPresentation(veh);
		s_cfg.hullClearance = HullClearance::Measure(veh, s_cfg);
		if (actor) PoseShadowRecord(actor, "mount");
		s_parkedMotion.erase(veh->refID);
		ParkedFrozenRemove(veh->refID);
		if (actor && CanonicalParkedEnabled()) {
			ParkedPoseOnMountCommit(actor, s_cur);
			//control-node rigs write their driving attitude on RotControl and Base, so a
			//parked slope pitch left on the ##DrvLean splice would ride underneath the
			//whole drive (the hoverbike's permanent nose-up). hk mounts keep the parked
			//visual because the suspension align handoff owns it
			if (profile && !profile->havokDrive) ResetParkedPoseChannels(actor);
		}
		//the profile mixer is a single instance and stays with the player, the ai
		//session always runs the banked legacy loops
		if (!s_aiDriving) {
			VehicleAudio::ClearSelection();
			if (s_cfg.profileAudio && s_cfg.audioProfile[0] && IsMotorized(s_cfg)
				&& !UsesRotorcraftPresentation(s_cfg))
				VehicleAudio::Select(s_cfg.audioProfile);
		}
		if (actor) SetVehicleLifeState(actor, Actor::kLifeState_Restrained);
		if (actor)
			if (UInt8* scc = GetCharCtrl(actor)) {
				memset(scc + 0x500, 0, 16); //stale push residue from a prior session
				*(float*)(scc + 0x524) = 0;
			}
		s_vehRefID = veh->refID;
		if (!resumeMovingCoast) {
			s_cur->planarMotion.speed = 0;
			s_heading = directHull ? veh->rotation.z + 1.57079633f : veh->rotation.z;
			s_prevPos = veh->position;
			s_cur->planarMotion.prevSpeedCmd = 0;
			s_crashFrames = 0;
			s_prevTrueVel = s_crashSpeed = 0;
			s_impactBailoutPending = false;
			s_balanceBailoutPending = false;
			s_riderBalance = VehicleBailout::BalanceLossState();
		}
		if (!s_aiDriving) s_recentHitCount = 0; //the run-over cooldown table is shared
		SceneQueries::Reset();
		if (!s_aiDriving) {
			TraceCameraHandoff("mount-before-player-state");
			s_combatProxyCount = 0;
			s_combatProxyDropped = 0;
			s_combatProxyTimer = 0;
			s_combatProxyFirstScan = true;
			s_combatProxyReleasing = false;
			s_savedControlFlags = pc->pcControlFlags;
			MountDialogue::SetRideLoop(0);
			s_cur->riderSeat = DrivingSeat::State();
			NiVector3 cabSeat;
			s_playerCabSeat = directHull && SealsCabDriver(s_cfg) && UsesTyreContact(s_cfg)
				&& CamTrim::InputHookLive() && SealedCab::CanSealTarget() && ResolveDriverBodySeat(veh, cabSeat);
			SetPlayerControlFlags(pc, pc->pcControlFlags | RideControlMask(s_cfg));
			if (CapturesPlayerInput(s_cfg)) {
				MountInput::Begin();
				pc->autoMove = false;
				Log("mount: exposed input capture, player control flags %02X", pc->pcControlFlags);
			}
			s_savedPlayerRotation = pc->rotation;
			s_savedPlayerRotationValid = true;
			BeginRideCamera(pc);
			if (visibleCarTransitionMount) SetPlayerTransitionCulled(pc, false);
			else SetPlayerCulled(pc, true);
			MountedPlayerController::Hold(pc, "mount");
			SetCrosshairVisible(false);
			if (IsMotorized(s_cfg)) HideDrivingHUD();
			TraceCameraHandoff("mount-after-player-state");
			if (resumeMovingCoast) {
				NiVector3 clear = veh->position;
				clear.z += 380.0f;
				TeleportActor(pc, clear);
				MountedPlayerController::Hold(pc);
				Log("coast: player capsule cleared before remount physics");
			}
		}
		ClearActivatePrompt(veh);
		s_curAnimGroup = 3;
		if (actor) FreezeAllSequences(actor);
		if (actor) ResetParkedChildPose(actor);
		if (UInt8* root = GetVehicleNode(veh)) {
			if (s_cfg.bicycle || s_cfg.riderProxy)
				SetNodeScale(root, "RiderProxy", s_cfg.bicycle ? 0 : 1.0f);
			if (!resumeMovingCoast) ResetTireFxNodes(root);
			ExhaustPresentation::Reset(s_cur->exhaust.presentation);
			if (s_cfg.motorcycle) MotorcycleDramaFx::Reset((NiAVObject*)root);
			if (s_cfg.roost > 0) Roost::Reset((NiAVObject*)root);
			ExhaustFx::ResetScene(s_cur->exhaust, root);
		}
		ApplyDoorDamageState(veh);
		UpdateVehicleDamageSmoke(veh, s_cfg, VehicleHealthFraction(veh));
		//the coast bank is the running solver. rebuilding these fields spins the tyres
		//down from zero and discards suspension/contact history while the body stays live
		if (!resumeMovingCoast) {
			s_steerVis = 0;
			s_lastHealthQ = 4;
			s_cur->drivetrain.gear = 1;
			s_cur->planarMotion.fvWX = s_cur->planarMotion.fvWY = 0;
			s_fAlpha = s_heading;
			s_fSpeedAlpha = 0;
			s_fSteerDeg = 0;
			s_motorcycleIntent = s_motorcycleControl = 0;
			s_cur->chassisPresentation.fCarPitch = s_cur->chassisPresentation.fCarRoll = 0;
			s_fVertVel = 0;
			s_fBodyZ = veh->position.z;
			RoadSupportRuntime::DiscardDatum(s_cur->roadSupport, s_cur->springs);
			for (int w = 0; w < 6; w++)
				s_cur->wheelClearance.wheelGapTelemetry[w] = HavokBody::WheelGapTelemetry();
			s_fZeroed = false;
			s_fZBias = 0;
			s_fPitchVel = s_fRollVel = 0;
			s_fBodyZVel = 0;
			s_bodyOff = 0;
			s_fVertVel2 = 0;
			s_fVertAcc = 0;
			s_iStuck = false;
			s_hoverAscend = 0;
			s_hoverVertCmd = 0;
			s_cur->hoverClimbRequested = false;
			s_cur->hoverHop = HoverBikeHop::State();
			s_cur->hoverDodge = HoverBikeDodge::State();
			if (UsesHoverBikeThrusters(s_cfg))
				Log("hoverbike controls: action hop %.0f/%.2fs, handbrake stops",
					HoverBikeHop::kLift, HoverBikeHop::kRiseSeconds + s_cfg.hoverHopHangTime + HoverBikeHop::kFallSeconds);
			s_airPresentation = DrivingDynamics::AirbornePresentation();
			s_dbgPlusMax = 0;
			s_dbgBodyConstraint = 0;
			for (int w = 0; w < 4; w++) s_cur->springs.fLastEff[w] = w < 2 ? s_cfg.restLenF : s_cfg.restLenR;
			//drive camera state is the player's, an ai start must not reopen it
			if (!s_aiDriving) {
				DrivingCameraMotion::ResetFollow();
				s_prevResetKey = false;
			}
			s_recoveryCooldown = 0;
			s_recoveryCooldownNotice = false;
			s_cur->recovery = RecoveryPolicy::State();
			s_cur->recoveryCause = RecoveryPolicy::Cause::Automatic;
			s_cur->contacts.recoveryGroundFrame = 0;
			s_cur->recoveryNearGround = s_cur->recoveryNoFloor = false;
			s_cur->recoveryProbeTimer = 0;
			if (!s_aiDriving) {
				DrivingCameraMotion::ResetLag();
				DrivingCameraMotion::SetTrajectory(s_fAlpha, false);
				DrivingCameraMotion::ResetShake();
				DrivingCameraMotion::ResetAcceleration();
			}
			s_dmgHpFrac = VehicleHealthFraction(veh);
			s_dmgPoll = 0;
			s_cur->rotorDamage = RotorcraftDamage::State();
			s_cur->rotorDamageTime = s_cur->rotorScrapeGain = s_cur->rotorScrapeRetry = 0;
			s_cur->rotorDamageStage = -1;
			s_cur->rotorScraping = s_cur->rotorAloft = false;
			s_cur->rotorFallAge = 1e9f;
			s_cur->spentClock = s_cur->spentFuse = 0;
			s_cur->flightAudio = FlightAudio::State();
			if (!s_aiDriving) {
				s_landingGearKeyPrev = RideControls::Held(RideControls::Action::LandingGear);
			}
			s_misfireTimer = 0;
			s_misfireCut = 0;
			if (!s_aiDriving) {
				//heavier slower vehicles swing less, anchored buggy 0.85 truck 0.47
				DrivingCameraMotion::SetSwingScale(s_cfg);
				DrivingCameraMotion::ResetLook();
				DrivingCameraMotion::ResetDirector();
				ReleaseSlowmo();
				DrivingCameraMotion::ResetRoadTexture();
			}
			s_sprungVisBlend = 0;
			s_sprungVisZOut = s_sprungSwayOut = s_sprungNodOut = 0;
			if (!s_aiDriving) {
				DrivingCameraMotion::ClearLandingKick();
				s_impactShakeMult = s_impactShakeTime = s_impactShakeDuration = 0;
				s_impactShakePitch = s_impactShakeRoll = 0;
				s_impactShakeApplied = false;
			}
			s_cur->drivetrain.tireLoadFront = s_cur->drivetrain.tireLoadLeft = 0.5f;
			s_cur->drivetrain.tireUseFront = s_cur->drivetrain.tireUseRear = 0;
			s_lastTireFx = s_lastTireFy = 0;
			s_cur->drivetrain.driveWheelMS = 0;
			s_cur->drivetrain.clutch = 1.0f;
			s_landImpact = LandingImpact();
			s_landCandidateImpact = LandingImpact();
			s_cur->landingDamage = LandingDamage::State();
			s_landingGate = DrivingDynamics::LandingContactGate();
			s_cur->springs.singleTrackRearContact = DrivingDynamics::ContactReleaseGrace();
			SuspensionSprings::ResetRearGrace();
			RolloverPose::ClearAttitude(s_cur->rolloverPose, s_tumbleBounceHk);
			s_tripCooldown = s_dbgTripScore = 0;
			if (!s_aiDriving) PinRideCamera();
			if (s_cur == &s_playerSession)
				DrivingCameraMotion::SetDistance(0); //live chase target opens behind the camera transition
			s_dbgWall = s_dbgWallActorReject = s_dbgRampReject = s_dbgAssist = 0;
			s_realityFrames = s_dbgRealityCuts = 0;
			SuspensionSprings::ResetContactLeash();
			s_dbgZCaps = s_dbgAirTethers = s_dbgRoadPost = s_dbgLandCapture = 0;
			s_dbgRoadPlane = s_dbgRoadGap = 0;
			s_dbgRoadGapFrames = 0;
			s_dbgAirUp = 1.0f;
			s_dbgAirGap = s_dbgAirContactGap = 0;
			s_dbgAirChassis = 0;
			s_railDistance = 0;
			for (int w = 0; w < 4; w++) s_railBlend[w] = 0;
			s_railWasActive = false;
			s_dbgRailAmp = 0;
			s_dbgRailFrames = 0;
			s_visualGroundLift = WheelClearance::stats.groundLift = 0;
			s_dbgPushXY = s_dbgPushZ = 0;
			s_fRollSLERP = s_fRollApply = s_fPitchSLERP = s_fPitchApply = 0;
			s_fAddPitchF = s_fAddPitchR = s_fAddRollL = s_fAddRollR = 0;
			s_fWallNear = false;
			s_wallContact = DrivingDynamics::WallContactState();
			s_wallProbeDirection = 1.0f;
			s_fStuckFrames = 0;
			s_fVertTimer = s_fCollVel = s_fCollTimer = s_fCollEnergyKJ = 0;
			s_fCollTumble = false;
			s_tumbleDamage = DrivingDynamics::TumbleDamageState();
			s_fLastX = veh->position.x;
			s_fLastY = veh->position.y;
			s_fLastZ = veh->position.z;
			s_dbgTrueX = veh->position.x;
			s_dbgTrueY = veh->position.y;
			s_dbgTrueT = 0;
			s_dbgTrueValid = false;
			s_trueHorizMS = s_trueVzMS = s_trueWX = s_trueWY = 0;
			s_moveWX = s_moveWY = 0;
			s_roadFollowHk = 0;
			s_landCaptureHk = s_landCaptureTime = 0;
			s_landReboundHk = s_landReboundTime = 0;
			s_landReboundPending = false;
			s_landResponse = DrivingDynamics::LandingResponseState();
			s_actions = DriveActions();
			s_cur->wheelSurfaceRuntime.surface = 0;
			ResetSkidMarks();
			s_cur->wheelSurfaceRuntime.aggregateSurfaceMemory = DrivingDynamics::SurfaceMemory();
			s_cur->audio.roadSoundSurface = 0xFF;
			s_bicycleAudio = BicycleAudio::State();
			s_cur->audio.tyreAudio = TyreAudio::State();
			s_bicyclePitchTimer = 0;
			for (int w = 0; w < 4; w++) {
				s_cur->wheelSurfaceRuntime.surfaceMemory[w] = DrivingDynamics::SurfaceMemory();
				s_cur->wheelSurfaceRuntime.wheelSurface[w] = 0;
				s_cur->wheelSurfaceRuntime.wheelMaterial[w] = -1;
				s_cur->wheelSurfaceRuntime.wheelMu[w] = WheelSurfaceRuntime::Friction(s_cfg, 0);
			}
			ResetDynamicsState(profileID);
			DynamicsDiagnostics::ResetTraceTimer();
			s_cur->roadSupport.rideRawF = s_cur->roadSupport.rideRawR = 0;
			s_cur->roadSupport.rideFallback = false;
			SpringHealthDiagnostics::Reset(s_cur->springHealth, 0);
			for (int w = 0; w < 4; w++) {
				float rest = w < 2 ? s_cfg.restLenF : s_cfg.restLenR;
				float rad = w < 2 ? s_cfg.wheelRadF : s_cfg.wheelRadR;
				s_cur->springs.fSpringLen[w] = s_cur->springs.fLastLen[w] = rest;
				s_cur->springs.fSuspF[w] = s_cur->springs.fPlus[w] = 0;
				s_cur->springs.fWheelXl[w] = -rest + 58.0f - rad; //rest pose, no visible chase at mount
				s_cur->springs.fWheelGnd[w] = true;
				s_cur->springs.fWheelSupport[w] = 1.0f;
				s_fPhHit[w] = false;
				s_cur->springs.fGndZ[w] = veh->position.z - 35.0f; //sane seed for the miss-keeps-last rule
			}
			ResetTandemPresentation(veh->position.z - 35.0f);
			s_gndGrace = 0;
			s_tpPrev = s_trPrev = 0;
			s_planePitchPrev = s_planeRollPrev = 0;
			s_rollWash = 0;
			s_rollWashInit = false;
			s_jumpGrace = 0;
			s_hopperBounce = HopperDynamics::State();
			s_hopperLaunchMS = 0;
			s_hoverMotion = HoverDynamics::State();
			s_hoverGlide = HoverGlide::State();
			s_cur->hoverPublication = {};
			SuspensionSprings::ResetRange();
			s_dbgMiss = 0;
			VehiclePoseDiagnostics::ClearPeakRoll();
			s_airDur = 0;
			VehiclePoseDiagnostics::BeginMount();
			s_fFrontGnd = s_fRearGnd = true;
			s_wheelAng = s_rearWheelAng = s_crankAng = 0;
			s_bicycleLean = 0;
			s_cur->motorcyclePitch = {};
			s_cur->wheelPose.motorcycleFork = {};
			s_tireSmoke = false;
			for (int w = 0; w < 6; w++) {
				s_tireSmokeWheel[w] = s_tireDustWheel[w] = false;
				s_tireSmokeScale[w] = s_tireDustScale[w] = 0;
			}
			for (int w = 0; w < 4; w++) s_tireFxPulse[w] = 0;
			s_cur->wheelSurfacePresentation.donutSmokeBuildup = 0;
			s_boostCharge = 100.0f;
			s_boostBlocked = false;
			s_boostActive = false;
			s_wheelspin = 0;
			DrivingPause::ClearPause();
			s_cur->springs.thudCooldown = 0;
			for (int w = 0; w < 4; w++) {
				s_cur->springs.suspThudCool[w] = 0;
				s_cur->springs.prevStopHit[w] = false;
				s_cur->springs.wheelUnloaded[w] = false;
			}
			for (int w = 0; w < 4; w++) s_wheelAir[w] = false;
			s_appliedPitch = s_appliedRoll = 0;
			s_leanPrevSpeed = 0;
			s_leanPrevHeading = s_heading;
			s_terrainPitch = s_terrainRoll = 0;
			s_airborne = false;
			s_vz = 0;
			s_airAttitude = DrivingDynamics::AirborneAttitude();
			s_bounceOff = s_bounceVel = 0;
			s_prevVehZ = veh->position.z;
		} else {
			s_actions = DriveActions();
			//drive camera state is the player's, an ai start must not reopen it
			if (!s_aiDriving) {
				DrivingCameraMotion::ResetFollow();
				DrivingCameraMotion::ResetLag();
				DrivingCameraMotion::ResetShake();
				DrivingCameraMotion::ResetAcceleration();
				DrivingCameraMotion::ResetLook();
				DrivingCameraMotion::SetDistance(0);
				DrivingPause::ClearPause();
				s_prevResetKey = false;
				DrivingCameraMotion::SetSwingScale(s_cfg);
			}
			if (!s_aiDriving) PinRideCamera();
			DrivingDynamics::Parameters dp = DynamicsParameters();
			Log("coast: live dynamics retained at %.2f m/s gear %u wheel %.2f/%.2f",
				sqrtf(s_cur->planarMotion.fvWX * s_cur->planarMotion.fvWX + s_cur->planarMotion.fvWY * s_cur->planarMotion.fvWY), s_dynamics.gear,
				s_dynamics.patch[2].wheelOmega * dp.wheelRadiusR,
				s_dynamics.patch[3].wheelOmega * dp.wheelRadiusR);
		}
		if (actor) PlayVehicleAnim(actor, 3);
		if (!s_aiDriving) {
			SetPlayerGhost(pc, !directHull && !HasExposedOccupants(s_cfg));
			CompanionParachutes::Reset();
			BeginCompanionRide(veh, s_cfg, !resume);
			if (s_mountPhase == 1)
				s_mountDoorMask |= CompanionPassengerDoorMask(s_vehRefID);
		}
		if (!resume) {
			NiVector3 seat = {};
			if (ResolveDriverBodySeat(veh, seat)) Boarding::SeatChange(veh, seat, false);
		}
		ResetDriveByFire();
		if (!resumeMovingCoast) {
			s_tyrePopped = s_cfg.tyrePop ? s_tyreStateMap[veh->refID] : 0;
			s_tyreLeak = s_cfg.tyrePop ? s_tyreLeakMap[veh->refID] : 0;
			for (int w = 0; w < 6; w++)
				s_tyreDeflate[w] = (s_tyrePopped >> w) & 1 ? 1.0f : 0;
		}
		if (s_tyrePopped) Log("tyre: mounted with mask %X", s_tyrePopped);
		if (!s_aiDriving && s_cfg.driveByWeapons && pc->baseProcess
			&& (pc->baseProcess->GetWantsWeaponOut() || pc->baseProcess->IsWeaponOut())) {
			pc->SetWantsWeaponOut(false);
			Log("driveby: holster on mount");
		}
		if (!resume && RideTransition::DoorSoundAllowed(veh, s_mountDoorMask)) {
			PlayAttachedVehicleSound(s_cfg.sndDoorEnter, s_cfg.sndDoorEnterGain);
			PlayAttachedVehicleSound(s_cfg.sndDoorLayer, 0.45f);
		}
		s_cur->audio.frame.suspLoud = 0;
		s_fuelWarned = false;
		s_prevExitKey = true;
		if (!s_aiDriving) EngineDemand::ResetPlayerThrottle();
		else s_cur->audio.bankGain = SoundPlayback::ListenerGainTo(veh->position);
		bool rotorResume = false;
		if (IsVtolAircraft(s_cfg)) {
			Rotorcraft::Begin(veh->refID);
			rotorResume = !IsHangGlider(s_cfg) && Rotorcraft::ResumeEngine(veh->refID, s_engineOn, s_engStartTimer);
			if (rotorResume && s_engineOn) {
				s_engineOn = false;
				StartVehicleLoops();
			}
		}
		if (s_cfg.fixedWing) {
			Plane::Begin(veh->refID);
			rotorResume = Plane::ResumeEngine(veh->refID, s_engineOn, s_engStartTimer);
			if (rotorResume && s_engineOn) {
				s_engineOn = false;
				StartVehicleLoops();
			}
		}
		if (!rotorResume) {
			if (IsHangGlider(s_cfg)) {
				s_engineOn = true;
				s_engStartTimer = 0;
			} else if (IsPedalBike(s_cfg)) {
				s_engineOn = true;
				s_engStartTimer = 0;
				s_cur->drivetrain.rpm = 0;
				StartBicycleLoops();
			} else if (s_aiDriving) StartVehicleLoops();
			else if ((!resume || IsVtolAircraft(s_cfg)) && !Kickstart::Due(s_cfg, s_aiDriving, s_vehRefID)) TryIgnite();
		}
		s_driving = true;
		s_driveActive = true;
		if (!s_aiDriving) ArmCameraTrace(kCameraTraceMount);
		if (!resumeMovingCoast) {
			s_cur->hoodDamage = {};
		}
		if (!s_aiDriving) {
			VehicleRadio::BeginDrive(veh->refID, s_cfg.hasRadio != 0,
				IsMotorized(s_cfg) && HasCarStorage(s_cfg));
			CamTrim::BeginDrive(SectionForVehicle(veh));
			DrivingWeapons::BeginPlayer();
			TankTurret::BeginPlayer();
		}
		if (!resumeMovingCoast) {
			HkSpawnProxy(veh);
		}
		s_hkMountRightPending = !resume && RightsOnEntry(s_cfg);
		//the rider viewmodel is the player's, an npc bicycle seats through AiNpcSeat
		if (!s_aiDriving && s_cfg.bicycle) {
			s_bicycleWeaponHolsterIssued = false;
			HolsterBicycleWeapon(pc, true);
			if (s_cfg.riderViewModel) {
				StartBicycleRider(pc, veh);
				SetBicycleFirstPersonVisible(pc, !pc->IsThirdPerson());
			} else {
				s_bicycleUseBodyArms = false;
				s_bicycleRiderWorldValid = false;
				CullBicycleViewModel(pc);
			}
		}
		//the rider viewmodel and the driver body both play a body-graph idle, never run both
		if (!s_aiDriving && !(s_cfg.bicycle && s_cfg.riderViewModel)) {
			StartSeatedRider(pc, veh, !resume);
			if (s_cfg.driverIdleLow)
				SetSeatedRiderIdleForm(pc, SiblingFormID(veh, s_cfg.driverIdleLow));
			else if ((s_cfg.hopper || s_cfg.hoverBike || s_cfg.standingRider) && s_cfg.bodyIdleLow)
				SetSeatedRiderIdleForm(pc, SiblingFormID(veh, s_cfg.bodyIdleLow));
		}
		if (!s_aiDriving) TraceCameraHandoff("mount-after-driver-start");
		if (s_cfg.dynamicsTrace)
			Log("dyn0: session cfg %08X base %08X rate %.1fHz authority patch drive torque rigid %u",
				VehicleProfiles::Hash(), DynamicsDiagnostics::BaseFormID(), s_cfg.dynamicsTraceHz,
				s_cfg.rigidDeck ? 1 : 0);
		if (s_cfg.dynamicsTrace) {
			DrivingDynamics::Parameters dp = DynamicsParameters();
			Log("drivecfg: mass %.0f geom %.0f/%.0f/%.0f cg %.0f tq %.0f boost %.2f inertia %.2f gears %u direct %u %.2f/%.2f/%.2f/%.2f/%.2f/%.2f fd %.2f rev %.2f rpm %.0f/%.0f shift %.0f/%.0f/%.0f clutch %.0f brake %.0f coast %.0f/%.2f drag %.2f rr %.3f diff %.2f yawI %.2f tire %.0f/%.0f latGrip %.2f",
				dp.mass, dp.frontDistance * 70.0f, dp.rearDistance * 70.0f,
				dp.halfTrack * 70.0f, dp.cgHeight * 70.0f,
				dp.engineTorque, dp.boostTorque, dp.engineInertia, dp.gearCount,
				dp.directDrive ? 1 : 0,
				dp.gearRatio[0], dp.gearRatio[1], dp.gearRatio[2], dp.gearRatio[3],
				dp.gearRatio[4], dp.gearRatio[5], dp.finalDrive, dp.reverseRatio,
				dp.engineIdleRPM, dp.engineMaxRPM, dp.shiftDownRPM,
				dp.shiftUpLightRPM, dp.shiftUpFullRPM,
				dp.clutchCapacity, dp.brakeTorque,
				s_cfg.coastBrakeSpeed, s_cfg.coastBrakeGain,
				dp.aeroDrag, dp.rollingResistance, dp.differentialLock, dp.inertiaScale,
				dp.cornerStiffnessF, dp.cornerStiffnessR, dp.lateralGripScale);
		}
		bhkCharacterController* ecc = actor
			? (bhkCharacterController*)GetCharCtrl(actor)
			: nullptr;
		//a walker that believes it is airborne refuses displacement: the sim then drives
		//the invisible hull while the car stands still. the support search only reaches
		//a few units below the capsule, so the re-seat must be a real displacement onto
		//probed ground, the same snap every working ai ride started from
		//hkpSurfaceInfo 0 unsupported, 1 sliding, 2 supported. bhkCharacterController::Move
		//sets its own on-ground flag from cmp [surfaceInfo], 2
		if (ecc && ecc->surfaceInfo.supportedState != 2) {
			UInt32 wfi = 0;
			((UInt32 * (__thiscall*)(Actor*, UInt32*)) kAddr_GetActorFilterInfo)(actor, &wfi);
			wfi = (wfi & 0xFFFF0000) | 37;
			float wgz = 0;
			NiVector3 wp = veh->position;
			if (ProbeGround(wp.x, wp.y, wp.z + 150.0f, wfi, &wgz, nullptr, nullptr, veh, nullptr)
				&& wgz > wp.z - 400.0f && wgz < wp.z + 200.0f)
				wp.z = wgz + 4.0f;
			else wp.z -= 6.0f;
			float wasZ = veh->position.z;
			TeleportActor(actor, wp);
			Log("sim: unsupported walker snapped to ground at mount (%.1f -> %.1f)",
				wasZ, wp.z);
		}
		UInt32 mountedDriver = s_aiDriving ? (s_aiNpc.RefID()                 ? s_aiNpc.RefID()
													 : s_chaseDriverSpawnedID ? s_chaseDriverSpawnedID
																			  : s_cur->rideDriverParamID)
										   : pc->refID;
		QueueVehicleEvent(veh->refID, mountedDriver, kVev_Mount);
		s_mountSettle = 1.5f;
		Log("enter vehicle %08X (%s), heading %.2f, saved flags %02X, 3rd %d, cc %d lifeState %u",
			veh->refID, veh->GetName(), s_heading, s_savedControlFlags, *((UInt8*)pc + 0x64C),
			ecc != nullptr, actor ? actor->lifeState : 0);
		if (s_cfg.hoverRigidFlight) {
			float fraction = -1, waterZ = -FLT_MAX, minZ = 0, maxZ = 0;
			bool sampled = VehicleWaterRuntime::Sample(veh, s_cfg, fraction, waterZ, minZ, maxZ);
			Log("water: aircraft %08X enabled %u motorcycle %u hover %u rigid %u sample %u fraction %.3f plane %.1f hull %.1f..%.1f",
				veh->refID, UsesHullWaterDamage(s_cfg) ? 1u : 0u, s_cfg.motorcycle,
				s_cfg.hoverBike, s_cfg.hoverRigidFlight, sampled ? 1u : 0u,
				fraction, waterZ, minZ, maxZ);
		}
	}

	namespace PlayerPresentation {
		static void RestoreRider(Owner owner, PlayerCharacter* pc,
			VehicleCamera::ExitReason reason = VehicleCamera::kNormalExit,
			bool deferHandoff = false)
		{
			if (owner != Owner::Player) return;
			//legacy camera and rider helpers still use bank aliases
			BankScope player(&s_playerSession);
			TraceCameraHandoff("restore-player-begin");
			//clear only the bits this plugin set, leaving mid-drive changes by others alone
			//(single-byte engine bitmask, so a bit both we and another system set is last-writer-wins)
			MountInput::Reset();
			MountDialogue::SetRideLoop(0);
			MountProxyPair::Unbind(pc->refID);
			s_playerSession.riderSeat.cameraOffset = {};
			//a deferred handoff is released by the camera transition only when it holds the controls
			if (!deferHandoff || (CapturesPlayerInput(s_playerSession.cfg) && !s_cameraTransition.controlsHeld))
				SetPlayerControlFlags(pc, pc->pcControlFlags & ~(RideControlMask(s_playerSession.cfg) & ~s_savedControlFlags));
			s_playerCabSeat = false;
			SealedCab::UnsealTarget(pc->refID, "ride end");
			RestoreCameraState(pc, reason);
			TraceCameraHandoff("restore-player-after-camera");
			StopSeatedRider(pc);
			TraceCameraHandoff("restore-player-after-driver");
			StopBicycleRider(pc);
			SetPlayerGhost(pc, false);
			EndCompanionRide(true);
			SetPlayerTransitionCulled(pc, deferHandoff);
			s_playerSession.uncullFrames = deferHandoff ? 0 : 5;
			SetCrosshairVisible(!deferHandoff);
			RestoreDrivingHUD();
			const char* controllerPhase = reason == VehicleCamera::kDeath ? "death"
				: reason == VehicleCamera::kWorldReset                    ? "world-reset"
																		  : "exit";
			MountedPlayerController::Restore(pc, controllerPhase);
			TraceCameraHandoff("restore-player-end");
		}

		static void CancelTransition(Owner owner, UInt32 mountPhase)
		{
			if (owner != Owner::Player) return;
			if (VehicleCamera::CancelTransitionOnStop(true, mountPhase)
				&& s_cameraTransition.active)
				s_cameraTransition.active = false;
		}

		static void ResetWeapons(Owner owner)
		{
			if (owner != Owner::Player) return;
			BankScope player(&s_playerSession);
			ResetDriveByFire();
		}

		static void FinishVehicleExit(Owner owner)
		{
			if (owner != Owner::Player) return;
			BankScope player(&s_playerSession);
			DrivingCameraMotion::ResetLook();
			DrivingCameraMotion::ResetDirector();
			ReleaseSlowmo();
			HideDashboard();
			ResetClusterState();
		}
	}

	static void StopLivingMount(bool placeAtMount, bool deferPlayerHandoff,
		const NiVector3* exitOverride, VehicleCamera::ExitReason reason)
	{
		const bool wasDriving = s_driving;
		const UInt32 mountRefID = s_vehRefID;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		const UInt32 riderRefID = pc ? pc->refID : 0;
		HorseGateTransit::Reset("ride ended");
		MountInput::Reset();
		CompanionMounts::End(true);
		HorseFalls::SetRidden(0);
		s_cur->livingMountFallCooldown = s_cur->livingMountFallLogTimer = 0;
		s_cur->livingMountFallAirborne = false;
		s_cur->livingMountFallPresentation = {};
		TESObjectREFR* ref = ResolveVehicleRef();
		Actor* mount = ref && ref->IsActor() ? (Actor*)ref : nullptr;
		SetRiderCapsuleCollision(pc, mount, false);
		RememberHorseStaminaRest(mount);
		HorseStaminaRuntime::HideHUD();
		NiVector3 exitPosition = {};
		bool haveExitPosition = false;
		if (placeAtMount && ref && pc) {
			if (exitOverride) exitPosition = *exitOverride;
			else {
				exitPosition = ref->position;
				exitPosition.x += sinf(s_heading - 1.5708f) * s_cfg.exitSideOffset;
				exitPosition.y += cosf(s_heading - 1.5708f) * s_cfg.exitSideOffset;
				exitPosition.z += 20.0f;
			}
			haveExitPosition = true;
		}
		s_moveWX = s_moveWY = 0;
		s_cur->planarMotion.speed = 0;
		s_hopperLaunchMS = 0;
		MountMotion::ResetGaits(s_cur->mountMotion, LivingMount::kIdleGroup);
		s_livingMountSolo = 0xFF;
		s_livingMountSoloTimer = 0;
		s_livingMountSoloCooldown = 0;
		s_livingMountAirSeconds = 0;
		s_livingMountLandTimer = 0;
		s_livingMountSoloHold = 0;
		s_livingMountSoloRate = 0;
		MountTemperament::Reset(s_cur->mountTemperament);
		s_livingMountSwimming = false;
		s_livingMountSwimClip = 0xFF;
		s_livingMountSwimSwitch = 0;
		s_livingMountSwimEnter = 0;
		s_livingMountSplashPending = 0;
		s_livingMountSoloFrequency = 1.0f;
		s_livingMountSoloLength = 0;
		s_livingMountSoloStruck = false;
		s_livingMountKickKeyDown = false;
		s_livingMountSlotEmptySeconds = 0;
		s_livingMountSinceOverlay = 0;
		s_livingMountLastOverlay = "none";
		s_livingMountActionWasLocked = false;
		MountMotion::ResetTurn(s_cur->mountMotion);
		s_livingMountCarryPending = false;
		s_livingMountJumpKeyDown = false;
		s_livingMountJumping = false;
		s_livingMountGait = HorseGaitPolicy::kDefaultRung;
		s_livingMountBoostDown = s_livingMountBackDown = false;
		s_livingMountBoostHeld = s_livingMountBackHeld = 0;
		s_livingMountSawAirborne = false;
		s_livingMountPairedAir = false;
		s_livingMountCellSeen = nullptr;
		s_livingMountSoundAirborne = false;
		s_livingMountJumpTime = 0;
		s_cur->mountJump.livingMountJumpBuffered = 0;
		s_cur->livingMountFastHooves = LivingMount::FastHoofState();
		HorseHoofTrace::Reset(s_vehRefID);
		ResetDriveByFire();
		if (exitOverride && haveExitPosition && reason == VehicleCamera::kNormalExit
			&& pc && pc->IsThirdPerson() && HorseMount::DismountClipActive())
			BeginHorseRiderExitBlend(pc, exitPosition);
		HorseMount::End(pc);
		CamTrim::EndDrive();
		if (reason == VehicleCamera::kDeath) {
			MountedPlayerController::Restore(pc, "death");
			RestoreCameraState(pc, reason);
			SetPlayerGhost(pc, false);
			SetPlayerCulled(pc, false);
			s_cameraTransition = CameraTransitionState();
			s_mountPhase = 0;
			s_mountTimer = 0;
			TileFloat(HudTileChild(HudRootTile(), "vehMountSCR"), "alpha", 0);
		} else {
			if (VehicleCamera::CancelTransitionOnStop(s_cur == &s_playerSession, s_mountPhase)
				&& s_cameraTransition.active)
				s_cameraTransition.active = false;
			PlayerPresentation::RestoreRider(PlayerPresentation::Owner::Player, pc, reason, deferPlayerHandoff);
		}
		if (mount && !s_cfg.mountLowSeat && reason != VehicleCamera::kDeath)
			ReleaseCombatProxy(mount, pc);
		s_combatProxyCount = 0;
		s_combatProxyDropped = 0;
		s_combatProxyTimer = 0;
		s_combatProxyFirstScan = false;
		s_combatProxyReleasing = false;
		TESForm* mountForm = LookupForm(mountRefID);
		mount = mountForm && mountForm->IsActor() ? (Actor*)mountForm : nullptr;
		//a gait left in the movement slot stays forced after the ai takes the mover
		//back, so the slot is released the way the idle edge releases it
		if (mount && !mount->GetDead())
			PresentLivingMountAnim(mount, LivingMount::kIdleGroup);
		s_curAnimGroup = 0xFF;
		ClearLivingMountMoveMode(mount);
		if (mount && !mount->GetDead()) {
			if (s_livingMountLifeStateSaved)
				SetVehicleLifeState(mount, s_livingMountSavedLifeState);
		}
		if (reason == VehicleCamera::kNormalExit)
			HorseTethers::CompletePending(mount, mountRefID, CurrentSceneQueryContext());
		else HorseTethers::CancelPending(mountRefID);
		if (haveExitPosition && !exitOverride && mount && HorseIsTethered(mount)) {
			float heading = mount->rotation.z;
			exitPosition = mount->position;
			exitPosition.x += sinf(heading - 1.5708f) * s_cfg.exitSideOffset;
			exitPosition.y += cosf(heading - 1.5708f) * s_cfg.exitSideOffset;
			exitPosition.z += 20.0f;
		}
		if (haveExitPosition && pc) {
			const ExitClearance::Ride exitRide{ref, 0, mount ? mount->rotation.z : s_heading};
			exitPosition = ExitClearance::Choose(exitRide, exitPosition);
			TeleportActor(pc, exitPosition);
			ExitClearance::Watch(exitRide, exitPosition);
			if (UInt8* controller = GetCharCtrl(pc)) {
				ClearWalkerVelocity(pc);
				ResetFallTime(pc, controller);
			}
		}
		s_driving = false;
		s_driveActive = false;
		s_vehRefID = 0;
		s_pendingStopRefID = 0;
		s_livingMountLifeStateSaved = false;
		s_livingMountSavedLifeState = 0;
		s_actions = DriveActions();
		DrivingCameraMotion::ResetDirector();
		ReleaseSlowmo();
		HideDashboard();
		ResetClusterState();
		s_cfg = s_cfgGlobal;
		if (wasDriving && mountRefID) QueueVehicleEvent(mountRefID, riderRefID, kVev_Dismount);
		Log("exit living mount %08X", mountRefID);
	}

	static void StopAiLivingMount()
	{
		const bool forced = HorseTakeover::Releasing(s_vehRefID, s_aiNpc.RefID());
		const bool wasDriving = s_driving;
		const UInt32 mountRefID = s_vehRefID;
		const UInt32 riderRefID = RideDriverForVehicle(mountRefID);
		MountProxyPair::Unbind(s_vehRefID);
		TESObjectREFR* ref = ResolveVehicleRef();
		Actor* mount = ref && ref->IsActor() ? (Actor*)ref : nullptr;
		UInt32 index = IsAiBank(s_cur) ? (UInt32)(s_cur - s_aiSessions) : kMaxAiSessions;
		auto continuation = forced ? RideContinuation::Capture(mount) : RideContinuation::Token{};
		NativeTravellerFollow::End(index);
		if (forced && !RideContinuation::Current(continuation)) return;
		RememberHorseStaminaRest(mount);
		if (forced && !RideContinuation::Current(continuation)) return;
		s_moveWX = s_moveWY = 0;
		s_cur->planarMotion.speed = 0;
		s_hopperLaunchMS = 0;
		MountMotion::ResetGaits(s_cur->mountMotion, LivingMount::kIdleGroup);
		s_livingMountSolo = 0xFF;
		s_livingMountSoloTimer = 0;
		s_livingMountSoloCooldown = 0;
		s_livingMountAirSeconds = 0;
		s_livingMountLandTimer = 0;
		s_livingMountSoloHold = 0;
		s_livingMountSoloRate = 0;
		MountTemperament::Reset(s_cur->mountTemperament);
		s_livingMountSwimming = false;
		s_livingMountSwimClip = 0xFF;
		s_livingMountSwimSwitch = 0;
		s_livingMountSwimEnter = 0;
		s_livingMountSplashPending = 0;
		s_livingMountSoloFrequency = 1.0f;
		s_livingMountSoloLength = 0;
		s_livingMountSoloStruck = false;
		s_livingMountKickKeyDown = false;
		s_livingMountSlotEmptySeconds = 0;
		s_livingMountSinceOverlay = 0;
		s_livingMountLastOverlay = "none";
		s_livingMountActionWasLocked = false;
		MountMotion::ResetTurn(s_cur->mountMotion);
		s_livingMountCarryPending = false;
		s_livingMountJumping = false;
		s_livingMountGait = HorseGaitPolicy::kDefaultRung;
		s_livingMountBoostDown = s_livingMountBackDown = false;
		s_livingMountBoostHeld = s_livingMountBackHeld = 0;
		s_livingMountSawAirborne = false;
		s_livingMountPairedAir = false;
		s_livingMountCellSeen = nullptr;
		s_livingMountSoundAirborne = false;
		s_livingMountJumpTime = 0;
		s_cur->mountJump.livingMountJumpBuffered = 0;
		s_cur->livingMountFastHooves = LivingMount::FastHoofState();
		HorseHoofTrace::Reset(s_vehRefID);
		s_cur->mountAnimation.livingMountDeferredGroup = 0xFF;
		if (index < kMaxAiSessions) {
			if (forced) {
				if (!HorseMount::AiEndChecked(index) || !RideContinuation::Current(continuation)) return;
			} else HorseMount::AiEnd(index);
		}
		if (mount && !mount->GetDead())
			PresentLivingMountAnim(mount, LivingMount::kIdleGroup);
		if (forced && !RideContinuation::Current(continuation)) return;
		s_curAnimGroup = 0xFF;
		ClearLivingMountMoveMode(mount);
		if (forced && !RideContinuation::Current(continuation)) return;
		if (mount && !mount->GetDead()) {
			if (s_livingMountLifeStateSaved)
				SetVehicleLifeState(mount, s_livingMountSavedLifeState);
		}
		if (forced && !RideContinuation::Current(continuation)) return;
		s_driving = false;
		//the rider steps off beside the mount inside the session close, which still
		//needs the mount ref and heading
		if (forced) continuation = RideContinuation::Capture(mount);
		AiSessionClosed();
		if (forced && (!RideContinuation::Current(continuation) || !HorseTakeover::WasReleased(mountRefID, riderRefID))) return;
		s_driveActive = false;
		s_vehRefID = 0;
		s_livingMountLifeStateSaved = false;
		s_livingMountSavedLifeState = 0;
		s_actions = DriveActions();
		s_cfg = s_cfgGlobal;
		if (wasDriving && mountRefID) QueueVehicleEvent(mountRefID, riderRefID, kVev_Dismount);
		Log("ai: exit living mount %08X", mountRefID);
	}

	namespace PlayerPresentation {
		static void EndRadioAndTrim(Owner owner)
		{
			if (owner != Owner::Player) return;
			VehicleRadio::EndDrive();
			CamTrim::EndDrive();
		}

		static void DetachTow(Owner owner)
		{
			if (owner != Owner::Player) return;
			Trailer::OnRideEnd();
		}

		static void ReleaseCombat(Owner owner, Actor* vehicle, PlayerCharacter* player,
			bool exposedRider)
		{
			if (owner != Owner::Player) return;
			if (vehicle && !exposedRider) ReleaseCombatProxy(vehicle, player);
			ReleaseCombatSurrogate(player);
			ThermalView::Off("ride end");
			TractorBeam::Release("ride end");
			SaucerFx::Release();
			Balloon::Release();
			HangGlider::Release();
			BoostFx::Release();
			FlatTyreFeel::Release();
			Searchlight::Reset();
			StopMissileFlights();
		}

		static void ClearCombatQueue(Owner owner)
		{
			if (owner != Owner::Player) return;
			s_combatProxyCount = 0;
			s_combatProxyDropped = 0;
			s_combatProxyTimer = 0;
			s_combatProxyFirstScan = false;
		}
	}

	//a craft whose ai ride ends in the air drops the player it carries into a fall its parachute can end
	static void DropCarriedPlayer()
	{
		if (s_cur != &s_playerSession && s_driving && s_aiDriving && s_cur->rotorAloft && PlayerSeat::Vehicle() == s_vehRefID)
			BailPlayerFromSeat();
	}

	static void StopDriving(bool placeAtVehicle, bool audioFade, bool deferPlayerHandoff,
		bool retainVehicleMotion, const NiVector3* exitOverride)
	{
		const bool playerSession = s_cur == &s_playerSession;
		DropCarriedPlayer();
		MountSwimming::Stop(s_cur->mountSwimming, s_cur->audio.sndSwim, !s_cur->aiDriving);
		if (playerSession) {
			++s_playerRideGeneration;
			RideControls::SwallowActivate();
			HorseTravel::Reset();
			HorseObstacleRuntime::Reset();
			HorseImpactAudio::Reset();
			DeckTricksRuntime::Reset();
			DeckGrindRuntime::Reset();
			DeckSpinRuntime::Reset();
			DeckGrabRuntime::Reset();
		}
		const auto presentation = playerSession
			? PlayerPresentation::Owner::Player
			: PlayerPresentation::Owner::Other;
		const bool closeAiSession = !playerSession && s_aiDriving;
		const UInt32 vehicleRefID = s_driving ? s_vehRefID : 0;
		if (playerSession) IndustrialControls::Stop(vehicleRefID);
		s_aiHandoverMountID = 0;
		s_cur->aiHandoverRob = false;
		s_cur->livingMountLifeStateLent = false;
		UInt32 riderRefID = 0;
		if (playerSession) {
			if (PlayerCharacter* pc = PlayerCharacter::GetSingleton()) riderRefID = pc->refID;
		} else riderRefID = RideDriverForVehicle(vehicleRefID);
		s_cur->motorcyclePitch = {};
		s_cur->wheelPose.motorcycleFork = {};
		RestoreDriverSway();
		RestoreCompanionSway();
		Boarding::Restore();
		if (!playerSession) RideExit::CloseDoors();
		if (placeAtVehicle && !retainVehicleMotion && !s_cur->transition.exitingCar) {
			TESObjectREFR* vehicle = ResolveVehicleRef();
			NiVector3 seat = {};
			if (vehicle && ResolveDriverBodySeat(vehicle, seat)) Boarding::SeatChange(vehicle, seat, true);
		}
		++s_cycleAPGeneration;
		if (playerSession) DrivingPause::CancelTravel();
		s_cur->recovery = RecoveryPolicy::State();
		s_cur->contacts.recoveryGroundFrame = 0;
		if (playerSession) ClearChuteFall("vehicle exit");
		if (s_cfg.livingMount) {
			if (!playerSession) StopAiLivingMount();
			else StopLivingMount(placeAtVehicle, deferPlayerHandoff, exitOverride,
				VehicleCamera::kNormalExit);
			return;
		}
		bool engineWasActive = !s_cur->audio.frame.dismountAudioStarted && (s_engineOn || s_engStartTimer > 0);
		bool profileShutdown = playerSession && audioFade && engineWasActive
			&& VehicleAudio::SelectedHasShutdownSample();
		PlayerPresentation::EndRadioAndTrim(presentation);
		PlayerPresentation::ResetWeapons(presentation);
		PlayerPresentation::DetachTow(presentation);
		if (s_vehRefID) {
			s_tyreStateMap[s_vehRefID] = s_tyrePopped;
			s_tyreLeakMap[s_vehRefID] = s_tyreLeak;
			NoteSeenVehicle(s_vehRefID);
		}
		TESObjectREFR* vehicle = ResolveVehicleRef();
		Actor* veh = vehicle && vehicle->IsActor() ? (Actor*)vehicle : nullptr;
		const bool cellAttached = vehicle && vehicle->parentCell && vehicle->parentCell->IsAttached();
		bool directHull = vehicle && OneBody::IsHull(vehicle->refID);
		bool hadHkProxy = s_hkProxyID != 0;
		s_hkBody = HkResolveBodyByID(s_hkProxyID, &s_hkWorldObj, &s_hkRoot, &s_hkRef);
		bool keepVehicleMoving = retainVehicleMotion && hadHkProxy && cellAttached
			&& (directHull || (veh && !s_cfg.oneBody));
		bool parkedPoseCaptured = false;
		bool canonicalTook = false; //the parked-pose module owns this exit
		bool canonicalExit = false; //and its candidate was accepted and applied
		ResetSkidMarks();
		if (veh && hadHkProxy) {
			keepVehicleMoving = keepVehicleMoving && s_hkBody && s_hkWorldObj && s_hkRoot;
			if (!keepVehicleMoving && cellAttached && s_hkBody && s_hkWorldObj) {
				hkpRigidBody* body = (hkpRigidBody*)s_hkBody;
				const hkVector4& linear = body->motion.linVelocity;
				const hkVector4& angular = body->motion.angVelocity;
				float linearSq = linear.x * linear.x + linear.y * linear.y + linear.z * linear.z;
				float angularSq = angular.x * angular.x + angular.y * angular.y + angular.z * angular.z;
				if (!HavokBody::RestingMotion(linearSq, angularSq))
					Log("parked: exit motion handed off linear %.3f angular %.3f",
						sqrtf(linearSq), sqrtf(angularSq));
				ResetParkedChildPose(veh);
				//the persistent hull parks in place; actor pose staging must not touch it
				if (s_cfg.oneBody) canonicalTook = true;
				else {
					if (HkActive()) ApplyChassisLeanBody(veh);
					if (s_cfg.parkedProxyLow || s_cfg.proxyLow) {
						UInt8* root = GetVehicleNode(veh);
						UInt8* lean = root ? SpliceNode(root, "Bip01", "##DrvLean") : nullptr;
						if (lean)
							Log("parked: retained proxy stance for %08X leanZ %.2f drop %.2f trim %.2f heave %.2f",
								veh->refID, ((NiAVObject*)lean)->m_transformLocal.translate.z,
								s_cur->mountSuspension.hkRigDrop >= 0 ? s_cur->mountSuspension.hkRigDrop : s_cur->mountSuspension.rigDropAuto,
								s_hkLeanTrim, s_hkPresZ);
					}
					PoseShadowRecord(veh, "exit");
					if (CanonicalParkedEnabled()) {
						canonicalTook = true;
						canonicalExit = ParkedPoseBeginCapture(veh, s_cur,
							s_aiDriving ? "ai-stop" : "exit");
					} else parkedPoseCaptured = CaptureParkedPose(veh, true);
				}
			}
			if (!keepVehicleMoving)
				HkLogPose(parkedPoseCaptured ? "exit-saved" : "exit-settle", veh);
		} else if (directHull && hadHkProxy) {
			keepVehicleMoving = keepVehicleMoving
				&& s_hkBody && s_hkWorldObj && s_hkRoot;
			HkLogPose(keepVehicleMoving ? "exit-coast" : "exit-settle", vehicle);
		}
		if (!keepVehicleMoving && directHull && s_mountPhase == 2 && placeAtVehicle)
			MotorcycleParking::Park(vehicle);
		bool settlePlayerHopper = false;
		if (!keepVehicleMoving && playerSession && placeAtVehicle && directHull
			&& s_cfg.hopper && s_hkLive && s_hkBody && s_hkProxyID
			&& !HopperGateTransit::Active()) {
			const hkpMotion& motion = ((hkpRigidBody*)s_hkBody)->motion;
			const hkVector4& linear = motion.linVelocity;
			const hkVector4& angular = motion.angVelocity;
			float linearSq = linear.x * linear.x + linear.y * linear.y + linear.z * linear.z;
			float angularSq = angular.x * angular.x + angular.y * angular.y + angular.z * angular.z;
			float groundGap = 0;
			bool groundValid = HopperHighestGroundGap(vehicle, groundGap);
			bool launchPending = s_hopperLaunchMS > 0 || s_jumpGrace > 0
				|| HopperDynamics::LaunchPending(s_hopperBounce);
			settlePlayerHopper = HopperDynamics::NeedsExitSettle(s_hopperBounce.flightActive,
				s_airborne || s_landingGate.flight,
				s_rollover || s_hkRollover.active || HkRolled(),
				launchPending, groundValid, groundGap,
				HavokBody::RestingMotion(linearSq, angularSq));
		}
		if (!keepVehicleMoving) HkDespawnProxy(settlePlayerHopper);
		PlayerPresentation::CancelTransition(presentation, s_mountPhase);
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		PlayerPresentation::RestoreRider(presentation, pc, VehicleCamera::kNormalExit, deferPlayerHandoff);
		StopEngineLoop(presentation, audioFade);
		if (HasMountedHeadlights() || s_lightsOn) SetHeadlights(nullptr, false);
		ClearMountedHeadlights();
		UpdateRearLamps(vehicle, RearLampPolicy::kOff);
		s_headlightAutoTimer = 0;
		s_headlightManualOverride = false;
		if (playerSession) {
			if (!IsPedalBike(s_cfg) && engineWasActive && !profileShutdown)
				PlayLifecycleSound(s_cfg.sndDisengage);
		}
		PlayerPresentation::ReleaseCombat(presentation, veh, pc,
			playerSession && veh && HasExposedRider(s_cfg));
		if (veh) SetVehicleLifeState(veh, Actor::kLifeState_Restrained);
		s_visualGroundLift = 0;
		if (UInt8* root = GetVehicleNode(vehicle)) {
			if (s_cfg.bicycle || s_cfg.riderProxy) SetNodeScale(root, "RiderProxy", 0);
			if (s_cfg.hoverBike && !UsesHoverBikeThrusters(s_cfg)) {
				SetNodeScale(root, "##JetL", 0.001f);
				SetNodeScale(root, "##JetR", 0.001f);
				SetNodeScale(root, "##JetLCore", 0.001f);
				SetNodeScale(root, "##JetRCore", 0.001f);
				SetNodeScale(root, "PropBlurLeft", 0.001f);
				SetNodeScale(root, "PropBlurRight", 0.001f);
			}
			ResetTireFxNodes(root);
			ExhaustPresentation::Reset(s_cur->exhaust.presentation);
			if (s_cfg.motorcycle) MotorcycleDramaFx::Reset((NiAVObject*)root);
			if (s_cfg.roost > 0) Roost::Reset((NiAVObject*)root);
			ExhaustFx::ResetScene(s_cur->exhaust, root);
			if (!keepVehicleMoving) {
				s_steerVis = 0;
				ApplyWheelSteer(vehicle, 0, 0);
			}
			if (directHull && (s_cur->mountSuspension.restingWheelPose || PuncturedTyre::FindTruckRig((NiAVObject*)root))) {
				//the parked owner retains settled travel, not a fresh bind pose
				s_tyreVisualBase.erase(vehicle->refID);
			} else if (directHull) {
				ResetParkedPoseChannels(vehicle);
				RestoreNodeRest(root);
				if (PuncturedTyre::FindOnVehicle((NiAVObject*)root))
					s_tyreVisualBase.erase(vehicle->refID);
			} else if (!keepVehicleMoving && !canonicalExit && !s_cfg.oneBody)
				RestoreNodeRest(root);
		}
		ApplyDoorDamageState(vehicle);
		UpdateVehicleDamageSmoke(vehicle, s_cfg, VehicleHealthFraction(vehicle));
		if (veh) {
			if (UInt8* vcc = GetCharCtrl(veh)) {
				memset(vcc + 0x4F0, 0, 12);
				ResetFallTime(veh, vcc);
			}
			if (UInt8* ad = GetVehicleAnimData(veh))
				if (UInt8* seq = *(UInt8**)(ad + 0xE4))
					*(float*)(seq + 0x28) = 0.001f;
			if (!keepVehicleMoving && parkedPoseCaptured) {
				if (const ParkedPose* pose = FindParkedPose(veh)) ApplyParkedPose(veh, *pose);
				MarkParkedFrozen(veh);
				if (!veh->GetDead() && cellAttached && s_cfg.parkedHull
					&& !s_cfg.oneBody
					&& (s_cfg.parkedProxyLow || s_cfg.proxyLow))
					s_parkedHullQueue.push_back(veh->refID);
				Log("parked: exact driven pose locked for %08X", veh->refID);
			} else if (!keepVehicleMoving && !canonicalTook) {
				s_parkedPoses.erase(veh->refID);
				s_parkedMotion.erase(veh->refID);
				if (cellAttached) {
					PrepareFreshParkedPose(veh);
					if (CanonicalParkedEnabled())
						ParkedPoseBeginCapture(veh, s_cur, s_aiDriving ? "ai-stop" : "exit");
				}
			}
		}
		TESObjectREFR* exitVehicle = placeAtVehicle ? vehicle : nullptr;
		if (exitVehicle) {
			NiVector3 exitPos;
			NiAVObject* deckStand = nullptr;
			if (s_cfg.boat && !exitOverride && playerSession) {
				static NiFixedString deckName = NiFixedString::Intern("BoatDeckStand");
				if (NiNode* root = exitVehicle->GetRefNiNode())
					deckStand = root->GetObjectByName(&deckName);
			}
			if (exitOverride)
				exitPos = *exitOverride;
			else if (deckStand)
				exitPos = deckStand->m_transformWorld.translate;
			else {
				exitPos = exitVehicle->position;
				exitPos.x += sinf(s_heading - 1.5708f) * s_cfg.exitSideOffset;
				exitPos.y += cosf(s_heading - 1.5708f) * s_cfg.exitSideOffset;
				exitPos.z += 20.0f;
			}
			if (s_cfg.boat && !deckStand && !exitOverride) {
				float water = 0, ground = 0;
				int material = 0;
				if (ProbeWaterHeight(exitPos, exitVehicle->parentCell, water)) {
					exitPos.z = water + 8.0f;
					if (ProbeGround(exitPos.x, exitPos.y, water + 100.0f,
							VehicleFilterInfo(exitVehicle, LAYER_CAMERAPICK), &ground, &material,
							nullptr, exitVehicle, pc)
						&& ground >= water && ground <= water + 96.0f)
						exitPos.z = ground + 3.0f;
				}
			}
			const bool clearance = playerSession && !deckStand && !s_cfg.boat;
			const ExitClearance::Ride exitRide{exitVehicle, s_hkProxyID, s_heading};
			if (clearance) exitPos = ExitClearance::Choose(exitRide, exitPos);
			TeleportActor(pc, exitPos);
			if (clearance) ExitClearance::Watch(exitRide, exitPos);
			if (deckStand) {
				SetAngleZ(pc, 0, 0, s_heading);
				Log("boat: released helm onto deck %.1f/%.1f/%.1f", exitPos.x, exitPos.y, exitPos.z);
			}
		}
		if (playerSession)
			if (UInt8* cc = GetCharCtrl(pc)) {
				ClearWalkerVelocity(pc);
				ResetFallTime(pc, cc);
				MountedPlayerController::Log("exit-warp", pc);
			}
		s_driving = false;
		if (closeAiSession) AiSessionClosed();
		s_driveActive = false;
		s_hopperBounce = HopperDynamics::State();
		s_hopperLaunchMS = 0;
		s_hoverMotion = HoverDynamics::State();
		s_hoverGlide = HoverGlide::State();
		s_cur->hoverPublication = {};
		s_impactBailoutPending = false;
		s_balanceBailoutPending = false;
		s_riderBalance = VehicleBailout::BalanceLossState();
		s_bailoutCoastPending = BailoutCoastPending();
		PlayerPresentation::ClearCombatQueue(presentation);
		//player exits hand their live bank to an active coast slot, ai stops park in
		//place unless the stop asked to retain motion (a killed driver careens on)
		if (keepVehicleMoving) {
			BeginUnoccupiedCoast(vehicle);
			PlayerPresentation::FinishVehicleExit(presentation);
			if (vehicleRefID) QueueVehicleEvent(vehicleRefID, riderRefID, kVev_Dismount);
			Log("exit vehicle, coast retained");
			return;
		}
		s_roadFollowHk = 0;
		s_landCaptureHk = s_landCaptureTime = 0;
		s_landReboundHk = s_landReboundTime = 0;
		s_landReboundPending = false;
		s_landResponse = DrivingDynamics::LandingResponseState();
		s_tumbleDamage = DrivingDynamics::TumbleDamageState();
		s_fCollVel = s_fCollTimer = s_fCollEnergyKJ = 0;
		s_fCollTumble = false;
		s_landCandidateImpact = LandingImpact();
		s_cur->landingDamage = LandingDamage::State();
		s_landingGate = DrivingDynamics::LandingContactGate();
		s_cur->springs.singleTrackRearContact = DrivingDynamics::ContactReleaseGrace();
		s_vehRefID = 0;
		s_cur->planarMotion.speed = 0;
		PlayerPresentation::FinishVehicleExit(presentation);
		s_cfg = s_cfgGlobal;
		if (vehicleRefID) QueueVehicleEvent(vehicleRefID, riderRefID, kVev_Dismount);
		Log("exit vehicle");
	}

	//npc route driving: the same solver and pipeline with an ai input producer, running
	//in its own session bank alongside the player's

	void RideRequestsAccess::DefaultRoutePath(char* buf, size_t n)
	{
		snprintf(buf, n, "Data\\config\\drivables\\routes\\%s.txt",
			s_cfgGlobal.aiTestRoute[0] ? s_cfgGlobal.aiTestRoute : "recorded");
	}

	static bool LoadAiRoute(const char* name)
	{
		return RideNavigation::LoadRoute(s_cur->navigation, name, s_cfgGlobal.aiTestRoute);
	}

	namespace RideNavigationAccess {
		Vehicle ReadVehicle(UInt32 id)
		{
			auto* bank = SessionForVehicle(id);
			return bank ? Vehicle{true, bank->driving, bank->planarMotion.fvWX, bank->planarMotion.fvWY, bank->heading, bank->aiMountRight}
						: Vehicle();
		}
		bool VehicleAlive(TESObjectREFR* vehicle) { return AiVehicleAlive(vehicle); }
		SceneQueries::Context RayContext() { return {s_hkBody, 0, nullptr}; }
		SceneQueries::Context GroundContext() { return CurrentSceneQueryContext(); }
		void VisitObstacles(void (*visit)(UInt32, void*), void* context)
		{
			ParkedDiscovery::Visit(visit, context);
			for (int i = 0; i < 16; i++) visit(s_liveVehicles[i], context);
			for (auto& pm : s_parkedMotion) visit(pm.first, context);
			for (UInt32 i = 0; i < OneBody::HullCount(); i++) {
				UInt32 hullID = 0, profileID = 0;
				float hp = 0;
				OneBody::GetHullRecord(i, hullID, profileID, hp);
				visit(hullID, context);
			}
		}
		Powertrain ReadPowertrain()
		{
			return {s_engineOn, (int)s_dynamics.gear, s_dynamics.engineOmega,
				s_dynamics.clutch, s_dynamics.patch[2].wheelOmega};
		}

		Drive ReadDrive()
		{
			Drive drive = {s_dynamics.yawRate, s_dynamics.differentialTargetYaw,
				s_dynamics.differentialYawMoment, s_tpPrev, s_cur->steering.fSteerDeg,
				s_cur->beached.stalled};
			for (int w = 0; w < 4; w++) {
				drive.support[w] = s_cur->springs.fWheelSupport[w];
				drive.grounded[w] = s_cur->springs.fWheelGnd[w];
			}
			return drive;
		}
	}

	//a wandering horse trots, the car cruise would have it galloping everywhere

	//a seat needs a body with a skeleton, the same wait the vehicle gets

	static DriveActions AiDriveActions(TESObjectREFR* veh, float dt)
	{
		const auto continuation = RideContinuation::Capture();
		bool rotorcraft = IsVtolAircraft(s_cfg);
		const char* navigationEnd = nullptr;
		//a driven hull's body velocity is read back every step, its ref only moves when the scene publishes it, so a
		//frame-to-frame ref delta reads 0 on one frame and double the next
		float measured = s_cfg.havokDrive && !s_cfg.livingMount
			? sqrtf(s_cur->planarMotion.fvWX * s_cur->planarMotion.fvWX + s_cur->planarMotion.fvWY * s_cur->planarMotion.fvWY)
			: s_trueHorizMS;
		DriveActions actions = RideNavigation::Controls(s_cur->navigation, veh, s_cfg,
			{s_cur->rideSource, s_cur->aiDismountStage,
				IsAiBank(s_cur) ? (UInt32)(s_cur - s_aiSessions) : kMaxAiSessions},
			{s_heading, s_cur->planarMotion.speed, measured},
			//a rotorcraft chases at its own top speed, the road cruise would leave it behind
			{rotorcraft ? s_cfg.topSpeed / 70.0f * s_cfgGlobal.aiAirSpeedScale : s_cfgGlobal.aiCruise,
				rotorcraft ? s_cfgGlobal.aiAirLeash : s_cfgGlobal.chaseLeash, s_cfgGlobal.horseGaitLadder},
			navigationEnd, dt);
		if (!RideContinuation::Current(continuation)) {
			DriveActions stopped;
			stopped.brake = 1;
			return stopped;
		}
		if (rotorcraft && navigationEnd)
			AirChase::HaulBack(veh, s_cur->navigation, s_cfgGlobal.aiAirLeash, navigationEnd);
		if (!rotorcraft && s_cur->navigation.chaseTargetID && HuntRouting::GroundHunter(s_cfg)) {
			auto drive = RideNavigationAccess::ReadDrive();
			float leash = s_cur->navigation.leashOverride > 100.0f ? s_cur->navigation.leashOverride : s_cfgGlobal.chaseLeash;
			if (HuntRouting::HaulBack(s_cur->navigation.haul, veh, s_cur->navigation.chaseTargetID, leash, drive.grounded, dt)) {
				s_cur->navigation.pursuit = AiSteering::PursuitState();
				s_cur->navigation.pursuit.phase = AiSteering::kDriving;
				s_cur->navigation.wander = WanderSteer::State();
				s_cur->navigation.wander.rng = s_vehRefID * 2654435761u + 1;
				s_cur->navigation.sight = HuntRouting::Sight();
				navigationEnd = nullptr;
			}
		}
		if (IsAiBank(s_cur) && s_cur->rideSource == kRide_Traffic) {
			auto drive = RideNavigationAccess::ReadDrive();
			bool unsupported = !drive.grounded[0] && !drive.grounded[1] && !drive.grounded[2] && !drive.grounded[3];
			AiUnstick::Frame(veh, s_cfg, (UInt32)(s_cur - s_aiSessions), s_cur->navigation, actions, dt, navigationEnd,
				unsupported);
			if (!RideContinuation::Current(continuation)) {
				DriveActions stopped;
				stopped.brake = 1;
				return stopped;
			}
		}
		//a reason already pending outranks what navigation reports this frame
		if (navigationEnd && !s_aiEndReason) s_aiEndReason = navigationEnd;
		return actions;
	}

	//the seated driver: a real npc resolved by editor id. the capsule parks high above
	//the hull exactly like the player's (an overlapping capsule ladder-launches through
	//depenetration), the visible body is re-posed into the seat by the driver-body system

	Actor* CurrentDriverActor()
	{
		if (!s_aiDriving) return (Actor*)PlayerCharacter::GetSingleton();
		return s_aiNpc.Resolve();
	}

	//true from the first frame for an open cab that will pair its driver into the seat, before the seat frame is up
	static bool OpenCabSeatsDriver(TESObjectREFR* veh)
	{
		return SeatsOpenCabDriver(s_cfg) && s_seatedRiderActive && OneBody::IsHull(veh->refID);
	}

	//the same for a cab that will seal its seated driver, before the ghost is up
	static bool CabSealsDriver(TESObjectREFR* veh)
	{
		return (!HasExposedOccupants(s_cfg) || HasEnclosedCabin(s_cfg)) && !HasExposedRider(s_cfg)
			&& !s_cfg.livingMount && s_seatedRiderActive && OneBody::IsHull(veh->refID);
	}

	//a closed cab seats its ghosted driver for real once the capsule is paired with the hull
	static bool SealedSeat(Actor* npc, TESObjectREFR* veh, bool protect, NiVector3& seat)
	{
		if (!protect || !s_aiNpc.GhostApplied() || !OneBody::IsHull(veh->refID)
			|| !SealedRiderPosition(veh, seat)) return false;
		if (!MountProxyPair::BindVehicle(npc, veh, s_hkProxyID)) return false;
		if (SealedCab::Seal(npc, veh)) return true;
		MountProxyPair::Unbind(npc->refID);
		return false;
	}

	static void AiNpcSeatFrame(TESObjectREFR* veh, float dt)
	{
		if (!s_aiNpc.RefID()) return;
		Actor* owned = s_aiNpc.OwnedActor();
		bool disabled = owned && owned->GetDisabled();
		Actor* npc = s_aiNpc.Resolve();
		if (!npc) {
			//a corpse is never touched inside the save window, the next frame releases it
			if (SaveLoadWindowOpen()) return;
			UInt32 lostID = s_aiNpc.RefID();
			ReleaseSeatBody(owned, veh, !owned || !owned->GetDead());
			SeatOccupancy::ReleaseVehicle(veh->refID, true, disabled ? "driver disabled" : "driver lost");
			if (disabled || s_cfgGlobal.driverDeathEndsRide) {
				//remember who died for the end event, then let the car careen on
				s_cur->rideDriverParamID = lostID;
				s_cur->rideEndReason = disabled ? kEnd_Stopped : kEnd_DriverLost;
				s_aiEndReason = disabled ? "driver disabled" : "driver lost";
				Log("ai: driver %08X %s", lostID, s_aiEndReason);
			} else Log("ai: driver lost, continuing driverless");
			return;
		}
		bool protect = !HasExposedOccupants(s_cfg) || HasEnclosedCabin(s_cfg);
		s_aiNpc.ApplyProtection(npc, protect);
		//the seat needs a body, a driver whose model is streaming or went with its
		//cell waits without being moved or posed
		if (!npc->GetRefNiNode()) return;
		//raw sit state 3 = fully seated in chair (Actor+0x1AC cache): packages idle out,
		//but the chair idle then blends over a seated base and can slump. the player's
		//chair idle plays over a standing base
		if (s_cfgGlobal.aiDriverSitState) {
			s_aiNpc.Restrain(npc);
		}
		if (s_cfgGlobal.aiDriverClearHeadTrack && npc->baseProcess)
			npc->baseProcess->ClearAllHeadTrackTargets();
		float seatZ = s_cfg.seatZOffset;
		if (HkActive() && seatZ < 380.0f) seatZ = 380.0f;
		if (s_cfg.livingMount && s_cfg.mountLowSeat) {
			UInt32 seatIndex = IsAiBank(s_cur) ? (UInt32)(s_cur - s_aiSessions) : kMaxAiSessions;
			seatZ = MountSeatHeight(false, HorseMount::AiSaddleHeight(seatIndex));
			SetRiderCapsuleCollision(npc, (Actor*)veh, true);
		}
		NiVector3 seat = veh->position;
		seat.x += sinf(s_heading) * s_cfg.seatFwdOffset;
		seat.y += cosf(s_heading) * s_cfg.seatFwdOffset;
		seat.z += seatZ;
		NiVector3 riderSeat;
		bool sealed = false;
		if (ExposedRiderPosition(npc, veh, riderSeat)
			&& MountProxyPair::BindVehicle(npc, veh, s_hkProxyID)) seat = riderSeat;
		else if (SealedSeat(npc, veh, protect, riderSeat)) {
			seat = riderSeat;
			sealed = true;
		}
		if (!sealed && SealedCab::IsSealed(npc->refID)) {
			SealedCab::Unseal(npc->refID, npc, "seat lost");
			MountProxyPair::Unbind(npc->refID);
		}
		TeleportActor(npc, seat);
		SetAngleZ(npc, 0, 0, s_heading);
		if (UInt8* cc = GetCharCtrl(npc)) {
			memset(cc + 0x4F0, 0, 12);
			ResetFallTime(npc, cc);
			//weightless while parked in the sky, an unmanaged frame must never start a fall
			*(float*)(cc + 0x54C) = 0;
		}
		auto driverContinuation = RideContinuation::Capture(npc);
		auto vehicleContinuation = RideContinuation::Capture(veh->IsActor() ? (Actor*)veh : nullptr);
		MaintainSeatedRider(npc, dt);
		if (!RideContinuation::Current(driverContinuation)
			|| !RideContinuation::Current(vehicleContinuation)) return;
		if (IsAiBank(s_cur)) {
			UInt32 index = (UInt32)(s_cur - s_aiSessions);
			if (AiRiderActive(index)) {
				BicycleRider& rider = AiRider(index);
				SyncBicycleRiderNode(rider, npc, veh);
				MaintainBicycleBodyIdle(rider, npc, dt);
			}
		}
		//the same signals the player feeds the packs, read from the bank's own actions
		if (DeckAnim::Active(s_deckAnim)) {
			DeckAnim::Signals sig;
			sig.speedMS = fabsf(s_cur->deckRide.motion.velocity);
			sig.kicking = s_actions.throttle > 0.1f;
			sig.kickPhase = s_cur->deckRide.motion.kickPhase;
			sig.steer = s_actions.steer;
			sig.brake = s_actions.brake > 0.1f || s_actions.reverse > 0.1f;
			sig.crouch = false;
			sig.airborne = s_airborne || s_jumpGrace > 0.05f;
			sig.flipping = s_cur->deckRide.flipTime > 0;
			sig.balanceStrain = 0;
			sig.pushRate = s_cfg.deckPushRate;
			DeckAnim::Update(s_deckAnim, npc, sig, dt);
		} else if (CycleAnim::Active(s_cycleAnim)) {
			CycleAnim::Signals sig;
			sig.speedMS = fabsf(s_dynamics.forward);
			sig.cadenceRPM = s_cur->drivetrain.rpm;
			sig.pedalling = s_actions.throttle > .1f;
			sig.topSpeedMS = s_cfg.topSpeed / 70.0f;
			sig.steer = s_actions.steer;
			sig.brake = s_actions.brake > 0.1f || s_actions.reverse > 0.1f;
			sig.sprint = s_boostActive;
			sig.standing = s_cfg.bicycleStandRise > 0;
			sig.wheelie = false;
			sig.jump = false;
			sig.airborne = s_airborne;
			CycleAnim::Update(s_cycleAnim, npc, sig, dt);
		}
	}

	static void AiNpcSeat(Actor* npc, TESObjectREFR* veh);

	static void AiNpcBegin(TESObjectREFR* veh)
	{
		s_aiNpc.Reset();
		if (s_cur->rideDriverParamID) {
			TESForm* df = LookupForm(s_cur->rideDriverParamID);
			Actor* driver = df && df->IsActor() ? (Actor*)df : nullptr;
			if (driver && driver->parentCell && !driver->GetDead() && driver->baseProcess)
				AiNpcSeat(driver, veh);
			else Log("ai: supplied driver %08X unavailable, ghost ride",
				s_cur->rideDriverParamID);
			return;
		}
		//script and traffic rides without a driver stay ghosted, the configured
		//test npc only backs the hotkey
		if (s_cur->rideSource != kRide_Hotkey) return;
		if (!s_cfgGlobal.aiDriverRef[0]) return;
		//0x483A00 = console editor-id lookup, runtime map keeps persistent refs
		TESForm* f = ((TESForm * (__cdecl*)(const char*))0x483A00)(s_cfgGlobal.aiDriverRef);
		if (!f || !f->IsActor()) {
			Log("ai: driver '%s' not found, ghost ride", s_cfgGlobal.aiDriverRef);
			return;
		}
		Actor* npc = (Actor*)f;
		if (!npc->parentCell || npc->GetDead() || !npc->baseProcess) {
			Log("ai: driver '%s' unavailable (cell %d dead %d), ghost ride",
				s_cfgGlobal.aiDriverRef, npc->parentCell ? 1 : 0, npc->GetDead() ? 1 : 0);
			return;
		}
		AiNpcSeat(npc, veh);
	}

	static void AiNpcSeat(Actor* npc, TESObjectREFR* veh)
	{
		s_aiNpc.Bind(npc);
		LogCombatActorState(npc->refID, "driver-seat");
		//a driver summoned from an unloaded area needs the engine move, a raw
		//position write never streams actor 3d in
		if (!npc->GetRefNiNode()) {
			RideBoarding::MoveLateDriver(npc, veh);
			Log("ai: driver %08X engine-moved to the vehicle for 3d", npc->refID);
		}
		StartSeatedRider(npc, veh);
		//the dynamic chair idle chains npc doze variants the player never runs,
		//a plain static sit keeps his head up. an exposed vehicle seats the npc
		//in its own saddle pose instead
		Config* seatProfile = ProfileForVehicle(veh);
		if (seatProfile && seatProfile->livingMount) {
			//the saddle clips own the idle channel exactly as they do for the player,
			//the driver body only keeps the weapon holstered
			bool saddle = false;
			if (IsAiBank(s_cur)) {
				//the climb comes from whichever side the rider stood nearer
				NiVector3 leftFeet, rightFeet;
				float leftYaw = 0, rightYaw = 0;
				bool right = false;
				if (HorseMount::MountGroundPoint(veh, *seatProfile, false, leftFeet, leftYaw)
					&& HorseMount::MountGroundPoint(veh, *seatProfile, true, rightFeet, rightYaw)) {
					float lx = leftFeet.x - npc->position.x, ly = leftFeet.y - npc->position.y;
					float rx = rightFeet.x - npc->position.x, ry = rightFeet.y - npc->position.y;
					right = rx * rx + ry * ry < lx * lx + ly * ly;
				}
				s_cur->aiMountRight = right;
				s_cur->aiDismountStage = 0;
				s_cur->aiDismountTimer = 0;
				saddle = HorseMount::AiBegin((UInt32)(s_cur - s_aiSessions), npc, veh, right);
			}
			if (saddle) s_seatedRiderIdleFormID = 0;
			else SetSeatedRiderIdleForm(npc, s_cfgGlobal.aiDriverIdle);
			Log("ai: driver %08X takes the reins%s", npc->refID,
				saddle ? " in the saddle pack" : "");
			return;
		}
		if (seatProfile && HasExposedRider(*seatProfile) && seatProfile->bodyIdleLow) {
			UInt32 saddleIdle = SiblingFormID(veh, seatProfile->bodyIdleLow);
			TESForm* bodyForm = LookupForm(saddleIdle);
			TESIdleForm* body = bodyForm && bodyForm->typeID == kFormType_TESIdleForm
				? (TESIdleForm*)bodyForm
				: nullptr;
			//a pack vehicle runs the player's own state machine on the npc, the static
			//saddle pose is only for rides without one
			bool pack = false;
			if (body && seatProfile->deckPropulsion && seatProfile->deckAnimPack)
				pack = DeckAnim::Begin(s_deckAnim, npc, body);
			else if (body && !seatProfile->deckPropulsion && seatProfile->bicycleAnimPack)
				pack = CycleAnim::Begin(s_cycleAnim, npc, body);
			if (pack)
				Log("ai: driver %08X runs the %s pack", npc->refID,
					seatProfile->deckPropulsion ? "deck" : "cycle");
			//the same gate the player's mount uses for the procedural rider: pivot on
			//the frame node, hands on the grips, feet on the pedals. the rider owns the
			//idle channel from here, the driver body only keeps the weapon holstered
			bool bank = IsAiBank(s_cur);
			if (bank && seatProfile->bicycle && seatProfile->riderViewModel) {
				UInt32 index = (UInt32)(s_cur - s_aiSessions);
				SetAiRiderActive(index, false);
				BicycleRider& rider = AiRider(index);
				rider.cyclePack = &s_cycleAnim;
				rider.deckPack = &s_deckAnim;
				StartBicycleRider(rider, npc, veh);
				SetAiRiderActive(index, true);
				s_seatedRiderIdleFormID = 0;
				Log("ai: driver %08X rides the procedural rider", npc->refID);
			} else if (pack) s_seatedRiderIdleFormID = 0;
			else SetSeatedRiderIdleForm(npc, saddleIdle);
		} else if (seatProfile && seatProfile->driverIdleLow)
			//the seat is trimmed to the profile's fitted driver clip, whoever drives
			SetSeatedRiderIdleForm(npc, SiblingFormID(veh, seatProfile->driverIdleLow));
		else SetSeatedRiderIdleForm(npc, s_cfgGlobal.aiDriverIdle);
		Log("ai: driver %08X takes the wheel", npc->refID);
		RiderOutfit::Report(npc);
	}

	//chase drivers are their own npcs, never the configured route driver: that editor id
	//points at the player's follower and the passenger system owns them

	static void ChaseDriverBegin(TESObjectREFR* veh)
	{
		s_aiNpc.Reset();
		if (s_cur->rideDriverParamID) {
			TESForm* df = LookupForm(s_cur->rideDriverParamID);
			Actor* driver = df && df->IsActor() ? (Actor*)df : nullptr;
			if (driver && driver->parentCell && !driver->GetDead() && driver->baseProcess)
				AiNpcSeat(driver, veh);
			else Log("chase: supplied driver %08X unavailable, ghost ride",
				s_cur->rideDriverParamID);
			return;
		}
		const char* spec = s_cfgGlobal.chaseDriverRef;
		if (!spec[0]) return;
		TESForm* form = nullptr;
		UInt32 formID = 0;
		//a full hex form id resolves without depending on runtime editor id retention
		if (ParseConfigUInt(spec, 16, formID) && formID > 0xFF)
			form = LookupForm(formID);
		if (!form)
			form = ((TESForm * (__cdecl*)(const char*))0x483A00)(spec);
		if (!form) {
			Log("chase: driver '%s' not found, ghost ride", spec);
			return;
		}
		Actor* npc = nullptr;
		if (form->typeID == kFormType_TESNPC || form->typeID == kFormType_TESCreature) {
			TESObjectREFR* spawned = ((TESObjectREFR * (__cdecl*)(TESObjectREFR*, TESForm*, UInt32, UInt32, UInt32, float)) kAddr_PlaceAtMe)(veh, form, 1, 0, 0, 0);
			if (!spawned || !spawned->IsActor()) {
				Log("chase: driver spawn failed for '%s'", spec);
				return;
			}
			RiderOutfit::Dress(spawned);
			s_chaseDriverSpawnedID = spawned->refID;
			npc = (Actor*)spawned;
		} else if (form->IsActor()) npc = (Actor*)form;
		if (!npc || npc->GetDead() || !npc->baseProcess) {
			Log("chase: driver '%s' unusable, ghost ride", spec);
			return;
		}
		AiNpcSeat(npc, veh);
	}

	static void ChaseDriverCleanup()
	{
		if (!s_chaseDriverSpawnedID) return;
		TESForm* form = LookupForm(s_chaseDriverSpawnedID);
		//a killed driver leaves a lootable corpse, only a living leftover despawns
		if (form && form->IsActor()) {
			if (((Actor*)form)->GetDead())
				Log("chase: spawned driver %08X left dead", s_chaseDriverSpawnedID);
			else {
				SafeDeleteSpawnedRef((TESObjectREFR*)form);
				Log("chase: spawned driver %08X doomed", s_chaseDriverSpawnedID);
			}
		}
		s_chaseDriverSpawnedID = 0;
	}

	static void AiNpcEnd(bool restoreWeapon)
	{
		if (!s_aiNpc.RefID()) return;
		const UInt32 riderID = s_aiNpc.RefID(), horseID = s_vehRefID;
		const bool forced = HorseTakeover::Releasing(horseID, riderID);
		if (!s_aiNpc.Resolve()) {
			Actor* owned = s_aiNpc.OwnedActor();
			ReleaseSeatBody(owned, ResolveVehicleRef(), !owned || !owned->GetDead());
			if (forced) HorseTakeover::Released(horseID, riderID);
			return;
		}
		auto continuation = forced ? RideContinuation::Capture(s_aiNpc.OwnedActor()) : RideContinuation::Token{};
		SealedCab::Unseal(s_aiNpc.RefID(), s_aiNpc.OwnedActor(), "ride-end");
		MountProxyPair::Unbind(s_aiNpc.RefID());
		s_aiNpc.ReleaseProtection("ride-end");
		if (forced && !RideContinuation::Current(continuation)) return;
		Actor* npc = s_aiNpc.Resolve();
		if (IsAiBank(s_cur)) {
			UInt32 index = (UInt32)(s_cur - s_aiSessions);
			if (AiRiderActive(index)) {
				if (npc) StopBicycleRider(AiRider(index), npc);
				if (forced && !RideContinuation::Current(continuation)) return;
				SetAiRiderActive(index, false);
			}
		}
		if (npc) {
			DeckAnim::End(s_deckAnim, npc);
			if (forced && !RideContinuation::Current(continuation)) return;
			CycleAnim::End(s_cycleAnim, npc);
			if (forced && !RideContinuation::Current(continuation)) return;
		} else {
			s_deckAnim = DeckAnim::Rider();
			s_cycleAnim = CycleAnim::Rider();
		}
		StopSeatedRider(npc, restoreWeapon && npc != nullptr);
		if (forced && !RideContinuation::Current(continuation)) return;
		if (npc && !HasExposedRider(s_cfg))
			if (NiNode* root = npc->GetRefNiNode()) root->SetHidden(false);
		if (npc) {
			if (UInt8* cc = GetCharCtrl(npc)) *(float*)(cc + 0x54C) = 1.0f;
			TESForm* vf = s_vehRefID ? LookupForm(s_vehRefID) : nullptr;
			TESObjectREFR* vehicle = vf && (vf->IsActor() || vf->typeID == kFormType_TESObjectREFR)
				? (TESObjectREFR*)vf
				: nullptr;
			bool stood = false;
			if (forced) {
				NiVector3 position;
				if (!HorseTakeover::ReleasePosition(npc, position)) return;
				TeleportActor(npc, position);
				if (!RideContinuation::Current(continuation)) return;
			} else {
				auto exit = AiRideEnd::Place(npc, vehicle, s_cfg, s_prevPos, s_heading, s_cur->aiMountRight,
					s_cur->aiStop.clipSeconds > 0);
				stood = exit.stood;
				TeleportActor(npc, {exit.at.x, exit.at.y, exit.at.z});
				if (stood) SetAngleZ(npc, 0, 0, exit.yaw);
			}
			if (UInt8* cc = GetCharCtrl(npc)) {
				memset(cc + 0x4F0, 0, 12);
				ResetFallTime(npc, cc);
			}
			Log("ai: driver %08X released%s", s_aiNpc.RefID(), stood ? " on the standing point" : "");
		} else Log("ai: driver %08X released while unloaded", s_aiNpc.RefID());
		s_aiNpc.Reset();
		if (forced) HorseTakeover::Released(horseID, riderID);
	}

	//the release stands the ex rider beside the bike, the shove comes from the saddle
	//so they go sprawling away from it. same engine knockdown the run-over uses
	constexpr float kRobPushForce = 10.0f;

	static void RobRider(UInt32 riderID, TESObjectREFR* mount)
	{
		TESForm* form = LookupForm(riderID);
		Actor* rider = form && form->IsActor() ? (Actor*)form : nullptr;
		if (!rider || !rider->baseProcess || !rider->parentCell
			|| rider->IsDeleted() || rider->GetDead()) return;
		UInt32 identity = (UInt32)rider;
		UInt32 mountID = mount ? mount->refID : 0;
		NiVector3 from = mount ? mount->position : rider->position;
		//the engine's attacked reaction bails on a ragdolling actor, so the answer goes before the shove
		PlayerCharacter* thief = PlayerCharacter::GetSingleton();
		RobbedRider::Answer(riderID, thief ? thief->refID : 0);
		form = LookupForm(riderID);
		rider = form && (UInt32)form == identity && form->IsActor() ? (Actor*)form : nullptr;
		if (!rider || !rider->baseProcess || !rider->parentCell
			|| rider->IsDeleted() || rider->GetDead()) return;
		rider->baseProcess->PushActorAway(rider, from.x, from.y, from.z,
			rider->AdjustPushForce(kRobPushForce));
		Log("rob: rider %08X shoved off %08X from %.0f/%.0f/%.0f", riderID,
			mountID, from.x, from.y, from.z);
	}

	//a riding npc keeps its capsule parked in the sky, so the melee hit frame's facing
	//target search (CombatUtilities::GetFacingTarget, called from the hit resolver at
	//0x8991E2) never sees them while a bullet still finds the skeleton. when the
	//search comes back empty for the player, a rider whose saddle is within reach and
	//in front is handed back instead
	//hostiles and the player's exposed rides: a shove off a slow ride, a ridden hull
	//that gives out under fire, and a vacated ride taken for a chase
	static Actor* HostileNear(PlayerCharacter* pc, const NiVector3& point, float range,
		bool onFoot)
	{
		ProcessManager* manager = ProcessManager::Get();
		if (!manager || !manager->objects.data) return nullptr;
		UInt32 upper = manager->objects.firstFreeEntry;
		if (upper > manager->objects.capacity) upper = manager->objects.capacity;
		UInt32 begin = manager->beginOffsets[0];
		UInt32 end = manager->endOffsets[0];
		if (begin > upper) begin = upper;
		if (end > upper) end = upper;
		Actor* best = nullptr;
		float bestD2 = range * range;
		for (UInt32 i = begin; i < end; i++) {
			MobileObject* object = manager->objects.data[i];
			if (!object || object->typeID != kFormType_Character) continue;
			Actor* actor = (Actor*)object;
			if (actor == pc || !actor->refID || !actor->parentCell || !actor->renderState
				|| !actor->renderState->rootNode || !actor->baseProcess
				|| actor->baseProcess->processLevel != 0
				|| actor->lifeState != Actor::kLifeState_Alive || actor->isTeammate
				|| !actor->isInCombat || actor->combatTarget != (Actor*)pc
				|| actor->GetHasKnockedState() || IsRegisteredVehicleActor(actor)
				|| IsAiSessionDriver(actor->refID))
				continue;
			if (onFoot && actor->GetSitSleepState()) continue;
			float dx = actor->position.x - point.x, dy = actor->position.y - point.y,
				  dz = actor->position.z - point.z;
			float d2 = dx * dx + dy * dy + dz * dz;
			if (!std::isfinite(d2) || d2 >= bestD2) continue;
			bestD2 = d2;
			best = actor;
		}
		return best;
	}

	namespace ShoveOffBike {
		constexpr UInt32 kPushIdle = 0x0003C79A; //Loose3rdPBrahminPush
		constexpr float kRange = 300.0f;
		constexpr float kMaxSpeed = 260.0f;
		constexpr float kContactDelay = 0.45f;
		constexpr float kCooldown = 6.0f;
		constexpr float kNpcCooldown = 10.0f;
		constexpr float kDamage = 8.0f;
		//watch window for a push that never knocks, a knockdown holds it open until the player is up
		constexpr float kGetUpWatchSeconds = 8.0f;

		static UInt32 s_pendingNpcID = 0;
		static float s_pendingTimer = 0;
		static float s_cooldown = 0;
		static UInt32 s_recentNpc[8] = {};
		static float s_recentUntil[8] = {};
		static float s_clock = 0;
		static UInt32 s_logs = 0;
		//the ride ends on the frame the throw is called, the push lands on the next
		//on-foot frame once the exit warp, the anim pack teardown and the camera
		//restore have all settled
		static UInt32 s_pushNpcID = 0;
		static NiVector3 s_pushOrigin = {};
		static float s_pushForce = 0;
		static float s_pushDamage = kDamage;
		static unsigned s_pushGeneration = 0;
		static float s_pushDelay = 0;
		static bool s_pushArmed = false;
		static unsigned s_watchGeneration = 0;
		static float s_watch = 0;
		static float s_watchNext = 0;
		static bool s_watchKnocked = false;
		static bool s_getUpPrompted = false;
		static RiderKnockdown::Watch s_knock;
		static UInt32 s_thrownVehID = 0;

		static void Reset()
		{
			++s_watchGeneration;
			++s_pushGeneration;
			s_pendingNpcID = 0;
			s_pendingTimer = 0;
			s_cooldown = 0;
			s_pushNpcID = 0;
			s_pushArmed = false;
			s_watch = 0;
			memset(s_recentNpc, 0, sizeof(s_recentNpc));
			memset(s_recentUntil, 0, sizeof(s_recentUntil));
		}

		//every knockdown off a ride gets the same get-up watch, whichever path pushed
		static void ArmGetUpWatch(PlayerCharacter* pc, UInt32 vehID)
		{
			++s_watchGeneration;
			s_thrownVehID = vehID;
			s_watch = kGetUpWatchSeconds;
			s_watchNext = 1.0f;
			s_watchKnocked = false;
			s_getUpPrompted = false;
		}

		static bool RecentlyShoved(UInt32 refID)
		{
			for (int i = 0; i < 8; i++)
				if (s_recentNpc[i] == refID && s_recentUntil[i] > s_clock) return true;
			return false;
		}

		static void NoteShove(UInt32 refID)
		{
			int slot = 0;
			for (int i = 0; i < 8; i++)
				if (s_recentUntil[i] <= s_recentUntil[slot]) slot = i;
			s_recentNpc[slot] = refID;
			s_recentUntil[slot] = s_clock + kNpcCooldown;
		}

		static NiVector3 SeatPoint(TESObjectREFR* veh)
		{
			NiVector3 seat = veh->position;
			seat.x += sinf(s_heading) * s_cfg.seatFwdOffset;
			seat.y += cosf(s_heading) * s_cfg.seatFwdOffset;
			return seat;
		}

		//ends the ride now, the push follows next frame from the origin (or from the
		//npc's live position when one is named)
		static void ThrowFrom(const NiVector3& origin, UInt32 npcID, float speed, float damage = kDamage)
		{
			++s_pushGeneration;
			if (s_cfg.bicycle && !s_cfg.motorcycle && !s_cfg.deckPropulsion) {
				s_pushArmed = false;
				s_pushNpcID = 0;
				BailoutSnapshot bailout = CaptureBailout(ResolveVehicleRef());
				bailout.bicycleFall = true;
				bailout.outcome.kind = VehicleBailout::kRagdoll;
				bailout.outcome.damage = damage;
				bailout.retainVehicleMotion = HkActive() && s_hkProxyID != 0;
				Log("shove: bicycle rider released from %08X through native fall handoff", npcID);
				ApplyMovingBailout(bailout);
				return;
			}
			s_thrownVehID = s_vehRefID;
			CrashMarker::Place(s_vehRefID);
			s_pushNpcID = npcID;
			s_pushOrigin = origin;
			s_pushForce = VehicleBailout::PushForce(speed / 70.0f);
			s_pushDamage = damage;
			s_pushDelay = 0.25f;
			s_pushArmed = true;
			StopDriving(true, false, false, false, nullptr);
		}

		static void AfterRide(float dt)
		{
			if (!std::isfinite(dt) || dt < 0) dt = 0;
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			int knocked = RiderKnockdown::Observe(s_knock, pc, dt);
			if (s_watch > 0 && pc) {
				if (pc->GetDead()) s_watch = 0;
				else if (knocked > 0) {
					s_watchKnocked = true;
					s_watch = kGetUpWatchSeconds;
				} else if (s_watchKnocked) {
					Log("shove: player up, knock state %d", knocked);
					s_watch = 0;
				} else s_watch -= dt;
				s_watchNext -= dt;
				if (s_watch > 0 && s_watchNext <= 0) {
					s_watchNext = 1.0f;
					TESForm* vf = s_thrownVehID ? LookupForm(s_thrownVehID) : nullptr;
					TESObjectREFR* thrown = vf && (vf->IsActor() || vf->typeID == kFormType_TESObjectREFR) ? (TESObjectREFR*)vf : nullptr;
					float hullDist = -1.0f;
					if (thrown) {
						float dx = thrown->position.x - pc->position.x;
						float dy = thrown->position.y - pc->position.y;
						float dz = thrown->position.z - pc->position.z;
						hullDist = sqrtf(dx * dx + dy * dy + dz * dz);
					}
					Log("shove: player knocked %d sitsleep %u dead %u z %.0f hull %.0f away",
						(int)(pc->baseProcess ? pc->baseProcess->GetKnockedState() : -1), pc->GetSitSleepState(),
						pc->GetDead() ? 1u : 0u, pc->position.z, hullDist);
				}
				if (knocked == 2 && s_watch > 0) {
					unsigned watchGeneration = s_watchGeneration;
					RiderKnockdown::EndStuckRagdoll(s_knock, pc, dt);
					if (watchGeneration != s_watchGeneration || PlayerCharacter::GetSingleton() != pc) return;
				}
				//the knockdown machine (MiddleHighProcess vtbl+0x41C, 0x920150) holds state 1
				//until gameHour minus the stamp at process+0x20 passes timeScale*0.00066, then
				//rolls 16% a frame until timeScale*0.0015 forces the get-up. activate backdates
				//the stamp past the forced threshold so the engine's own get-up starts next frame
				OSInputGlobals* input = OSInputGlobals::GetSingleton();
				GameTimeGlobals* time = GameTimeGlobals::Get();
				bool down = pc->baseProcess && !pc->GetDead() && pc->baseProcess->GetKnockedState() == 1;
				if (down && !s_getUpPrompted) {
					s_getUpPrompted = true;
					char binding[256] = {};
					ControlPushText(eCtrlID_Activate, binding);
					char prompt[320];
					sprintf_s(prompt, "Press %s to get up quicker.", *binding ? binding : "Activate");
					auto continuation = RideContinuation::Capture(pc);
					unsigned pushGeneration = s_pushGeneration, watchGeneration = s_watchGeneration;
					CornerMessage(prompt);
					if (pushGeneration != s_pushGeneration || watchGeneration != s_watchGeneration
						|| PlayerCharacter::GetSingleton() != pc || !RideContinuation::Current(continuation)) return;
					input = OSInputGlobals::GetSingleton();
					down = pc->baseProcess && !pc->GetDead() && pc->baseProcess->GetKnockedState() == 1;
				}
				if (input && down
					&& time && time->hour && time->timeScale
					&& RideControls::ControlState(eCtrlID_Activate, kKeyState_Pressed)) {
					float* stamp = (float*)((UInt8*)pc->baseProcess + 0x20);
					float hour = time->hour->data, scale = time->timeScale->data;
					Log("shove: activate get-up, hour %.4f stamp %.4f timescale %.1f", hour, *stamp, scale);
					*stamp = hour - scale * 0.002f;
				}
			}
			if (!s_pushArmed) return;
			if (s_playerSession.driving || s_playerSession.transition.phase) return;
			s_pushDelay -= dt;
			if (s_pushDelay > 0) return;
			if (!pc || pc->GetDead() || !pc->baseProcess) {
				s_pushArmed = false;
				return;
			}
			//the ride hides the player's body every frame and the exit reveals it over
			//five frames. a ragdoll built on a hidden skeleton never settles and the
			//knocked state never clears, so the push waits for the reveal to finish
			NiNode* body = pc->GetRefNiNode();
			bool hidden = body && (body->m_flags & 1);
			if (s_playerSession.uncullFrames || hidden) {
				s_pushDelay = 0.02f;
				if (hidden && !s_playerSession.uncullFrames) SetPlayerCulled(pc, false);
				return;
			}
			s_pushArmed = false;
			UInt32 npcID = s_pushNpcID;
			s_pushNpcID = 0;
			NiVector3 origin = s_pushOrigin;
			float force = pc->AdjustPushForce(s_pushForce);
			Log("shove: push from %08X base %.1f force %.1f knocked %u body %p hidden %u",
				npcID, s_pushForce, force, pc->GetHasKnockedState() ? 1u : 0u, body,
				hidden ? 1u : 0u);
			float damage = s_pushDamage;
			unsigned generation = s_pushGeneration;
			pc->baseProcess->PushActorAway(pc, origin.x, origin.y, origin.z, force);
			if (generation != s_pushGeneration) return;
			pc = PlayerCharacter::GetSingleton();
			if (damage > 0 && pc && !pc->GetDead()) pc->DamageHealthAndFatigue(damage, 0, nullptr);
			if (generation != s_pushGeneration) return;
			++s_watchGeneration;
			s_watch = kGetUpWatchSeconds;
			s_watchNext = 1.0f;
			s_watchKnocked = false;
			s_getUpPrompted = false;
		}

		static void Update(TESObjectREFR* veh, float dt)
		{
			if (!std::isfinite(dt) || dt < 0) dt = 0;
			s_clock += dt;
			if (s_cooldown > 0) s_cooldown -= dt;
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			if (!veh || !pc || !s_playerSession.driving || !RobbableProfile(s_cfg)
				|| !HasExposedRider(s_cfg)
				|| s_mountPhase) {
				s_pendingNpcID = 0;
				return;
			}
			NiVector3 seat = SeatPoint(veh);
			if (s_pendingNpcID) {
				s_pendingTimer -= dt;
				TESForm* form = LookupForm(s_pendingNpcID);
				Actor* npc = form && form->IsActor() ? (Actor*)form : nullptr;
				float dx = npc ? npc->position.x - seat.x : 0,
					  dy = npc ? npc->position.y - seat.y : 0;
				if (!npc || npc->GetDead() || dx * dx + dy * dy > kRange * kRange
					|| fabsf(s_cur->planarMotion.speed) > kMaxSpeed * 1.5f) {
					Log("shove: %08X lost the rider", s_pendingNpcID);
					s_pendingNpcID = 0;
					return;
				}
				if (s_pendingTimer > 0) return;
				s_pendingNpcID = 0;
				s_cooldown = kCooldown;
				Log("shove: %08X throws the player off %08X at speed %.0f", npc->refID,
					veh->refID, s_cur->planarMotion.speed);
				ThrowFrom(npc->position, npc->refID, fabsf(s_cur->planarMotion.speed));
				return;
			}
			if (s_cooldown > 0 || fabsf(s_cur->planarMotion.speed) > kMaxSpeed) return;
			Actor* npc = HostileNear(pc, seat, kRange, false);
			if (!npc || RecentlyShoved(npc->refID)) return;
			TESForm* idle = LookupForm(kPushIdle);
			AnimData* animData = npc->baseProcess->GetAnimData();
			if (!idle || idle->typeID != kFormType_TESIdleForm || !IdleQueue::Available(animData, npc)) return;
			auto token = RideContinuation::Capture(npc, animData);
			auto* root = animData->nSceneRoot;
			auto* manager = animData->controllerMngr;
			float yaw = atan2f(pc->position.x - npc->position.x,
				pc->position.y - npc->position.y);
			SetAngleZ(npc, 0, 0, yaw);
			if (!RideContinuation::Current(token) || !IdleQueue::Available(animData, npc)
				|| animData->nSceneRoot != root || animData->controllerMngr != manager || s_pendingNpcID) return;
			NoteShove(npc->refID);
			s_pendingNpcID = npc->refID;
			s_pendingTimer = kContactDelay;
			s_logs++;
			if (s_logs <= 40 || (s_logs % 50) == 0) {
				float dx = npc->position.x - seat.x, dy = npc->position.y - seat.y;
				Log("shove: %08X pushes at the rider, seat %.0f away, speed %.0f", npc->refID,
					sqrtf(dx * dx + dy * dy), s_cur->planarMotion.speed);
			}
			animData->PlayIdle((TESIdleForm*)idle);
		}
	}

	//a ridden hull that gives out under fire: a hopper pops and dumps the rider, a
	//detonating profile blows with a one in four roll per hit and always at zero,
	//anything else waits for the dismount as before
	namespace RiddenHull {
		static UInt32 s_refID = 0;
		static float s_lastHealth = 0;
		static bool s_spent = false;

		static void Reset()
		{
			s_refID = 0;
			s_spent = false;
		}

		static void Update(TESObjectREFR* veh, float dt)
		{
			(void)dt;
			UInt32 refID = veh && s_playerSession.driving ? veh->refID : 0;
			if (!refID || !OneBody::IsHull(refID)) {
				s_refID = 0;
				return;
			}
			float health = OneBody::Health(refID);
			if (s_refID != refID) {
				s_refID = refID;
				s_lastHealth = health;
				s_spent = false;
				return;
			}
			bool dropped = health < s_lastHealth - 0.5f;
			s_lastHealth = health;
			if (s_mountPhase || s_spent) return;
			if (s_cfg.detonatesOnShot) {
				if (health <= 0 || (dropped && (rand() & 3) == 0)) {
					s_spent = true;
					Log("ridden: %08X detonates under the rider, hp %.0f", refID, health);
					QueueVehicleDetonation(refID);
				}
				return;
			}
			if (health > 0) return;
			s_spent = true;
			if (s_cfg.hopper) {
				Log("ridden: hopper %08X popped at speed %.0f", refID, s_cur->planarMotion.speed);
				PlayVehicleSound(s_cfg.sndTyrePop);
				SpawnSmokeEffect(veh);
				ShoveOffBike::ThrowFrom(veh->position, 0, fabsf(s_cur->planarMotion.speed));
				return;
			}
			Log("ridden: %08X hull spent under the rider at speed %.0f", refID, s_cur->planarMotion.speed);
		}
	}

	//a hostile on foot next to the ride the player just left takes it and gives chase,
	//the chase session brings drive-by fire with it. traffic's in-combat rule does not
	//apply to a script-sourced ride so the thief stays on
	namespace RideTheft {
		constexpr float kReach = 200.0f;
		constexpr float kWindow = 20.0f;
		constexpr float kArmDelay = 1.5f;
		constexpr float kCooldown = 5.0f;
		static UInt32 s_vacatedRefID = 0;
		static unsigned s_generation = 0;
		static float s_vacatedAge = 0;
		static float s_cooldown = 0;

		static void Reset()
		{
			++s_generation;
			s_vacatedRefID = 0;
			s_vacatedAge = 0;
			s_cooldown = 0;
		}

		static void NoteDriving(UInt32 vehRefID)
		{
			++s_generation;
			s_vacatedRefID = vehRefID;
			s_vacatedAge = 0;
		}

		static void Update(float dt)
		{
			if (!std::isfinite(dt) || dt < 0) dt = 0;
			if (s_cooldown > 0) s_cooldown -= dt;
			if (!s_vacatedRefID) return;
			s_vacatedAge += dt;
			if (s_vacatedAge > kWindow) {
				s_vacatedRefID = 0;
				return;
			}
			if (s_vacatedAge < kArmDelay || s_cooldown > 0 || s_playerSession.driving
				|| s_playerSession.transition.phase)
				return;
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			//the thief steps on once the player is down and settled, never mid-shove
			if (pc && pc->GetHasKnockedState()) return;
			TESForm* form = LookupForm(s_vacatedRefID);
			TESObjectREFR* veh = form && form->typeID == kFormType_TESObjectREFR
				? (TESObjectREFR*)form
				: nullptr;
			if (!pc || !veh || !veh->parentCell || veh->GetDisabled()
				|| AnySessionDriving(veh->refID)) {
				s_vacatedRefID = 0;
				return;
			}
			Config* profile = ProfileForVehicle(veh);
			if (!profile || !RobbableProfile(*profile) || !HasExposedRider(*profile)
				|| !profile->bodyIdleLow) return;
			Actor* npc = HostileNear(pc, veh->position, kReach, true);
			if (!npc || ShoveOffBike::RecentlyShoved(npc->refID)) return;
			s_cooldown = kCooldown;
			if (const char* refusal = RideRefusal(veh)) {
				Log("theft: %08X cannot take %08X, %s", npc->refID, veh->refID, refusal);
				return;
			}
			UInt32 npcID = npc->refID, vehicleID = veh->refID;
			unsigned generation = s_generation;
			const char* error = nullptr;
			bool started = StartChaseRide(veh, npc, pc->refID, &error);
			//starting a ride changes its generation; only this theft candidate must survive.
			if (generation != s_generation || s_vacatedRefID != vehicleID
				|| LookupForm(npcID) != npc || LookupForm(vehicleID) != veh) return;
			if (started) {
				Log("theft: %08X takes %08X and gives chase", npcID, vehicleID);
				CornerMessage("Someone's taken your ride.");
				if (generation != s_generation || s_vacatedRefID != vehicleID) return;
				s_vacatedRefID = 0;
			} else Log("theft: %08X refused on %08X, %s", npcID, vehicleID,
				error ? error : "unknown");
		}
	}

	//a riding npc keeps its capsule parked in the sky; facing-target queries use the
	//saddle instead. queries also run during prediction, before the animation hits
	namespace RiderMeleeAccess {
		bool IsMainThread() { return GetCurrentThreadId() == s_mainThreadId; }
		bool PlayerDriving() { return s_playerSession.driving; }
		bool ReadOccupant(UInt32 index, Occupant& out)
		{
			const auto& bank = s_aiSessions[index];
			if (!bank.driving || !bank.aiNpc.RefID()) return false;
			out = {bank.vehRefID, bank.aiNpc.RefID()};
			return true;
		}
		Seat ReadSeat(UInt32 index)
		{
			const auto& bank = s_aiSessions[index];
			return {bank.heading, bank.cfg.seatFwdOffset, bank.cfg.seatZOffset};
		}
	}

	//the restrained and ghost extras must never bake into a save, release around it
	//and the next ai frame re-applies

	static void ResetRideFields(VehicleSessionState* bank)
	{
		bank->rideSource = kRide_Hotkey;
		bank->navigation.mode = kNav_Route;
		bank->navigation.destinationID = 0;
		bank->navigation.cruise = 0;
		bank->navigation.ordered = 1.0f;
		bank->navigation.orderedLift = 0;
		bank->navigation.aggression = 1.0f;
		bank->lent = false;
		bank->rideDriverParamID = 0;
		bank->navigation.routeFile[0] = 0;
		bank->rideEndReason = kEnd_Stopped;
		bank->aiDismountStage = 0;
		bank->aiDismountTimer = 0;
		bank->aiStop = RideStop::Plan();
		bank->intent.enabled = false;
		bank->intent.timer = 0;
		bank->intent.mode = 0;
		bank->intent.targetID = 0;
		bank->navigation.destinationValid = false;
		bank->navigation.arriveRadius = 0;
		bank->navigation.holdAtDestination = false;
		bank->navigation.leaderID = 0;
		bank->navigation.groupSlot = 0;
		bank->navigation.groupSide = 0;
		bank->navigation.groupBack = 0;
		bank->navigation.formation = FormationFollow::State();
		bank->navigation.following = false;
		bank->navigation.leaderMotion = {};
		bank->companionCatchup = CompanionMountCatchup::State();
	}

	//under the closing bank's scope, before AiNpcEnd clears the driver
	static void QueueRideEnd()
	{
		UInt8 reason = s_cur->rideEndReason;
		if (reason == kEnd_Stopped) {
			TESForm* f = s_vehRefID ? LookupForm(s_vehRefID) : nullptr;
			TESObjectREFR* veh = f && (f->IsActor() || f->typeID == kFormType_TESObjectREFR)
				? (TESObjectREFR*)f
				: nullptr;
			if (!AiVehicleAlive(veh)) reason = kEnd_Wrecked;
		}
		UInt32 driverID = s_aiNpc.RefID() ? s_aiNpc.RefID()
			: s_chaseDriverSpawnedID      ? s_chaseDriverSpawnedID
										  : s_cur->rideDriverParamID;
		RideEvents::QueueEnd(s_vehRefID, driverID, reason);
		RiderJourneys::Ended(s_vehRefID, driverID, reason);
	}

	static void AiSessionClosed()
	{
		const UInt32 horseID = s_vehRefID, riderID = s_aiNpc.RefID();
		const bool forced = HorseTakeover::Releasing(horseID, riderID);
		auto continuation = forced ? RideContinuation::Capture(s_aiNpc.Resolve()) : RideContinuation::Token{};
		QueueRideEnd();
		if (forced && !RideContinuation::Current(continuation)) return;
		if (IsAiBank(s_cur))
			ReleaseAiCombatSurrogate((UInt32)(s_cur - s_aiSessions), s_aiNpc.Resolve());
		if (forced && !RideContinuation::Current(continuation)) return;
		auto seats = RideContinuation::Capture();
		SeatOccupancy::ReleaseVehicle(s_vehRefID, true, "ride ended");
		if (!RideContinuation::Current(seats)) return;
		AiNpcEnd(true);
		if (forced) {
			if (!RideContinuation::Current(continuation) || !HorseTakeover::WasReleased(horseID, riderID)) return;
			s_chaseDriverSpawnedID = 0;
		} else ChaseDriverCleanup();
		s_cur->audio.bankGain = 1.0f;
		s_aiDriving = false;
		s_cur->navigation.route = AiSteering::State();
		s_cur->navigation.pursuit = AiSteering::PursuitState();
		s_cur->navigation.formation = FormationFollow::State();
		s_cur->navigation.chaseTargetID = 0;
		ResetRideFields(s_cur);
		Log("ai: session closed");
	}

	//the current bank's route point a ride joins at
	static size_t NearestRoutePoint(const TESObjectREFR* veh, float& best)
	{
		size_t nearest = 0;
		best = 1e9f;
		for (size_t i = 0; i + 1 < s_cur->navigation.route.route.size(); i++) {
			float d = AiSteering::Dist2D(s_cur->navigation.route.route[i], veh->position.x, veh->position.y);
			if (d < best) {
				best = d;
				nearest = i;
			}
		}
		return nearest;
	}

	//runs under a freshly acquired bank scope with the ride fields already applied
	static bool StartRideOnBank(TESObjectREFR* veh, const char** outError)
	{
		if (!veh || WildHorses::Untamed(veh->refID) || APCRearRamp::BlocksMovement(veh->refID)) {
			if (outError) *outError = "This ride cannot take a driver now.";
			return false;
		}
		if (s_driving) StopDriving(false); //safety, an acquired bank is idle
		s_cur->navigation.formation = FormationFollow::State();
		if (s_cur->navigation.mode == kNav_Route) {
			if (!LoadAiRoute(s_cur->navigation.routeFile)) {
				if (outError) *outError = "No recorded route to drive.";
				return false;
			}
		} else {
			s_cur->navigation.route = AiSteering::State();
			s_cur->navigation.wander = WanderSteer::State();
			s_cur->navigation.wander.rng = veh->refID * 2654435761u + 1;
		}
		//the ref position is the truth, a stale post-load visual can float the car at
		//the wrong height and the ride start snapping it to reality reads as sinking,
		//clear the node offsets so calibration measures the real pose
		if (UInt8* root = GetVehicleNode(veh)) RestoreNodeRest(root);
		float best = 1e9f;
		size_t nearest = NearestRoutePoint(veh, best);
		//a ride can start seconds after a load, before the movement pass has restored
		//the saved parked pose, and an unposed car sits below the datum and sinks
		Actor* actor = veh->IsActor() ? (Actor*)veh : nullptr;
		const Config* rideProfile = ProfileForVehicle(veh);
		if (rideProfile && rideProfile->livingMount) actor = nullptr;
		const ParkedPose* pose = actor ? FindParkedPose(actor) : nullptr;
		if (pose) {
			if (ApplyParkedPose(actor, *pose))
				Log("ai: applied saved parked pose before ride");
		} else if (actor) {
			//a save made mid-ride stores the driven ref z, which sits below the road
			//without the proxy lift, snap the unposed car onto the ground first
			UInt32 fi = VehicleFilterInfo(veh, 37);
			float gz = 0;
			if (ProbeGround(veh->position.x, veh->position.y, veh->position.z + 150.0f,
					fi, &gz, nullptr, nullptr, veh, nullptr)
				&& gz > veh->position.z - 400.0f && gz < veh->position.z + 200.0f) {
				NiVector3 p = veh->position;
				float oldZ = p.z;
				p.z = gz + 12.0f;
				TeleportActor(actor, p);
				PrepareFreshParkedPose(actor);
				Log("ai: unposed car ground-snapped %.1f -> %.1f", oldZ, p.z);
			}
		}
		s_cur->navigation.route.cursor = nearest;
		RouteMarks::Join(s_cur->navigation.route);
		if (s_cur->navigation.mode == kNav_Route)
			Log("ai: starting at route point %u (%.0f away)", (UInt32)nearest, best);
		s_cur->navigation.route.phase = AiSteering::kDriving;
		s_aiEndReason = nullptr;
		s_aiHandoverMountID = 0;
		s_cur->aiHandoverRob = false;
		s_cur->livingMountLifeStateLent = false;
		s_cur->navigation.telemetry = 0;
		s_cur->rideEndReason = kEnd_Stopped;
		s_aiDriving = true;
		//a wander ride with a driver belongs to the driver's own packages from here,
		//scripted routes and destinations keep what they were given
		s_cur->intent.enabled = (s_cur->navigation.mode == kNav_Wander && s_cur->rideSource != kRide_Hotkey)
			|| s_cur->rideSource == kRide_Journey;
		s_cur->intent.mode = 0;
		s_cur->intent.targetID = 0;
		s_cur->intent.timer = s_cur->rideSource == kRide_Companion ? 0 : 3.0f;
		s_cur->navigation.destinationValid = false;
		s_cur->navigation.holdAtDestination = false;
		StartDriving(veh);
		if (!s_driving) {
			s_aiDriving = false;
			if (outError) *outError = "The driver could not mount.";
			Log("ai: ride on %08X refused, the mount did not start", veh->refID);
			return false;
		}
		AiNpcBegin(veh);
		if (s_cur->rideSource == kRide_Hotkey) PlayerMessage("The car pulls away.");
		Log("ai: ride started on %08X mode %u source %u", veh->refID,
			s_cur->navigation.mode, s_cur->rideSource);
		return true;
	}

	static void ApplyRequestToBank(VehicleSessionState* bank, const RideRequests::Request& req)
	{
		bank->navigation.mode = req.navMode;
		bank->rideSource = req.source;
		bank->navigation.destinationID = req.destRefID;
		bank->navigation.following = req.source == kRide_Traveller && req.groupLeaderVehID;
		bank->navigation.cruise = req.cruise;
		bank->navigation.aggression = req.aggression;
		bank->rideDriverParamID = req.driverID;
		bank->chaseSpawnedDriverID = req.spawnedDriverID;
		bank->lent = req.lent;
		memcpy(bank->navigation.routeFile, req.routeFile, sizeof bank->navigation.routeFile);
		bank->rideEndReason = kEnd_Stopped;
		bank->navigation.leaderID = req.groupLeaderVehID;
		bank->navigation.groupSlot = req.groupSlot;
		bank->navigation.groupSide = req.groupSide;
		bank->navigation.groupBack = req.groupBack;
		bank->navigation.huntTargetID = req.huntTargetID;
		bank->navigation.leashOverride = req.leash;
	}

	static void StartChase(TESObjectREFR* veh);

	namespace RideRequestsAccess {
		Claim ClaimForVehicle(UInt32 vehicle)
		{
			if (s_playerSession.driving && s_playerSession.vehRefID == vehicle) return Claim::Player;
			return AnySessionDriving(vehicle) ? Claim::Other : Claim::Free;
		}

		bool Begin(TESObjectREFR* veh, const RideRequests::Request& req, const char** outError)
		{
			if (!RiderJourneys::MayBoard(req.vehID, req.driverID, req.source)) return false;
			VehicleSessionState* bank = AiBankAcquire();
			if (!bank) {
				if (outError) *outError = "Every driver is already out.";
				return false;
			}
			ApplyRequestToBank(bank, req);
			BankScope scope(bank);
			if (req.targetID) {
				s_cur->navigation.chaseTargetID = req.targetID;
				StartChase(veh);
				return true;
			}
			if (!StartRideOnBank(veh, outError)) {
				ResetRideFields(bank);
				return false;
			}
			if (req.marksPassed != RideRequests::Request::kMarksUnknown)
				RouteMarks::Resume(s_cur->navigation.route, req.marksPassed, req.standing);
			return true;
		}

		Redirect RedirectLive(const RideRequests::Request& req, const char** outError)
		{
			VehicleSessionState* bank = SessionForVehicle(req.vehID);
			TESForm* form = LookupForm(req.vehID);
			TESObjectREFR* veh = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
			if (!veh || !bank || !IsAiBank(bank) || !bank->driving || !bank->aiDriving) return Redirect::NotLive;
			if (bank->rideSource != kRide_Script || req.source != kRide_Script || req.targetID || bank->aiDismountStage
				|| (req.driverID && req.driverID != bank->aiNpc.RefID())) return Redirect::NotLive;
			BankScope scope(bank);
			if (req.navMode == kNav_Route) {
				AiSteering::State kept = s_cur->navigation.route;
				if (!LoadAiRoute(req.routeFile)) {
					s_cur->navigation.route = kept;
					if (outError) *outError = "No recorded route to drive.";
					return Redirect::Refused;
				}
				float best = 1e9f;
				s_cur->navigation.route.cursor = NearestRoutePoint(veh, best);
				s_cur->navigation.route.phase = AiSteering::kDriving;
				RouteMarks::Join(s_cur->navigation.route);
				Log("ai: %08X redirected onto route %s at point %u (%.0f away)", req.vehID, req.routeFile,
					(UInt32)s_cur->navigation.route.cursor, best);
			} else {
				s_cur->navigation.route = AiSteering::State();
				s_cur->navigation.wander = WanderSteer::State();
				s_cur->navigation.wander.rng = req.vehID * 2654435761u + 1;
				Log("ai: %08X redirected, mode %u destination %08X", req.vehID, req.navMode, req.destRefID);
			}
			s_cur->navigation.mode = req.navMode;
			s_cur->navigation.destinationID = req.destRefID;
			s_cur->navigation.destinationValid = false;
			s_cur->navigation.holdAtDestination = false;
			if (req.cruise > 0) s_cur->navigation.cruise = req.cruise;
			memcpy(s_cur->navigation.routeFile, req.routeFile, sizeof s_cur->navigation.routeFile);
			s_aiEndReason = nullptr;
			s_cur->rideEndReason = kEnd_Stopped;
			return Redirect::Done;
		}

		bool ReadResumableRide(unsigned index, RideRequests::SavedRide& out)
		{
			if (index >= kMaxAiSessions) return false;
			const VehicleSessionState& b = s_aiSessions[index];
			if (!b.driving || (b.rideSource != kRide_Script && b.rideSource != kRide_Hotkey)) return false;
			out.source = b.rideSource;
			out.spawnedDriver = b.chaseSpawnedDriverID != 0 && b.chaseSpawnedDriverID == b.aiNpc.RefID();
			out.vehID = b.vehRefID;
			out.driverID = b.aiNpc.RefID() ? b.aiNpc.RefID() : b.rideDriverParamID;
			out.targetID = b.navigation.chaseTargetID;
			out.navMode = b.navigation.mode;
			out.destRefID = b.navigation.destinationID;
			out.cruise = b.navigation.cruise;
			out.aggression = b.navigation.aggression;
			memcpy(out.routeFile, b.navigation.routeFile, sizeof out.routeFile);
			out.playerSeat = PlayerSeat::Vehicle() == b.vehRefID ? (UInt8)PlayerSeat::Seat() : 0;
			out.lent = b.lent;
			out.aim = PilotAim::Recorded(b.vehRefID, out.navMode, out.destRefID, out.cruise);
			if (out.playerSeat) PlayerSeat::Orders(out.paceStep, out.liftStep);
			const auto& marks = b.navigation.route.marks;
			out.marksPassed = marks.next < RideRequests::Request::kMarksUnknown ? (UInt16)marks.next : RideRequests::Request::kMarksUnknown;
			out.standing = marks.standing;
			return true;
		}
	}

	//called under the ai bank scope. no route, the target is the player session's vehicle
	//called under the acquired bank scope with aiChaseTargetID already set by the caller
	static void StartChase(TESObjectREFR* veh)
	{
		if (!veh || APCRearRamp::BlocksMovement(veh->refID)) return;
		if (s_driving) StopDriving(false); //safety, an acquired bank is idle
		if (UInt8* root = GetVehicleNode(veh)) RestoreNodeRest(root);
		UInt32 target = s_cur->navigation.chaseTargetID;
		s_cur->navigation.route = AiSteering::State();
		s_cur->navigation.pursuit = AiSteering::PursuitState();
		s_cur->navigation.formation = FormationFollow::State();
		s_cur->navigation.pursuit.phase = AiSteering::kDriving;
		s_cur->navigation.chaseTargetID = target;
		s_aiEndReason = nullptr;
		s_aiHandoverMountID = 0;
		s_cur->aiHandoverRob = false;
		s_cur->livingMountLifeStateLent = false;
		s_cur->navigation.telemetry = 0;
		s_cur->rideEndReason = kEnd_Stopped;
		s_aiDriving = true;
		StartDriving(veh);
		ChaseDriverBegin(veh);
		if (s_cur->rideSource == kRide_Hotkey)
			PlayerMessage("Something is coming up fast behind you.");
		Log("chase: started, %08X hunting %08X", veh->refID, s_cur->navigation.chaseTargetID);
	}

	static UInt32 SeatDriver(TESObjectREFR* vehicle, Actor* driver, TESForm* driverBase, UInt8 navMode, bool lent, const char** outError)
	{
		if (!vehicle || !vehicle->parentCell) {
			if (outError) *outError = "No vehicle.";
			return 0;
		}
		if (!driver && !driverBase) {
			UInt32 pick = Traffic::RandomDriverBase();
			driverBase = pick ? LookupForm(pick) : nullptr;
			if (!driverBase) {
				if (outError) *outError = lent ? "No one is here to take the controls." : "No driver pool, name a base.";
				return 0;
			}
		}
		if (!driver && driverBase->typeID != kFormType_TESNPC
			&& driverBase->typeID != kFormType_TESCreature) {
			if (outError) *outError = "The driver base is not an npc.";
			return 0;
		}
		if (const char* refusal = RideRefusal(vehicle)) {
			if (outError) *outError = refusal;
			return 0;
		}
		//a driver spawns inside the hull, a parked two wheeler stands up while its stance is still clear
		if (!MotorcycleParking::Mount(vehicle, 0)) {
			if (outError) *outError = "Something is in the way of the ride standing up.";
			return 0;
		}
		TESObjectREFR* spawned = driver ? nullptr : ((TESObjectREFR * (__cdecl*)(TESObjectREFR*, TESForm*, UInt32, UInt32, UInt32, float)) kAddr_PlaceAtMe)(vehicle, driverBase, 1, 0, 0, 0);
		if (!driver && (!spawned || !spawned->IsActor())) {
			if (spawned) SafeDeleteSpawnedRef(spawned);
			if (outError) *outError = "The driver did not spawn.";
			return 0;
		}
		if (spawned) {
			RiderOutfit::Dress(spawned);
			driver = (Actor*)spawned;
		}
		UInt32 driverID = driver->refID, vehicleID = vehicle->refID;
		NiVector3 stood = driver->position;
		RideBoarding::PlaceDriver(driver, vehicle);
		RideRequest request;
		request.vehicle = vehicle;
		request.driver = driver;
		request.navMode = navMode;
		request.source = kRide_Script;
		request.lent = lent;
		//a pilot spawned for the player goes when its ride ends, a console driver stays in the world
		request.driverSpawned = lent && spawned;
		if (!StartRide(request, outError)) {
			//a driver the ride refused goes back where it stood
			if (spawned) SafeDeleteSpawnedRef(spawned);
			else TeleportActor(driver, stood);
			return 0;
		}
		Log("api: driver %08X %s %08X%s", driverID, spawned ? "spawned for" : "given", vehicleID, lent ? ", the player's own" : "");
		return driverID;
	}

	UInt32 AddDriver(TESObjectREFR* vehicle, TESForm* driverBase, const char** outError)
	{
		return SeatDriver(vehicle, nullptr, driverBase, kNav_Wander, false, outError);
	}

	UInt32 AppointDriver(TESObjectREFR* vehicle, Actor* driver, const char** outError)
	{
		return SeatDriver(vehicle, driver, nullptr, kNav_Hold, true, outError);
	}

	bool HorseTakeoverAccess::Release(unsigned slot, uint32_t horse, uint32_t rider)
	{
		if (slot >= kMaxAiSessions || !HorseTakeover::Releasing(horse, rider)) return false;
		auto& bank = s_aiSessions[slot];
		if (!bank.driving || bank.vehRefID != horse || bank.aiNpc.RefID() != rider) return false;
		BankScope scope(&bank);
		unsigned generation = s_cycleAPGeneration + 1;
		bank.rideEndReason = kEnd_Robbed;
		StopDriving(false, false, false);
		return s_cycleAPGeneration == generation && !bank.driving && !bank.aiDriving
			&& !bank.vehRefID && HorseTakeover::WasReleased(horse, rider);
	}

	bool StopRideByVehicle(UInt32 vehRefID, bool retainMotion)
	{
		if (RideRequests::Cancel(vehRefID)) return true;
		VehicleSessionState* bank = SessionForVehicle(vehRefID);
		if (!bank || !IsAiBank(bank) || !bank->driving) return false;
		BankScope scope(bank);
		s_cur->rideEndReason = kEnd_Stopped;
		StopDriving(false, false, false, retainMotion);
		return true;
	}

	bool RequestRideDismount(UInt32 vehRefID, RideStop::Reason reason)
	{
		if (RideRequests::Cancel(vehRefID)) return true;
		VehicleSessionState* bank = SessionForVehicle(vehRefID);
		if (!bank || !IsAiBank(bank) || !bank->driving) return false;
		if (!AiRideCanStepOff(bank, true)) return StopRideByVehicle(vehRefID, false);
		if (bank->aiDismountStage) return true;
		BankScope scope(bank);
		return RideStopRuntime::Begin(reason) || StopRideByVehicle(vehRefID, false);
	}

	UInt32 RideStateForVehicle(UInt32 vehRefID)
	{
		if (RideRequests::Contains(vehRefID)) return kState_Pending;
		VehicleSessionState* bank = SessionForVehicle(vehRefID);
		if (!bank || !IsAiBank(bank) || !bank->driving) return kState_None;
		if (bank->navigation.chaseTargetID) return kState_Chasing;
		if (bank->navigation.mode == kNav_Wander) return kState_Wander;
		if (bank->navigation.mode == kNav_Destination || bank->navigation.mode == kNav_Hold)
			return kState_Destination;
		return kState_Route;
	}

	UInt32 RideVehicleForDriver(UInt32 driverRefID)
	{
		if (!driverRefID) return 0;
		for (UInt32 i = 0; i < kMaxAiSessions; i++)
			if (s_aiSessions[i].driving && s_aiSessions[i].aiNpc.RefID() == driverRefID)
				return s_aiSessions[i].vehRefID;
		return 0;
	}

	UInt32 AiSessionsInUse()
	{
		UInt32 used = RideRequests::PendingCount();
		for (UInt32 i = 0; i < kMaxAiSessions; i++)
			if (s_aiSessions[i].driving) used++;
		return used;
	}

	bool RideVehicleRidden(UInt32 vehRefID)
	{
		if (!vehRefID) return false;
		if (GetPlayerVehicle() == vehRefID) return true;
		for (UInt32 i = 0; i < kMaxAiSessions; i++)
			if (s_aiSessions[i].driving && s_aiSessions[i].vehRefID == vehRefID)
				return true;
		return false;
	}

	bool RideIsExposed(UInt32 vehRefID)
	{
		TESForm* form = vehRefID ? LookupForm(vehRefID) : nullptr;
		TESObjectREFR* veh = form && (form->IsActor() || form->typeID == kFormType_TESObjectREFR) ? (TESObjectREFR*)form : nullptr;
		Config* profile = veh ? ProfileForVehicle(veh) : nullptr;
		return profile && HasExposedRider(*profile);
	}

	UInt32 RideDriverForVehicle(UInt32 vehRefID)
	{
		VehicleSessionState* bank = SessionForVehicle(vehRefID);
		if (!bank || !IsAiBank(bank)) return 0;
		return bank->aiNpc.RefID()       ? bank->aiNpc.RefID()
			: bank->chaseSpawnedDriverID ? bank->chaseSpawnedDriverID
										 : bank->rideDriverParamID;
	}

	UInt32 RideTargetForVehicle(UInt32 vehRefID)
	{
		VehicleSessionState* bank = SessionForVehicle(vehRefID);
		return bank && IsAiBank(bank) ? bank->navigation.chaseTargetID : 0;
	}

	bool SetRideCruise(UInt32 vehRefID, float cruise)
	{
		VehicleSessionState* bank = SessionForVehicle(vehRefID);
		if (!bank || !IsAiBank(bank) || !bank->driving) return false;
		bank->navigation.cruise = cruise;
		return true;
	}

	bool ContinueRide(UInt32 vehRefID)
	{
		VehicleSessionState* bank = SessionForVehicle(vehRefID);
		if (!bank || !IsAiBank(bank) || !bank->driving || !bank->aiDriving || bank->navigation.mode != kNav_Route) return false;
		if (!RouteMarks::SendOn(bank->navigation.route)) return false;
		Log("ai: %08X sent on from its route stop", vehRefID);
		return true;
	}

	bool SetRideAggression(UInt32 vehRefID, float aggression)
	{
		VehicleSessionState* bank = SessionForVehicle(vehRefID);
		if (!bank || !IsAiBank(bank) || !bank->driving) return false;
		bank->navigation.aggression = aggression;
		return true;
	}

	bool SetRideHuntTarget(UInt32 vehRefID, UInt32 targetRefID)
	{
		VehicleSessionState* bank = SessionForVehicle(vehRefID);
		if (!bank || !IsAiBank(bank) || !bank->driving) return false;
		bool changed = bank->navigation.chaseTargetID != targetRefID;
		bank->navigation.huntTargetID = targetRefID;
		bank->navigation.chaseTargetID = targetRefID;
		if (targetRefID
			&& (changed
				|| (bank->navigation.pursuit.phase != AiSteering::kDriving
					&& bank->navigation.pursuit.phase != AiSteering::kReversing))) {
			bank->navigation.pursuit = AiSteering::PursuitState();
			bank->navigation.pursuit.phase = AiSteering::kDriving;
			bank->navigation.sight = HuntRouting::Sight();
		}
		return true;
	}

	bool AiSessionMotion(UInt32 vehRefID, float& vx, float& vy, float& heading, UInt8& source)
	{
		VehicleSessionState* bank = SessionForVehicle(vehRefID);
		if (!bank || !IsAiBank(bank) || !bank->driving) return false;
		vx = bank->planarMotion.fvWX;
		vy = bank->planarMotion.fvWY;
		heading = bank->heading;
		source = bank->rideSource;
		return true;
	}

	void FrightenHorseByRef(UInt32 horseRefID, const NiVector3& origin, float strength, const char* why)
	{
		VehicleSessionState* bank = SessionForVehicle(horseRefID);
		if (!bank || !bank->driving || !bank->cfg.livingMount) return;
		Actor* horse = ResolveWhistleHorse(horseRefID);
		if (!horse || !horse->parentCell) return;
		BankScope scope(bank);
		FrightenLivingMount(horse, &origin, strength, why);
	}

	bool BuckAiHorseRider(UInt32 horseRefID, UInt32 instigatorID, float pushForce)
	{
		VehicleSessionState* bank = SessionForVehicle(horseRefID);
		if (!bank || !IsAiBank(bank) || !bank->driving || !bank->cfg.livingMount
			|| bank->rideSource == kRide_Companion || bank->rideSource == kRide_Race)
			return false;
		UInt32 riderID = bank->aiNpc.RefID();
		if (!riderID) return false;
		UInt32 world = SpawnedActorWorld();
		Actor* horse = ResolveWhistleHorse(horseRefID);
		TESForm* rf = LookupForm(riderID);
		Actor* rider = rf && rf->IsActor() ? (Actor*)rf : nullptr;
		if (!horse || !rider || rider->GetDead() || !rider->baseProcess || !rider->parentCell)
			return false;
		NiVector3 origin = horse->position;
		BicycleFall::Pose pose;
		bool posed = BicycleFall::CapturePose(rider, rider->GetRefNiNode(), pose);
		if (instigatorID) {
			RobbedRider::Answer(riderID, instigatorID);
			if (SpawnedActorWorld() != world) return false;
			bank = SessionForVehicle(horseRefID);
			if (!bank || !IsAiBank(bank) || !bank->driving || bank->aiNpc.RefID() != riderID)
				return false;
		}
		if (!StopRideByVehicle(horseRefID, false)) return false;
		if (SpawnedActorWorld() != world) return false;
		rf = LookupForm(riderID);
		rider = rf && rf->IsActor() ? (Actor*)rf : nullptr;
		if (!rider || rider->GetDead() || !rider->baseProcess || !rider->GetRefNiNode())
			return true;
		if (posed) BicycleFall::Restore(rider, pose);
		Actor* liveHorse = ResolveWhistleHorse(horseRefID);
		NiVector3 from = liveHorse ? liveHorse->position : origin;
		rider->baseProcess->PushActorAway(rider, from.x, from.y, from.z,
			rider->AdjustPushForce(pushForce));
		if (SpawnedActorWorld() != world) return true;
		RiderBrain::NoteUnseated(riderID, horseRefID);
		Log("mischief buck: %08X bucked off %08X", riderID, horseRefID);
		return true;
	}

	bool CowboyLassoDismounting()
	{
		auto phase = s_playerSession.transition.phase;
		return s_playerSession.driving && s_playerSession.cfg.livingMount && (phase == 6 || phase == 2);
	}

	UInt32 CowboyLassoPlayerHorseRefID()
	{
		return s_playerSession.driving && s_playerSession.driveActive
				&& s_playerSession.cfg.livingMount && !s_playerSession.transition.phase
			? s_playerSession.vehRefID
			: 0;
	}

	bool CowboyLassoIsHorse(Actor* actor)
	{
		return actor && IsLivingMountActor(actor);
	}

	bool CowboyLassoIsNonHorseVehicle(Actor* actor)
	{
		return actor && IsRegisteredVehicleActor(actor) && !IsLivingMountActor(actor);
	}

	SceneQueries::Context CowboyLassoSceneContext()
	{
		return CurrentSceneQueryContext();
	}

	bool CowboyLassoHostileOrCombat(Actor* actor)
	{
		if (!actor) return false;
		if (actor->IsInCombat(false)) return true;
		return IsLivingMountActor(actor) && LivingMountHostile(actor);
	}

	bool CowboyLassoIsMountedRider(UInt32 actorRefID)
	{
		if (!actorRefID) return false;
		UInt32 veh = RideVehicleForDriver(actorRefID);
		if (veh && RideIsExposed(veh)) return true;
		UInt32 seatVeh = SeatOccupancy::SeatedVehicle(actorRefID);
		if (seatVeh && RideIsExposed(seatVeh)) return true;
		return false;
	}

	bool CowboyLassoEjectRider(UInt32 actorRefID, const NiVector3& pullToward)
	{
		if (!actorRefID) return false;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		UInt32 pcID = pc ? pc->refID : 0;
		UInt32 world = SpawnedActorWorld();

		auto yankToward = [&](Actor* rider) {
			if (!rider || rider->GetDead() || !rider->baseProcess) return;
			float dx = pullToward.x - rider->position.x;
			float dy = pullToward.y - rider->position.y;
			float d = std::sqrt(dx * dx + dy * dy);
			float ux = d > 1.0f ? dx / d : 0;
			float uy = d > 1.0f ? dy / d : 1.0f;
			rider->baseProcess->PushActorAway(rider,
				rider->position.x - ux * 36.0f,
				rider->position.y - uy * 36.0f,
				rider->position.z - 10.0f,
				rider->AdjustPushForce(5.0f));
		};

		if (UInt32 veh = RideVehicleForDriver(actorRefID)) {
			if (!RideIsExposed(veh)) return false;
			VehicleSessionState* bank = SessionForVehicle(veh);
			if (!bank || !IsAiBank(bank) || !bank->driving || bank->rideSource == kRide_Companion)
				return false;
			TESForm* rf = LookupForm(actorRefID);
			Actor* rider = rf && rf->IsActor() ? (Actor*)rf : nullptr;
			if (!rider || rider->GetDead() || !rider->baseProcess) return false;
			bool livingMount = bank->cfg.livingMount;
			BicycleFall::Pose pose;
			bool posed = false;
			if (livingMount) {
				posed = BicycleFall::CapturePose(rider, rider->GetRefNiNode(), pose);
			} else {
				UInt8* wrapper = nullptr;
				NiAVObject* hullRoot = nullptr;
				auto* hull = (hkpRigidBody*)HkResolveBodyByID(veh, &wrapper, &hullRoot);
				posed = BicycleFall::Capture(rider, rider->GetRefNiNode(), hull, pose);
			}
			if (pcID) {
				RobbedRider::Answer(actorRefID, pcID);
				if (SpawnedActorWorld() != world) return false;
				bank = SessionForVehicle(veh);
				if (!bank || !IsAiBank(bank) || !bank->driving || bank->aiNpc.RefID() != actorRefID)
					return false;
			}
			if (!StopRideByVehicle(veh, false)) return false;
			if (SpawnedActorWorld() != world) return false;
			rf = LookupForm(actorRefID);
			rider = rf && rf->IsActor() ? (Actor*)rf : nullptr;
			if (!rider || rider->IsDeleted() || rider->GetDead() || !rider->baseProcess || !rider->GetRefNiNode())
				return true;
			VehicleReference ejected(rider);
			if (posed) BicycleFall::Restore(rider, pose);
			if (!livingMount) OneBody::HoldApart(veh, rider);
			yankToward(rider);
			if (!ejected.Get()) return true;
			if (!livingMount && posed) BicycleFall::InheritMotion(rider, pose);
			if (SpawnedActorWorld() != world) return true;
			RiderBrain::NoteUnseated(actorRefID, veh);
			return true;
		}

		if (UInt32 seatVeh = SeatOccupancy::SeatedVehicle(actorRefID)) {
			if (!RideIsExposed(seatVeh)) return false;
			for (UInt32 s = 0; s < 8; ++s) {
				SeatOccupancy::OccupantInfo info = {};
				if (SeatOccupancy::Inspect(seatVeh, s, info) && info.actorID == actorRefID) {
					if (info.enclosed) return false;
					if (pcID) RobbedRider::Answer(actorRefID, pcID);
					if (SpawnedActorWorld() != world) return false;
					if (!SeatOccupancy::Inspect(seatVeh, s, info) || info.actorID != actorRefID || info.enclosed) return false;
					SeatOccupancy::ReleaseSeat(seatVeh, s, "lasso");
					if (SpawnedActorWorld() != world || SeatOccupancy::SeatedVehicle(actorRefID)) return false;
					TESForm* rf = LookupForm(actorRefID);
					Actor* rider = rf && rf->IsActor() ? (Actor*)rf : nullptr;
					if (rider && !rider->IsDeleted() && !rider->GetDead() && rider->baseProcess && rider->GetRefNiNode()) {
						OneBody::HoldApart(seatVeh, rider);
						yankToward(rider);
					}
					return true;
				}
			}
		}
		return false;
	}

	namespace VehicleServiceTransactionsAccess {
		void ClearTyreState(UInt32 refID)
		{
			s_tyreStateMap.erase(refID);
			s_tyreLeakMap.erase(refID);
			ParkedDiscovery::MarkFlatsDirty(refID);
		}

		void ResetRideFeedback(UInt32 refID)
		{
			if (VehicleSessionState* bank = SessionForVehicle(refID)) {
				bank->tyrePopped = 0;
				bank->tyreLeak = 0;
				for (int w = 0; w < 6; w++) bank->tyreDeflate[w] = 0;
				bank->engineDemand.healthFraction = 1.0f;
				bank->engineDemand.healthPoll = 0;
			}
		}
	}

	bool VehicleBusy(UInt32 vehRefID)
	{
		return vehRefID && (AnySessionDriving(vehRefID) || s_playerSession.transition.phase && s_playerSession.transition.vehicleID == vehRefID || RideStateForVehicle(vehRefID) != kState_None);
	}

	namespace VehicleInspectionAccess {
		ActorRide ActorRideFor(UInt32 actorRefID)
		{
			constexpr UInt32 kPlayerRefID = 0x14;
			if (!actorRefID) return {};
			//rider ownership is plugin state, not an engine mount relationship
			if (actorRefID == kPlayerRefID)
				return s_playerSession.driving && s_playerSession.vehRefID
					? ActorRide{s_playerSession.vehRefID, s_playerSession.cfg.livingMount != 0}
					: ActorRide{};
			for (UInt32 i = 0; i < kMaxAiSessions; i++) {
				const VehicleSessionState& bank = s_aiSessions[i];
				if (bank.driving && bank.vehRefID && bank.aiNpc.RefID() == actorRefID) return {bank.vehRefID, bank.cfg.livingMount != 0};
			}
			return {};
		}
		UInt32 DrivenVehicles(UInt32* vehicles, UInt32 capacity)
		{
			UInt32 count = 0;
			if (count < capacity && s_playerSession.driving && s_playerSession.vehRefID)
				vehicles[count++] = s_playerSession.vehRefID;
			for (UInt32 i = 0; i < kMaxAiSessions && count < capacity; i++)
				if (s_aiSessions[i].driving && s_aiSessions[i].vehRefID) vehicles[count++] = s_aiSessions[i].vehRefID;
			return count;
		}
		UInt32 DriverForVehicle(UInt32 vehicleRefID)
		{
			constexpr UInt32 kPlayerRefID = 0x14;
			if (s_playerSession.driving && s_playerSession.vehRefID == vehicleRefID) return kPlayerRefID;
			for (UInt32 i = 0; i < kMaxAiSessions; i++) {
				const VehicleSessionState& bank = s_aiSessions[i];
				if (bank.driving && bank.vehRefID == vehicleRefID) return bank.aiNpc.RefID();
			}
			return 0;
		}
		bool ReadMotion(UInt32 refID, Motion& motion)
		{
			if (!refID) return false;
			const VehicleSessionState* bank = SessionForVehicle(refID);
			if (!bank) bank = UnoccupiedCoastBank(refID);
			if (!bank) return false;
			motion = {bank->cfg.livingMount || !bank->cfg.havokDrive,
				bank->planarMotion.speed, bank->planarMotion.fvWX, bank->planarMotion.fvWY,
				bank->engineDemand.running};
			return true;
		}
		MountStatus MountStatusFor(UInt32 refID)
		{
			const VehicleSessionState* bank = SessionForVehicle(refID);
			return bank ? MountStatus{bank->livingMountStamina.initialized,
							  bank->livingMountStamina.current,
							  bank->mountTemperament.seconds > 0 || bank->mountTemperament.rear}
						: MountStatus{};
		}
	}

	UInt32 GetPlayerVehicle()
	{
		return s_playerSession.driving ? s_playerSession.vehRefID : 0;
	}

	void DamagePlayerVehicleShare(float share)
	{
		if (!s_playerSession.driving || !(share > 0)) return;
		TESForm* form = LookupForm(s_playerSession.vehRefID);
		TESObjectREFR* veh = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		float base = veh ? VehicleBaseHealth(veh) : 0;
		if (base > 0) DamageVehicle(veh, base * share, false);
	}

	VehicleUseResult VehicleUseFailure(UInt32 vehicleRefID, UInt32 actorRefID)
	{
		TESObjectREFR* vehicle = ResolveDrivable(vehicleRefID);
		if (!vehicle || vehicle->GetDisabled()) return kUseInvalidVehicle;
		TESForm* form = actorRefID ? LookupForm(actorRefID) : nullptr;
		Actor* actor = form && form->IsActor() ? (Actor*)form : nullptr;
		if (!actor || actor->IsDeleted() || actor->GetDisabled() || actor == vehicle) return kUseInvalidActor;
		if (actor->GetDead() || VehicleWrecked(vehicleRefID)) return kUseDead;
		if (VehicleBusy(vehicleRefID) || SeatOccupancy::Count(vehicleRefID)) return kUseOccupied;
		if (ActorVehicle(actorRefID)) return kUseActorBusy;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		bool isPlayer = actor == player;
		if (isPlayer && s_playerSession.transition.phase) return kUseActorBusy;
		if (RideRequests::DriverQueued(actorRefID)) return kUseActorBusy;
		if (!Racing::MayUse(vehicleRefID, actorRefID)) return kUseRaceRestricted;
		Config* profile = ProfileForVehicle(vehicle);
		if (WildHorses::Untamed(vehicleRefID)) return kUseOwnership;
		if (!profile->livingMount) {
			if (VehicleAccess::Fault(vehicleRefID)) return kUseFault;
			if (VehicleAccess::MountRefusal(vehicleRefID)) return kUseCapacity;
		}
		if (IsVehicleLocked(vehicleRefID)) return kUseLocked;
		if (isPlayer && !InteractionKeyPresent(vehicle, *profile, actor, true)) return kUseMissingKey;
		if (isPlayer ? MountWaterBlocked(vehicle, *profile, actor)
					 : VehicleWaterRuntime::MountBlocked(vehicle, *profile)) return kUseWaterBlocked;
		if (isPlayer && profile->livingMount) {
			if (LivingMountHostile((Actor*)vehicle)) return kUseHostile;
			if (HorseOwnership::RequiresTheftConfirmation(vehicleRefID)) return kUseOwnership;
			if (!LivingMountAvailable((Actor*)vehicle)) return kUseNotReady;
		}
		if (!isPlayer && !VehicleAccess::NpcMayUse(vehicle, actor)) return kUseOwnership;
		if (!isPlayer && !VehicleCanDrive(vehicle, profile)) return kUseUnsupported;
		if (!AiVehicleReady(vehicle) || !AiDriverReady(actorRefID)) return kUseNotReady;
		if (!isPlayer && !AiBankAcquire()) return kUseCapacity;
		return kUseAllowed;
	}

	bool SetVehicleFuel(UInt32 vehRefID, float value)
	{
		if (!std::isfinite(value)) return false;
		if (Racing::ServiceBlocked(vehRefID) && value > VehicleFuel(vehRefID)) return false;
		TESObjectREFR* veh = ApiResolveVehicle(vehRefID);
		Config* profile = veh ? ProfileForVehicle(veh) : nullptr;
		if (!profile) return false;
		if (value < 0) value = 0;
		else if (value > profile->fuelCap) value = profile->fuelCap;
		Persist(vehRefID, *profile).fuel = value;
		if (value > 0) WorldDistribution::Claim(vehRefID);
		return true;
	}

	static UInt32 CreateVehicle(UInt32 baseFormID, TESObjectREFR* at, bool command, float ahead, float right)
	{
		if (ArenaVehicleAccess::Refusal(baseFormID)) return 0;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		TESForm* base = LookupForm(baseFormID);
		if (!pc || !base) return 0;
		if (!IsRegisteredVehicleBase(base) && !ProfileForForm(baseFormID)) {
			Log("api: spawn %08X refused, not a registered vehicle or mount", baseFormID);
			return 0;
		}
		if (!at || at->IsDeleted()) at = pc;
		if (!HorseWhistleSameSpace(pc, at)) return 0;
		auto* cell = pc->parentCell;
		UInt32 world = SpawnedActorWorld();
		NiVector3 destination = at->position;
		float heading = at->rotation.z;
		float pitch = 0, roll = 0;
		TESObjectREFR* veh;
		if (command) {
			constexpr float kMaxOffset = 4096.0f;
			if (!base->IsBoundObject() || !std::isfinite(heading)
				|| !(fabsf(ahead) <= kMaxOffset && fabsf(right) <= kMaxOffset)) return 0;
			if (ahead != 0 || right != 0) {
				float s = std::sin(heading), c = std::cos(heading);
				destination.x += s * ahead + c * right;
				destination.y += c * ahead - s * right;
				if (!std::isfinite(destination.x) || !std::isfinite(destination.y) || !std::isfinite(destination.z)) return 0;
				float ground = 0;
				int material = 0;
				if (ProbeGround(destination.x, destination.y, destination.z + 400.0f,
						VehicleFilterInfo(at, LAYER_CAMERAPICK), &ground, &material, nullptr, at))
					destination.z = ground;
				destination.z += 4.0f;
			} else if (at == pc) {
				if (!VehicleDelivery::FindSpawnAhead(pc, base, destination, pitch, roll)) {
					Log("DrvSpawnVehicle: no clear ground for %08X", baseFormID);
					CornerMessage("NO CLEAR GROUND NEARBY");
					return 0;
				}
			} else destination.z += 4.0f;
			if (!std::isfinite(destination.x) || !std::isfinite(destination.y) || !std::isfinite(destination.z)) return 0;
			auto* data = DataHandler::GetSingleton();
			if (!data || world != SpawnedActorWorld() || pc != PlayerCharacter::GetSingleton() || pc->parentCell != cell) return 0;
			NiVector3 rotation(0, 0, heading);
			Log("DrvSpawnVehicle: %08X at %.1f/%.1f/%.1f player %.1f/%.1f/%.1f", baseFormID,
				destination.x, destination.y, destination.z, pc->position.x, pc->position.y, pc->position.z);
			//placeatme can fall back to the player before the hull loads
			veh = ThisCall<TESObjectREFR*>(0x4698A0, data, base, &destination, &rotation, cell, cell->worldSpace,
				(TESObjectREFR*)nullptr, 0, (ExtraDataList*)nullptr);
		} else {
			veh = ((TESObjectREFR * (__cdecl*)(TESObjectREFR*, TESForm*, UInt32, UInt32, UInt32, float)) kAddr_PlaceAtMe)(pc, base, 1, 0, 0, 0);
		}
		if (!veh || world != SpawnedActorWorld()) return 0;
		UInt32 id = veh->refID;
		const auto identity = (uintptr_t)veh;
		const auto current = [&]() -> TESObjectREFR* {
			if (world != SpawnedActorWorld()) return nullptr;
			TESObjectREFR* ref = ApiResolveVehicle(id);
			return ref && (uintptr_t)ref == identity && !ref->IsDeleted() && ref->baseForm && ref->baseForm->refID == baseFormID ? ref : nullptr;
		};
		const auto discard = [&]() -> UInt32 {
			TESObjectREFR* ref = current();
			if (!ref) return 0;
			bool deleted = SafeDeleteSpawnedRef(ref);
			return !deleted && current() ? id : 0;
		};
		pc = PlayerCharacter::GetSingleton();
		if (!pc || pc->parentCell != cell) return discard();
		if (!current()) return 0;
		if (!command)
			MoveToRefRaw(veh, pc, destination.x - pc->position.x,
				destination.y - pc->position.y, destination.z - pc->position.z + 4.0f);
		if (world != SpawnedActorWorld()) return 0;
		veh = current();
		if (!veh || veh->IsDeleted()) return 0;
		bool living = IsLivingMountActor(veh);
		bool hull = !living && OneBody::EnsureHull(veh);
		if (world != SpawnedActorWorld()) return 0;
		veh = current();
		if (!veh || veh->IsDeleted()) return 0;
		bool actor = IsRegisteredVehicleActor(veh);
		if (!hull && !actor && !living) {
			Log("api: spawn %08X is not a registered vehicle", baseFormID);
			return discard();
		}
		SetAngleZ(veh, 0, 0, hull ? heading - 1.57079633f : heading);
		if (world != SpawnedActorWorld()) return 0;
		veh = current();
		if (!veh || veh->IsDeleted()) return 0;
		if (hull) OneBody::Relocate(veh, veh->position, heading, pitch, roll);
		if (world != SpawnedActorWorld()) return 0;
		veh = current();
		if (!veh || veh->IsDeleted()) return 0;
		if (!living) NoteSeenVehicle(id);
		Log("api: spawned vehicle %08X from %08X", id, baseFormID);
		return id;
	}

	UInt32 SpawnVehicle(UInt32 baseFormID, TESObjectREFR* at)
	{
		return CreateVehicle(baseFormID, at, false, 0, 0);
	}

	UInt32 SpawnVehicleBeside(UInt32 baseFormID, TESObjectREFR* at, float ahead, float right)
	{
		return CreateVehicle(baseFormID, at, true, ahead, right);
	}

	static bool MountPlayer(UInt32 vehRefID, bool atDoor)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!Racing::MayUse(vehRefID, pc ? pc->refID : 0)) return false;
		if (AnySessionDriving(0) || s_playerSession.driving || s_playerSession.transition.phase) return false;
		TESObjectREFR* veh = ApiResolveVehicle(vehRefID);
		if (IsLivingMountActor(veh)) {
			if (!LivingMountAvailable((Actor*)veh)) return false;
		} else if (!AiVehicleAlive(veh)) return false;
		BankScope player(&s_playerSession);
		BeginMount(veh, atDoor);
		return RideTransition::Requested(s_cur->transition, vehRefID);
	}
	bool MountPlayerOn(UInt32 vehRefID) { return MountPlayer(vehRefID, false); }
	bool MountRacePlayer(UInt32 vehRefID)
	{
		return Racing::Hold(vehRefID) && MountPlayer(vehRefID, true);
	}

	bool DismountPlayer()
	{
		if (!s_playerSession.driving) return PlayerSeat::Leave("a script");
		BankScope player(&s_playerSession);
		if (s_cfg.livingMount || s_cfg.boat) {
			RideTransition::BeginExit(s_cur->transition);
			return true;
		}
		Actor* veh = ResolveVehicle();
		BailoutSnapshot bailout = CaptureBailout(veh);
		if (bailout.outcome.kind == VehicleBailout::kSafe) RideTransition::BeginExit(s_cur->transition);
		else ApplyMovingBailout(bailout);
		return true;
	}

	bool RecoverVehicleRef(UInt32 vehRefID)
	{
		if (s_playerSession.driving && s_playerSession.vehRefID == vehRefID) {
			BankScope player(&s_playerSession);
			if (s_cfg.livingMount) return false;
			return BeginRecovery(RecoveryPolicy::Cause::Script);
		}
		TESObjectREFR* veh = ApiResolveVehicle(vehRefID);
		if (veh && OneBody::IsHull(vehRefID))
			return OneBody::RightForMount(veh) != OneBody::kMountRightFailed;
		return false;
	}

	bool DamageVehicleRef(UInt32 vehRefID, float amount)
	{
		if (!(amount > 0) || !std::isfinite(amount)) return false;
		if (OneBody::IsHull(vehRefID)) {
			OneBody::Damage(vehRefID, amount);
			return true;
		}
		TESObjectREFR* veh = ApiResolveVehicle(vehRefID);
		if (veh && veh->IsActor() && ProfileForVehicle(veh)) {
			((Actor*)veh)->DamageHealthAndFatigue(amount, 0, nullptr);
			return true;
		}
		return false;
	}

	bool PopVehicleTyres(UInt32 vehRefID, int index)
	{
		TESObjectREFR* veh = ApiResolveVehicle(vehRefID);
		if (!veh || (!OneBody::IsHull(vehRefID) && !ProfileForVehicle(veh))) return false;
		UInt8 mask = index < 0 ? 0x3F : (UInt8)(1 << (index % 6));
		s_tyreStateMap[vehRefID] |= mask;
		if (VehicleSessionState* bank = SessionForVehicle(vehRefID))
			bank->tyrePopped |= mask;
		Log("api: vehicle %08X tyres popped %X", vehRefID, mask);
		return true;
	}

	bool SetVehicleLocked(UInt32 vehRefID, bool locked)
	{
		TESObjectREFR* veh = ApiResolveVehicle(vehRefID);
		if (!veh || (!OneBody::IsHull(vehRefID) && !ProfileForVehicle(veh))) return false;
		VehiclePersistence::SetLocked(vehRefID, locked);
		return true;
	}

	//the player, out of its ride, meets the world at the ride's motion: a freefall carries the ride's velocity to the
	//ground, a ragdoll is shoved along its slide and hurt by its speed. fallPose is a bicycle fall's captured riding pose
	static void ThrowBailedPlayer(const BailoutSnapshot& snapshot, UInt32 vehID, const BicycleFall::Pose* fallPose)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || pc->GetDead() || !pc->baseProcess) return;
		const bool fall = fallPose != nullptr;
		float speed = snapshot.outcome.speed;
		if (snapshot.outcome.kind == VehicleBailout::kFreefall) {
			ArmChuteFall(false, "airborne exit");
			float toHk = 70.0f * 0.0699219f;
			if (VehicleBailout::Finite(snapshot.velocity.x)
				&& VehicleBailout::Finite(snapshot.velocity.y)
				&& VehicleBailout::Finite(snapshot.velocity.z)) {
				SetWalkerVelocity(pc, snapshot.velocity.x * toHk,
					snapshot.velocity.y * toHk, snapshot.velocity.z * toHk);
			}
			MountedPlayerController::Log("bailout-freefall", pc);
			if (TESForm* blurImod = LookupForm(0x166))
				CdeclCall<void*>(0x5299A0, blurImod, 0.8f, nullptr);
			Log("bailout: freefall exit, speed %.2f inherited, coast %u",
				speed, snapshot.retainVehicleMotion ? 1 : 0);
			return;
		}
		VehicleBailout::Vector3 direction = VehicleBailout::SlideDirection(
			snapshot.velocity, snapshot.outward);
		float pushBase = fall ? 0 : VehicleBailout::PushForce(speed);
		float pushForce = fall ? 0 : pc->AdjustPushForce(pushBase);
		if (!fall) {
			VehicleBailout::ClearPush clear = RiderKnockdown::PlanPush(pc, direction,
				VehicleBailout::SlideDirection({}, snapshot.outward), pushForce, vehID);
			direction = clear.direction;
			pushForce *= clear.scale;
		}
		NiVector3 origin = pc->position;
		origin.x -= direction.x * 120.0f;
		origin.y -= direction.y * 120.0f;
		origin.z -= direction.z * 120.0f;
		Log("bailout: speed %.2f kind %u damage %.1f push %.1f/%.1f dir %.2f/%.2f/%.2f coast %u",
			speed, (UInt32)snapshot.outcome.kind, snapshot.outcome.damage,
			pushBase, pushForce, direction.x, direction.y, direction.z,
			snapshot.retainVehicleMotion ? 1 : 0);
		ShoveOffBike::ArmGetUpWatch(pc, vehID);
		//a fall inherits the bike's velocity, not an agility-scaled minimum shove.
		pc->baseProcess->PushActorAway(pc, origin.x, origin.y, origin.z, pushForce);
		if (fall && !BicycleFall::InheritMotion(PlayerCharacter::GetSingleton(), *fallPose))
			Log("bicycle fall: no dynamic rider bodies after native knockdown");
		float damage = snapshot.outcome.damage;
		pc = PlayerCharacter::GetSingleton();
		if (!pc || pc->GetDead()) return;
		if (snapshot.outcome.kind == VehicleBailout::kFatal) {
			float health = pc->avOwner.GetActorValue(kAVCode_Health);
			damage = (health > 0 ? health : 100.0f) + 100.0f;
		}
		if (damage > 0) pc->DamageHealthAndFatigue(damage, 0, nullptr);
	}

	static void CompleteMovingBailout(const BailoutSnapshot& snapshot)
	{
		UInt32 vehID = s_vehRefID;
		BicycleFall::Pose fallPose;
		bool fall = snapshot.bicycleFall && snapshot.outcome.kind != VehicleBailout::kFreefall
			&& PlayerRider().visualActive && HkActive()
			&& BicycleFall::Capture(PlayerCharacter::GetSingleton(), PlayerRider().sceneRoot,
				(hkpRigidBody*)s_hkBody, fallPose);
		UInt32 companions[CompanionParachutePolicy::kCapacity];
		if (PlayerCharacter* departing = PlayerCharacter::GetSingleton();
			departing && (fall || (snapshot.outcome.kind == VehicleBailout::kFreefall && s_cfg.hangGlider))) {
			s_cur->departingRiderID = departing->refID;
			s_cur->departingRiderGroup = (UInt16)(VehicleFilterInfo(departing, LAYER_CAMERAPICK) >> 16);
		}
		UInt32 companionCount = snapshot.outcome.kind == VehicleBailout::kFreefall
			? SnapshotCompanionRide(companions, CompanionParachutePolicy::kCapacity)
			: 0;
		StopDriving(!fall, false, false, snapshot.retainVehicleMotion,
			snapshot.exitPositionValid ? &snapshot.exitPosition : nullptr);
		CrashMarker::Place(vehID);
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || pc->GetDead() || !pc->baseProcess) return;
		if (fall) fall = BicycleFall::Restore(pc, fallPose);
		if (snapshot.bicycleFall && snapshot.outcome.kind != VehicleBailout::kFreefall && !fall)
			Log("bicycle fall: riding pose unavailable, using native bailout");
		ThrowBailedPlayer(snapshot, vehID, fall ? &fallPose : nullptr);
		if (snapshot.outcome.kind == VehicleBailout::kFreefall) CompanionParachutes::Start(companions, companionCount);
	}

	bool BailPlayerFromSeat()
	{
		UInt32 vehicleID = PlayerSeat::Vehicle();
		VehicleSessionState* bank = vehicleID ? SessionForVehicle(vehicleID) : nullptr;
		TESForm* form = vehicleID ? LookupForm(vehicleID) : nullptr;
		TESObjectREFR* veh = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		BailoutSnapshot snapshot;
		if (veh && bank && IsAiBank(bank) && bank->driving) {
			BankScope scope(bank);
			snapshot = CaptureBailout(veh);
		}
		NiVector3 ride = {0, 0, 0};
		if (veh) ride = veh->position;
		if (!PlayerSeat::Leave("the exit key")) return false;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || snapshot.outcome.kind == VehicleBailout::kSafe) return true;
		//the passenger slides away on the side it stepped out
		snapshot.outward = {pc->position.x - ride.x, pc->position.y - ride.y, 0};
		ThrowBailedPlayer(snapshot, vehicleID, nullptr);
		return true;
	}

	static bool ProcessPendingBailout(Actor* veh, float dt)
	{
		if (!s_bailoutCoastPending.active) return false;
		s_bailoutCoastPending.wait += dt;
		bool correctVehicle = veh && veh->refID == s_bailoutCoastPending.vehRefID;
		if (correctVehicle && SeedBailoutCoastBody(s_bailoutCoastPending)) {
			BailoutSnapshot bailout = s_bailoutCoastPending.bailout;
			bailout.retainVehicleMotion = true;
			Log("coast: bailout proxy live after %.3fs", s_bailoutCoastPending.wait);
			s_bailoutCoastPending = BailoutCoastPending();
			CompleteMovingBailout(bailout);
			return true;
		}
		if (correctVehicle && s_bailoutCoastPending.wait < 0.20f) return true;
		BailoutSnapshot bailout = s_bailoutCoastPending.bailout;
		Log("coast: bailout proxy unavailable after %.3fs, ejecting without coast",
			s_bailoutCoastPending.wait);
		s_bailoutCoastPending = BailoutCoastPending();
		HkDespawnProxy();
		CompleteMovingBailout(bailout);
		return true;
	}

	static void ApplyMovingBailout(BailoutSnapshot snapshot)
	{
		Actor* veh = ResolveVehicle();
		if (ArmBailoutCoast(veh, snapshot)) return;
		CompleteMovingBailout(snapshot);
	}

	bool Racing::CaptureCycleMotion(unsigned vehicle, DrivingDynamics::Parameters& params, DrivingDynamics::State& state)
	{
		VehicleSessionState* bank = SessionForVehicle(vehicle);
		if (!bank || !bank->driving || !bank->cfg.bicycle || bank->cfg.motorcycle) return false;
		BankScope scope(bank);
		params = DynamicsParameters();
		state = bank->dynamics;
		return true;
	}

	bool Racing::PlayerPushPending() { return ShoveOffBike::s_pushArmed; }
	float Racing::AvailableDriveForce(unsigned vehicle)
	{
		VehicleSessionState* bank = SessionForVehicle(vehicle);
		if (!bank || !bank->driving || !bank->engineDemand.running) return 0;
		BankScope scope(bank);
		auto p = DynamicsParameters();
		float ratio = DrivingDynamics::TransmissionRatioForGear(p, 1);
		float engine = (std::min)(DrivingDynamics::TractiveForceAtRPM(p, 1500, ratio, 1, false),
			DrivingDynamics::TractiveForceAtRPM(p, 3000, ratio, 1, false));
		float grip = (bank->dynamics.patch[2].capacity + bank->dynamics.patch[3].capacity) * .7f;
		return (std::max)(0.0f, (std::min)(p.mass * 3.0f, (std::min)(engine, grip)));
	}
	bool Racing::BlastRider(UInt32 vehicleID, UInt32 riderID, RaceCore::Point point, float falloff)
	{
		VehicleSessionState* bank = SessionForVehicle(vehicleID);
		TESForm* form = LookupForm(riderID);
		Actor* rider = form && form->IsActor() ? (Actor*)form : nullptr;
		if (!bank || !bank->driving || !bank->driveActive || !bank->cfg.bicycle || bank->cfg.motorcycle
			|| !rider || rider->GetDead() || !rider->baseProcess || !RaceCore::Finite(point)) return false;
		NiVector3 origin{point.x, point.y, point.z};
		float speed = fabsf(bank->planarMotion.speed);
		if (falloff <= .55f) {
			BankScope scope(bank);
			if (HkActive()) {
				float mass = bank->cfg.mass;
				NiVector3 position = ((NiAVObject*)s_hkRoot)->m_transformWorld.translate;
				float dx = position.x - origin.x, dy = position.y - origin.y, n = std::hypot(dx, dy);
				if (n < 1) n = 1;
				float impulse = mass * falloff * 180 * kHavokPerGameVel * s_hkImpScale;
				HkApplyBodyImpulse(hkVector4(dx / n * impulse, dy / n * impulse, impulse * .2f, 0), hkVector4(0, 0, 0, 0));
			}
			return false;
		}
		if (bank == &s_playerSession) {
			if (rider != PlayerCharacter::GetSingleton()) return false;
			ShoveOffBike::ThrowFrom(origin, 0, speed, 0);
			return true;
		}
		if (!IsAiBank(bank) || bank->aiNpc.RefID() != riderID || !StopRideByVehicle(vehicleID, false)
			|| !Racing::RecoveringKick(vehicleID, riderID)) return false;
		form = LookupForm(riderID);
		rider = form && form->IsActor() ? (Actor*)form : nullptr;
		if (rider && !rider->GetDead() && rider->baseProcess)
			rider->baseProcess->PushActorAway(rider, origin.x, origin.y, origin.z, rider->AdjustPushForce(VehicleBailout::PushForce(speed / 70)));
		return true;
	}

	bool Racing::KnockRider(UInt32 vehicleID, UInt32 riderID, UInt32 sourceVehicleID)
	{
		VehicleSessionState* bank = SessionForVehicle(vehicleID);
		TESObjectREFR* source = ResolveDrivable(sourceVehicleID);
		TESForm* form = LookupForm(riderID);
		Actor* rider = form && form->IsActor() ? (Actor*)form : nullptr;
		if (!bank || !bank->driving || !bank->driveActive || !bank->cfg.bicycle
			|| bank->cfg.motorcycle || !source || !rider || rider->GetDead()
			|| rider->GetIsGhost() || !rider->baseProcess || !rider->GetRefNiNode()) return false;
		NiVector3 origin = source->position;
		float speed = fabsf(bank->planarMotion.speed);
		if (!std::isfinite(speed) || !std::isfinite(origin.x) || !std::isfinite(origin.y) || !std::isfinite(origin.z)) return false;
		if (bank == &s_playerSession) {
			if (rider != PlayerCharacter::GetSingleton()) return false;
			ShoveOffBike::ThrowFrom(origin, 0, speed, 0);
			return true;
		}
		if (!IsAiBank(bank) || bank->aiNpc.RefID() != riderID) return false;
		if (!StopRideByVehicle(vehicleID, false)) return false;
		if (!Racing::RecoveringKick(vehicleID, riderID)) return false;
		form = LookupForm(riderID);
		rider = form && form->IsActor() ? (Actor*)form : nullptr;
		if (rider && !rider->GetDead() && !rider->GetIsGhost() && rider->baseProcess && rider->GetRefNiNode()) {
			float force = rider->AdjustPushForce(VehicleBailout::PushForce(speed / 70.0f));
			rider->baseProcess->PushActorAway(rider, origin.x, origin.y, origin.z, force);
		}
		return true;
	}

	bool Racing::CanSlipstream(const Config& config)
	{
		return !config.boat && !config.livingMount && !config.bicycle && !config.motorcycle
			&& !config.deckPropulsion && !HasExposedRider(config)
			&& VehicleClassFor(config) == VehicleServicePolicy::kRoadVehicle;
	}

	Racing::VehicleKind Racing::VehicleForBase(unsigned baseID)
	{
		TESForm* base = baseID ? LookupForm(baseID) : nullptr;
		const Config* config = base ? ProfileForForm(baseID) : nullptr;
		if (!base || base->GetIsReference() || !base->IsBoundObject() || !config
			|| !std::isfinite(config->topSpeed) || config->topSpeed <= 0) return InvalidVehicle;
		if (config->livingMount) return Horses;
		if (!config->oneBody || !config->havokDrive || config->boat) return InvalidVehicle;
		auto kind = VehicleClassFor(*config);
		if (kind == VehicleServicePolicy::kHumanPoweredRide)
			return config->bicycle && !config->motorcycle && !config->deckPropulsion
					&& config->bodyIdleLow
				? Bicycles
				: InvalidVehicle;
		return kind == VehicleServicePolicy::kRoadVehicle && (!HasExposedRider(*config) || config->motorcycle)
			? Cars
			: InvalidVehicle;
	}

	bool ServiceVehicleOccupied(UInt32 refID)
	{
		return SessionForVehicle(refID) || IsUnoccupiedCoasting(refID);
	}

	void ServiceBeginMount(TESObjectREFR* vehicle) { BeginMount(vehicle); }
	void ServiceSetFuel(UInt32 refID, const Config& config, float fuel) { Persist(refID, config).fuel = fuel; }

	static char __fastcall ActivatorActivateHook(TESForm* actiForm, void*,
		TESObjectREFR* target, TESObjectREFR* activator, UInt8 arg3,
		TESForm* arg4, UInt32 arg5)
	{
		if (GetCurrentThreadId() == s_mainThreadId && IndustrialDiscovery::Activate(target, activator)) return 1;
		if (GetCurrentThreadId() == s_mainThreadId && BuriedHighwayman::Activate(target, activator)) return 1;
		if (GetCurrentThreadId() == s_mainThreadId && CoveredVehicle::Activate(target, activator)) return 1;
		if (GetCurrentThreadId() == s_mainThreadId && PrimmDeathCar::Activate(target, activator)) return 1;
		if (GetCurrentThreadId() == s_mainThreadId && ScrapyardCrusher::Activate(target, activator)) return 1;
		if (GetCurrentThreadId() == s_mainThreadId && Racing::Activate(target, activator)) return 1;
#if DRIVABLES_RAIL
		if (GetCurrentThreadId() == s_mainThreadId && TrainCab::Activate(target, activator)) return 1;
#endif
		if (!HorseTethers::IsPost(target))
			return VehicleHooks::ActivatorActivate(actiForm, target, activator, arg3, arg4, arg5);
		if (GetCurrentThreadId() != s_mainThreadId) return 1;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (activator == pc && s_playerSession.driving
			&& s_playerSession.driveActive && s_playerSession.cfg.livingMount
			&& !s_mountPhase) {
			TESForm* form = LookupForm(s_playerSession.vehRefID);
			Actor* horse = form && form->IsActor() ? (Actor*)form : nullptr;
			TryBeginHorseTether(horse, target);
		} else if (activator == pc && !s_playerSession.driving && !s_mountPhase) {
			if (HorseLead::Active()) {
				HorseLead::HitchToPost(target);
			} else {
				UInt32 candidates[2] = {HorseFollowRefID(), HorseOwnership::ActiveHorseRefID()};
				Actor* candidate = nullptr;
				for (UInt32 id : candidates) {
					if (!id) continue;
					Actor* horse = ResolveWhistleHorse(id);
					if (!horse || horse->IsDeleted() || horse->GetDead() || LivingMountHostile(horse)
						|| AnySessionDriving(id) || HorseIsTethered(horse)
						|| !target->parentCell || !horse->parentCell
						|| target->parentCell->IsInterior() || horse->parentCell->IsInterior()
						|| horse->parentCell->worldSpace != target->parentCell->worldSpace)
						continue;
					float dx = horse->position.x - target->position.x;
					float dy = horse->position.y - target->position.y;
					float dz = horse->position.z - target->position.z;
					if (dx * dx + dy * dy + dz * dz <= 384.0f * 384.0f) {
						candidate = horse;
						break;
					}
				}
				if (candidate) {
					UInt32 horseID = candidate->refID;
					UInt32 postID = target->refID;
					NiVector3 postPos = target->position;
					char tethered[48];
					MountNoun::Expand("{Mount} tethered.", MountAbility::Noun(ProfileForVehicle(candidate)), tethered);
					ReleaseHorseWaitForInteraction(horseID);
					if (HorseFollowRefID() == horseID) ClearHorseFollowPackage(true, "hitch");
					if (HorseWhistleRefID() == horseID) ClearHorseWhistle(true, "hitch");
					if (HorseTethers::Attach(horseID, postID, AnySessionDriving,
							CurrentSceneQueryContext())) {
						PlayOneShotVol("Data\\Sound\\fx\\drivables\\hap_horse\\tether.wav",
							1.0f, &postPos);
						CornerMessage(tethered);
					} else CornerMessage("This hitching post is full.");
				} else {
					CornerMessage("Lead or ride a mount near the rail to hitch it.");
				}
			}
		}
		return 1;
	}

	static char __fastcall ContainerActivateHook(TESForm* contForm, void*, TESObjectREFR* target, TESObjectREFR* activator, UInt8 arg3, TESForm* arg4, UInt32 arg5)
	{
		if (target && activator && GetCurrentThreadId() == s_mainThreadId) {
			if (activator == PlayerCharacter::GetSingleton() && PlayerSeat::Rides()) return 1;
			bool hull = OneBody::IsHull(target->refID);
			if (hull && activator != PlayerCharacter::GetSingleton()) return 0;
			if (hull) Log("onebody: hull %08X activated", target->refID);
			if (hull && BootAccess::Activate(target)) return 1;
			if (activator == PlayerCharacter::GetSingleton()
				&& OneBody::BeginMount(target, activator, arg3, arg4, arg5))
				return 1;
		}
		return VehicleHooks::ContainerActivate(contForm, target, activator, arg3, arg4, arg5);
	}

	static char __fastcall NpcActivateHook(TESForm* npcForm, void*, TESObjectREFR* target,
		TESObjectREFR* activator, UInt8 arg3, TESForm* arg4, UInt32 arg5)
	{
		if (GetCurrentThreadId() == s_mainThreadId && target && activator == PlayerCharacter::GetSingleton() && PlayerSeat::Rides())
			return 1;
		if (GetCurrentThreadId() == s_mainThreadId && target
			&& activator == PlayerCharacter::GetSingleton()
			&& !s_playerSession.driving && !s_playerSession.transition.phase) {
#if DRIVABLES_RAIL
			if (TrainPassengers::Activate(target, activator)) return 1;
#endif
			if (target->IsActor() && CowboyLasso::TryActivateNpc((Actor*)target))
				return 1;
			UInt32 horse = ActorVehicle(target->refID);
			if (MountedTravellers::OwnsPair(target->refID, horse)) {
				//tesnpc::activate rejects sit state 3; let the rider step down before talking
				RequestRideDismount(horse);
				return 1;
			}
			unsigned slot = 0;
			if (RobbableRider(target, &slot) && !RiderBrain::Fighting((Actor*)target)
				&& Racing::MayUse(s_aiSessions[slot].vehRefID, activator->refID)) {
				//the rider pulls up and steps off to be talked to, its ride and the proximity press are the robbery
				VehicleSessionState* bank = &s_aiSessions[slot];
				Log("talk: rider %08X steps off %08X", target->refID, bank->vehRefID);
				if (RequestRideDismount(bank->vehRefID) && bank->aiDismountStage) bank->aiStop.parks = true;
				return 1;
			}
		}
		return VehicleHooks::NpcActivate(npcForm, target, activator, arg3, arg4, arg5);
	}

	char RouteVehicleActivation(Actor* veh, TESObjectREFR* activator,
		UInt8 arg3, TESForm* arg4, UInt32 arg5)
	{
		return CreatureActivateHook(veh->baseForm, nullptr, veh, activator,
			arg3, arg4, arg5);
	}

	char RouteHullActivation(TESObjectREFR* hull, TESObjectREFR* activator,
		UInt8, TESForm*, UInt32)
	{
		if (!hull || activator != PlayerCharacter::GetSingleton()) return 0;
		if (!Racing::MayUse(hull->refID, activator->refID)) {
			CornerMessage("Race cars are assigned. No stealing or swapping.");
			return 1;
		}
		UInt32 profileID = OneBody::ProfileFormForHull(hull->refID);
		Config* profile = ProfileForForm(profileID);
		const Config& vc = profile ? *profile : s_cfgGlobal;
		if (MountWaterBlocked(hull, vc, (Actor*)activator)) {
			CornerMessage(IsPedalBike(vc)
					? "You cannot ride while submerged."
					: "The engine is flooded.");
			return 1;
		}
		VehicleServicePolicy::InteractionAction interaction = ClassifyVehicleInteraction(
			hull, vc, activator, VehicleServicePolicy::kDirectHullFrame, true);
		if (interaction == VehicleServicePolicy::kLocked) {
			CornerMessage("The vehicle is locked. You need its key.");
			return 1;
		}
		if (interaction == VehicleServicePolicy::kBoard) {
			SeatBoarding::Board(hull);
			return 1;
		}
		//a moving hull has no safe storage side: the menu leaves its body driving into
		//the activator's capsule, so accepting activation claims it before the coast tick
		if (interaction == VehicleServicePolicy::kTakeControl) {
			Log("coast: moving activation claimed %08X without vehicle menu", hull->refID);
			BeginMount(hull);
			return 1;
		}
		if (interaction == VehicleServicePolicy::kMount
			|| interaction == VehicleServicePolicy::kRob) {
			if (interaction == VehicleServicePolicy::kMount && BoardPickup::Begin(hull)) return 1;
			if (interaction == VehicleServicePolicy::kMount
				&& VehicleIntroduction::Defer(hull, VehicleIntroduction::Action::Board)) return 1;
			BeginMount(hull);
			return 1;
		}
		if (interaction != VehicleServicePolicy::kService) return 0;
		if (!OpenVehicleServiceOverview(hull, vc))
			CornerMessage("Vehicle services are unavailable.");
		return 1;
	}

	static char __fastcall CreatureActivateHook(TESForm* creaForm, void*, TESObjectREFR* target, TESObjectREFR* activator, UInt8 arg3, TESForm* arg4, UInt32 arg5)
	{
		//sandbox packages try to use parked vehicles as furniture from the ai linear task
		//thread, the engine activate path is not safe for our restrained frozen creatures
		if (target && activator != PlayerCharacter::GetSingleton() && IsRegisteredVehicleActor(target))
			return 0;
		//ai linear task threads reach this vtable slot, plugin state is main-thread only
		if (GetCurrentThreadId() != s_mainThreadId)
			return VehicleHooks::Activate(creaForm, target, activator, arg3, arg4, arg5);
		if (target && activator == PlayerCharacter::GetSingleton()) {
			if (s_driving) {
				if (AnySessionDriving(target->refID)) return 0; //no corpse-search on a driven vehicle
			} else if (IsLivingMountActor(target)) {
				Actor* mount = (Actor*)target;
				if (CowboyLasso::TryActivateHorse(mount)) return 1;
				//its rider is already stepping off for the player
				if (RideClaims::HandoverPending(mount->refID)) return 1;
				bool tethered = HorseIsTethered(mount);
				ReleaseHorseWaitForInteraction(mount->refID);
				if (!tethered && !AnySessionDriving(mount->refID)
					&& !mount->IsDeleted() && !mount->GetDead()
					&& mount->lifeState == Actor::kLifeState_Restrained)
					SetVehicleLifeState(mount, Actor::kLifeState_Alive);
				if (!LivingMountTakeable(mount) && !tethered)
					return VehicleHooks::Activate(creaForm, target, activator, arg3, arg4, arg5);
				if (mount->GetDead()) {
					if (tethered) HorseTethers::Release(mount);
					return VehicleHooks::Activate(creaForm, target, activator, arg3, arg4, arg5);
				}
				if (LivingMountHostile(mount)) {
					CornerMessage("It shies away.");
					return 1;
				}
				if (ActorInWater(mount) || ActorInWater((Actor*)activator)) {
					CornerMessage("You cannot ride while submerged.");
					return 1;
				}
				if (QueueHorseCommandActivation(mount)) return 1;
				if (!HorseOwnership::RequestMount(mount)) return 1;
				if (HorseLead::Active(mount->refID)) HorseLead::Stop("mount", false);
				if (tethered) {
					HorseTethers::Release(mount);
					if (!LivingMountAvailable(mount))
						return VehicleHooks::Activate(creaForm, target, activator,
							arg3, arg4, arg5);
				}
				BeginMount(mount);
				return 1;
			} else if (IsRegisteredVehicleActor(target)) {
				Actor* veh = (Actor*)target;
				if (!veh->GetDead()) {
					Config* p = ProfileForForm(veh->baseForm->refID);
					if (p && p->oneBody) {
						TESObjectREFR* hull = ConvertOneBodySeed(veh);
						if (!hull) {
							Log("onebody: activation conversion failed for %08X base %08X proxy %06X",
								veh->refID, veh->baseForm->refID, p->proxyLow);
							CornerMessage("The vehicle could not be initialized.");
							return 1;
						}
						OneBody::BeginMount(hull, activator, arg3, arg4, arg5);
						return 1;
					}
					const Config& vc = p ? *p : s_cfgGlobal;
					if (MountWaterBlocked(veh, vc, (Actor*)activator)) {
						CornerMessage(IsPedalBike(vc) ? "You cannot ride while submerged." : "The engine is flooded.");
						return 1;
					}
					VehicleServicePolicy::InteractionAction interaction = ClassifyVehicleInteraction(
						veh, vc, activator, VehicleServicePolicy::kLegacyActorFrame, true);
					if (interaction == VehicleServicePolicy::kLocked) {
						CornerMessage("The vehicle is locked. You need its key.");
						return 1;
					}
					if (interaction == VehicleServicePolicy::kBoard) {
						SeatBoarding::Board(veh);
						return 1;
					}
					if (interaction == VehicleServicePolicy::kTakeControl) {
						Log("coast: moving legacy activation claimed %08X without vehicle menu",
							veh->refID);
						BeginMount(veh);
						return 1;
					}
					if (interaction == VehicleServicePolicy::kMount
						|| interaction == VehicleServicePolicy::kRob) {
						if (interaction == VehicleServicePolicy::kMount
							&& VehicleIntroduction::Defer(veh, VehicleIntroduction::Action::Board)) return 1;
						BeginMount(veh);
						return 1;
					}
					if (interaction != VehicleServicePolicy::kService) return 1;
					if (!OpenVehicleServiceOverview(veh, vc))
						CornerMessage("Vehicle services are unavailable.");
					return 1;
				}
			}
		}
		return VehicleHooks::Activate(creaForm, target, activator, arg3, arg4, arg5);
	}

	static bool LimitLandingDescent(UInt8* cc)
	{
		if (!cc || s_landReboundTime > 0 || s_landCaptureTime <= 0 || s_landCaptureHk >= 0) return false;
		bool applied = false;
		float* stateVz = (float*)(cc + 0x4F8);
		if (*stateVz < s_landCaptureHk) {
			*stateVz = s_landCaptureHk;
			applied = true;
		}
		UInt8* proxy = *(UInt8**)(cc + 0x08);
		float* proxyVz = proxy ? (float*)(proxy + 0x18) : nullptr;
		if (proxyVz && *proxyVz < s_landCaptureHk) {
			*proxyVz = s_landCaptureHk;
			applied = true;
		}
		if (applied) s_dbgLandCapture++;
		return applied;
	}

	static bool ApplyLandingRebound(UInt8* cc)
	{
		if (!cc || !s_landReboundPending || s_landReboundHk <= 0) return false;
		bool applied = false;
		float* stateVz = (float*)(cc + 0x4F8);
		if (*stateVz < s_landReboundHk) {
			*stateVz = s_landReboundHk;
			applied = true;
		}
		UInt8* proxy = *(UInt8**)(cc + 0x08);
		float* proxyVz = proxy ? (float*)(proxy + 0x18) : nullptr;
		if (proxyVz && *proxyVz < s_landReboundHk) {
			*proxyVz = s_landReboundHk;
			applied = true;
		}
		Log("evt: LAND carrier rebound target %.1f applied %u state %.1f proxy %.1f",
			s_landReboundHk / (70.0f * 0.0699219f), applied ? 1 : 0,
			*stateVz / (70.0f * 0.0699219f),
			proxyVz ? *proxyVz / (70.0f * 0.0699219f) : 0);
		s_landReboundPending = false;
		return applied;
	}

	static bool BeginHopperLaunch(Actor* actor, bhkCharacterController* controller)
	{
		return ControllerSupport::BeginLaunch(s_cur->controllerSupport, actor, controller, s_cfg,
			s_cur == &s_playerSession && s_cfg.livingMount);
	}

	//on-load discovery: every registered vehicle enters the pipeline the moment its 3d
	//builds, no polling and no dependence on the engine ever moving it
	static NiAVObject* __fastcall CreatureLoad3DHook(Actor* actor, void*, bool backgroundLoad)
	{
		NiAVObject* node = VehicleHooks::Load3D(actor, backgroundLoad);
		//the interlocked ring is safe from any thread, the main loop imports it
		if (actor && actor->baseForm) {
			if (IsWorkerVehicleBase(actor->baseForm)) RecordLiveVehicle(actor->refID);
			if (HorseAppearance::IsBase(actor->baseForm->refID))
				HorseAppearance::Queue3DLoaded(actor->refID, (UInt32)node);
		}
		return node;
	}

	//the engine calls Move once per frame per processed creature; substituting our displacement
	//there instead of calling Move ourselves avoids double integration and phase issues.
	//displacement is built from the CALL's own dt, and the return-address gate limits the
	//substitution to the engine's movement-update call site, so foreign Move callers keep
	//their own deltas and cannot add extra vehicle steps.
	//delta is actor-LOCAL (x strafe, y forward), 0x92F260 rotates it by MakeZRotation(rotation.z)
	//before the charCtrl consumes it, rotation.z is kept at s_heading by the steering code
	//parked vehicles use the normal controller just long enough to find support after new 3d,
	//then become immovable. this is the same gravity/support path ordinary creatures use
	static void SetProxyFollowsRef(Actor* actor, bool follows)
	{
		((void(__thiscall*)(Actor*, char))kAddr_SetProxyFollowsRef)(
			actor, follows ? 1 : 0);
	}

	static bhkCharacterController* __fastcall CreatureMoveHook(Actor* actor, void*, float dt, NiVector3* delta, UInt32 flags)
	{
		if (actor && actor->baseForm && IsRegisteredVehicleBase(actor->baseForm))
			RecordLiveVehicle(actor->refID);
		bool activeMove = false;
		bool hopperLaunch = false;
		//the engine moves either session's vehicle through this one call site, the bank
		//swap routes the whole hook body at the vehicle that is actually moving
		VehicleSessionState* moveBank = (UInt32)_ReturnAddress() == kRetAddr_EngineMoveCall
			? SessionForVehicle(actor->refID)
			: nullptr;
		BankScope moveScope(moveBank ? moveBank : s_cur);
		if ((UInt32)_ReturnAddress() == kRetAddr_EngineMoveCall) {
			if (NativeTravellerFollow::Active(actor->refID)) {
				if (delta && !NativeTravellerFollow::Moving(actor->refID))
					memset(delta, 0, sizeof(*delta));
			} else if (HorseLead::ApplyMove(actor, dt, delta)
				|| CowboyLasso::ApplyHorseMove(actor, dt, delta)) {
				return VehicleHooks::Move(actor, dt, delta, flags);
			} else if (moveBank) {
				activeMove = true;
				HkBisectSample("move-in", actor);
				bhkCharacterController* controller =
					(bhkCharacterController*)GetCharCtrl(actor);
				if (s_cfg.hopper && s_hopperLaunchMS > 0)
					hopperLaunch = BeginHopperLaunch(actor, controller);
				if (s_landCaptureTime > 0)
					LimitLandingDescent(GetCharCtrl(actor));
				//sim velocity through the engine's own input: delta/dt becomes the state
				//machine's desired velocity (cc Move stores delta*1/dt) and the controller
				//walks it - terrain following, support, friction all native. proxy velocity
				//writes made before this call get dragged back to zero by the same state machine
				if (moveBank != &s_playerSession && s_cfg.livingMount)
					MountMotion::RepairAiRotation(actor, s_heading);
				float ch = cosf(actor->rotation.z), sh = sinf(actor->rotation.z);
				delta->x = (s_moveWX * ch - s_moveWY * sh) * dt;
				delta->y = (s_moveWX * sh + s_moveWY * ch) * dt;
				delta->z = 0;
				//swimming consumes z intent; native 0xcd44e0 caps ascent at its waterline
				if (s_cfg.livingMount && moveBank == &s_playerSession && controller
					&& controller->chrContext.hkState == hkpCharacterState::kState_Swimming
					&& std::isfinite(dt) && dt > 0 && dt <= 0.5f
					&& std::isfinite(s_cfg.mountSwimSpeed) && s_cfg.mountSwimSpeed > 0)
					delta->z = s_cfg.mountSwimSpeed * dt;
				//rigid flight moves the ref from the shell, native move runs with zero
				//delta so support state is not starved
				if (s_cur->flightAuthority) delta->x = delta->y = 0;
			} else if (IsUnoccupiedCoasting(actor->refID)) {
				FreezeAllSequences(actor);
				if (delta) memset(delta, 0, sizeof(*delta));
				bhkCharacterController* ctrl = (bhkCharacterController*)GetCharCtrl(actor);
				if (ctrl) {
					memset(&ctrl->velocity, 0, sizeof(ctrl->velocity));
					memset(&ctrl->throwbackVelocity, 0, sizeof(ctrl->throwbackVelocity));
					ctrl->throwbackTimer = 0;
					ResetFallTime(actor, (UInt8*)ctrl);
					if (hkpCharacterProxy* proxy = (hkpCharacterProxy*)ctrl->refObject)
						memset(&proxy->velocity, 0, sizeof(proxy->velocity));
				}
				return ctrl;
			} else if (IsRegisteredVehicleActor(actor)) {
				//parking is a command issued from the main loop. the hold zeroes the
				//desired movement but still runs the engine's own Move: skipping it
				//starves the support search and permanently bricks the controller as
				//airborne, which is what made held cars unmountable
				if (ParkedFrozenContains(actor->refID) && delta)
					memset(delta, 0, sizeof(*delta));
				return VehicleHooks::Move(actor, dt, delta, flags);
			}
		}
		HoverGlide::State* glide = activeMove && s_cfg.hoverBike
			? &s_hoverGlide
			: nullptr;
		//the hoverboard keeps reference authority for the whole mounted session; a
		//per-obstacle handback warped a trailing proxy 322 units at driving speed
		bool controllerWanted = HoverGlide::UsesMountedAuthority(
			activeMove, s_cfg.hoverBike != 0);
		bool flightTransition = glide
			&& (glide->controllerBypass || glide->controllerCompletionPending);
		bool controllerActive = false;
		bool controllerOwned = false;
		bool mountedBegin = false;
		bool flightBegin = false;
		bhkCharacterController* controllerBeforeMove = nullptr;
		if (controllerWanted) {
			controllerBeforeMove = (bhkCharacterController*)GetCharCtrl(actor);
			bool alreadySet = controllerBeforeMove
				&& (controllerBeforeMove->chrListener.flags
					   & bhkCharacterListener::kProxyFollowsRef)
					!= 0;
			if (controllerBeforeMove && !alreadySet)
				SetProxyFollowsRef(actor, true);
			bhkCharacterController* armed =
				(bhkCharacterController*)GetCharCtrl(actor);
			controllerActive = armed
				&& (armed->chrListener.flags
					   & bhkCharacterListener::kProxyFollowsRef)
					!= 0;
			controllerOwned = controllerActive && !alreadySet
				&& armed == controllerBeforeMove;
			controllerBeforeMove = armed;
			if (controllerActive && !glide->mountedAuthorityLogged) {
				mountedBegin = true;
				glide->mountedAuthorityLogged = true;
			}
			if (controllerActive && flightTransition && !glide->flightLogged) {
				flightBegin = true;
				glide->flightLogged = true;
			} else if (!controllerActive && flightTransition && glide->flightLogged) {
				Log("hoverglide: flight transition unavailable");
				glide->flightLogged = false;
			}
			if (!controllerActive) glide->mountedAuthorityLogged = false;
		}
		if (glide && !flightTransition && glide->flightLogged) {
			Log("hoverglide: flight cancel %s",
				glide->controllerHardBlocked ? "hard" : "abort");
			glide->flightLogged = false;
		}
		HorseFall::Sample horseBefore;
		bool horseMove = activeMove && moveBank == &s_playerSession && s_cfg.livingMount;
		if (horseMove)
			horseBefore = HorseFalls::BeforeMove(actor,
				(bhkCharacterController*)GetCharCtrl(actor), dt, delta);
		HorseTravel::Ticket travelTicket;
		if (horseMove && delta) {
			float ch = cosf(actor->rotation.z), sh = sinf(actor->rotation.z);
			HorseTravel::Vector worldDelta{delta->x * ch + delta->y * sh,
				-delta->x * sh + delta->y * ch, delta->z};
			travelTicket = HorseTravel::BeginStep(HorseTravel::CaptureAtEntry(actor,
				(bhkCharacterController*)GetCharCtrl(actor), dt, worldDelta,
				dt > 0 ? delta->y / dt : 0));
		}
		uint32_t horseID = static_cast<uint32_t>(travelTicket.binding);
		uint32_t horseGeneration = static_cast<uint32_t>(travelTicket.binding >> 32);
		bhkCharacterController* moved = VehicleHooks::Move(actor, dt, delta, flags);
		HorseTravel::CompleteStep(travelTicket, moved != nullptr);
		if (horseMove && (!travelTicket.active || !HorseTravel::CurrentBinding(horseID, horseGeneration)))
			return moved;
		//0x86ee4e joins movement tasks before 0x870610 drains deleted refs; 3d can still unload during move.
		if (horseMove && (!moved || actor->IsDeleted() || GetCharCtrl(actor) != (UInt8*)moved))
			return moved;
		if (horseMove)
			HorseFalls::AfterMove(actor, moved, horseBefore, dt,
				s_hopperLaunchMS > 0 || hopperLaunch || s_jumpGrace > 0);
		if (activeMove) HkBisectSample("move-out", actor);
		if (controllerActive) {
			if (controllerOwned && controllerBeforeMove == (bhkCharacterController*)GetCharCtrl(actor))
				SetProxyFollowsRef(actor, false);
			if (mountedBegin)
				Log("hoverboard: mounted controller authority begin");
			if (flightBegin)
				Log("hoverglide: flight begin lift %.1f phase %u mounted authority 1",
					glide->lift, (UInt32)glide->phase);
			if (!glide->controllerBypass && glide->controllerCompletionPending) {
				Log("hoverglide: flight complete, mounted authority retained");
				HoverGlide::FinishControllerTraversal(*glide);
				glide->flightLogged = false;
			}
		} else if (glide && !glide->controllerBypass
			&& glide->controllerCompletionPending) {
			Log("hoverglide: flight complete, mounted authority unavailable");
			HoverGlide::FinishControllerTraversal(*glide);
			glide->flightLogged = false;
		}
		if (activeMove && moved && s_cfg.hopper && !s_rollover && !s_hkRollover.active
			&& HopperDynamics::ReboundOnContact(s_hopperBounce,
				moved->chrContext.hkState == hkpCharacterState::kState_Jumping
					|| moved->chrContext.hkState == hkpCharacterState::kState_InAir,
				moved->chrContext.hkState == hkpCharacterState::kState_OnGround,
				!s_landingGate.flight, s_cfg.hopCooldown)) {
			if (s_hopperLaunchMS < s_cfg.hopVelocity)
				s_hopperLaunchMS = s_cfg.hopVelocity;
			float hopGrace = HopperDynamics::RiseGrace(s_cfg.hopVelocity);
			if (s_jumpGrace < hopGrace) s_jumpGrace = hopGrace;
			hopperLaunch = BeginHopperLaunch(actor, moved) || hopperLaunch;
			if (s_cfg.dynamicsTrace)
				Log("hopper: contact rebound queued %.2fm/s", s_cfg.hopVelocity);
		}
		if (activeMove && moved && !s_cfg.hopper && !horseMove && s_hopperLaunchMS > 0)
			hopperLaunch = BeginHopperLaunch(actor, moved) || hopperLaunch;
		if (hopperLaunch && moved && s_cfg.dynamicsTrace)
			Log("hopper: native step state %u vz %.2fm/s support %u",
				moved->chrContext.hkState,
				moved->velocity.z / (70.0f * 0.0699219f),
				moved->surfaceInfo.supportedState);
		//normal character movement can replace proxy z after the sim callback; apply the
		//downhill cap after its final state update. jip setactorvelocity writes the havok
		//proxy at refObject+0x10; keep the controller's mirrored velocity in sync
		if (activeMove && moved && (s_roadFollowHk < 0 || s_landCaptureTime > 0 || s_landReboundPending)) {
			bool applied = false;
			if (s_roadFollowHk < 0 && s_landReboundTime <= 0 && s_jumpGrace <= 0) {
				float* stateVz = (float*)((UInt8*)moved + 0x4F8);
				if (*stateVz > s_roadFollowHk) {
					*stateVz = s_roadFollowHk;
					applied = true;
				}
				UInt8* proxy = *(UInt8**)((UInt8*)moved + 0x08);
				float* proxyVz = proxy ? (float*)(proxy + 0x18) : nullptr;
				if (proxyVz && *proxyVz > s_roadFollowHk) {
					*proxyVz = s_roadFollowHk;
					applied = true;
				}
			}
			LimitLandingDescent((UInt8*)moved);
			ApplyLandingRebound((UInt8*)moved);
			if (applied) s_dbgRoadPost++;
		}
		return moved;
	}

	bool ProbeRay(float x0, float y0, float z0, float x1, float y1, float z1,
		UInt32 filterInfo, float* outFrac, UInt32* outActorRefID,
		TESObjectREFR** outOwner, int* outMaterial, UInt8** outHkBody,
		NiVector3* outNormal, bool skipDriveBody, bool* outComplete, UInt32* outLandTextureID)
	{
		return SceneQueries::ProbeRay({s_hkBody, 0, nullptr, NiVector3(0, 0, 1),
										  LooseBodies::SeeThrough},
			{{x0, y0, z0}, {x1, y1, z1}, filterInfo, skipDriveBody},
			{outFrac, outActorRefID, outOwner, outMaterial, outHkBody, outNormal, outComplete,
				nullptr, nullptr, outLandTextureID});
	}

	static ::RiderFitness::Factors s_riderStep;

	static bool StepPatchDynamics(float dt, float forward, float left, float steering,
		float differentialSteering,
		float motorcycleRiderCommand, float motorcycleLateralG,
		float serviceBrake, float handbrake, float throttle,
		bool boost, float gradeAcceleration, float normalAcceleration, bool parkHold,
		float stabilityBrake, UInt32 stabilityBrakePatch, float driveScale)
	{
		DrivingDynamics::Parameters p = DynamicsParameters();
		p.rollingResistance *= FlatTyreFeel::RollingMultiplier(s_cfg, s_tyreDeflate);
		HordePickups::TuneBoost(s_vehRefID, p, boost);
		if (s_aiDriving) InsaneMode::ApplyOverdrive(s_vehRefID, p, boost);
		p.clutchCapacity *= driveScale;
		if (p.bicycle) {
			float catchup = 0, effort = Racing::PedalEffortScale(s_vehRefID, catchup);
			RaceCycle::ApplyEffort(p, effort, boost, catchup);
		}
		if (!p.bicycle && forward > 12 && throttle > 0 && serviceBrake < .05f && handbrake < .05f && !s_airborne)
			p.aeroDrag *= Racing::DragScale(s_vehRefID);
		RiderFitness::ScaleDynamics(p, s_riderStep);
		s_dynamics.forward = forward;
		s_dynamics.left = left;
		s_dynamics.yawRate = -s_fSpeedAlpha;
		s_dynamics.heading = 0;
		s_dynamics.positionX = s_dynamics.positionY = 0;
		DrivingDynamics::FrameInput input;
		input.dt = dt;
		input.steering = -steering;
		input.differentialSteering = differentialSteering;
		input.motorcycleRiderCommand = motorcycleRiderCommand;
		input.motorcycleLateralG = motorcycleLateralG;
		input.motorcycleHandlingPreset = EasyBikes::Preset(s_cfg);
		input.motorcycleFootDown = s_aiDriving ? 0 : MotorcycleDabWeight();
		bool riddenBike = p.motorcycle && !s_cfg.hoverBike && s_driving && !s_aiDriving
			&& !s_mountPhase && !s_cur->passiveMotion && !s_cur->flightAuthority
			&& !s_rollover && !s_hkRollover.active && !s_impactBailoutPending && !s_balanceBailoutPending;
		input.motorcycleAbs = riddenBike && !s_cur->motorcyclePitch.gestureArmed
			&& !s_cur->motorcyclePitch.stoppie && !s_cur->motorcyclePitch.raised;
		input.motorcycleDonutAllowed = riddenBike && !s_airborne && s_actions.reverse <= .05f;
		input.loadTargetLong = s_lastTireFx;
		input.loadTargetLat = s_lastTireFy;
		input.integrate = true;
		//a kick-propelled deck owns its longitudinal in DeckDynamics, the car
		//drivetrain stays out entirely
		input.drivetrain = !s_cfg.deckPropulsion;
		input.positivePowerAllowed = throttle != 0 || s_fWallNear;
		input.engineOn = s_engineOn;
		input.boost = boost;
		input.throttle = fabsf(throttle);
		input.brake = serviceBrake;
		input.handbrake = handbrake;
		input.driveDirection = throttle < 0 ? -1.0f : (throttle > 0 ? 1.0f : 0);
		if (s_cfg.paddleReverse && throttle < 0) {
			input.paddle = -throttle;
			input.throttle = 0;
		}
		input.gradeAcceleration = gradeAcceleration;
		input.normalAcceleration = normalAcceleration;
		input.parkHold = parkHold;
		input.neutral = s_actions.neutral;
		if (parkHold) SupportRide::ParkingGravity(input.externalAccelerationLong, input.externalAccelerationLat);
		input.stabilityBrake = stabilityBrake;
		input.stabilityBrakePatch = stabilityBrakePatch;
		if (s_cfg.monsterTruck) CarCrushClimb::TyreClimb(s_vehRefID, input.climbCapacity);
		if (p.motorcycle && EasyBikes::Preset(s_cfg) != DrivingDynamics::kHandlingSim)
			input.motorcycleTractionControl = 1.0f;
		//the sim preset drives without aids, wet or dry
		if (s_cfg.handlingPreset != DrivingDynamics::kHandlingSim) input.tractionAid = RoadWetness::TractionAid();
		input.tractionAidSlipQ = RoadWetness::g_tuning.tractionSlip;
		bool rolloverActive = s_rollover || s_hkRollover.active;
		//havok carries the grade and every other load the solver never commanded
		if (!s_airborne && !rolloverActive && dt > 0) input.observedAccelerationLong = -HkDriveDrain(forward, left) / dt;
		DrivingDynamics::PatchContactSetup contacts;
		contacts.measuredSuspensionLoad = HkActive() && !s_cfg.nativeTyreCollision;
		contacts.measuredLoadAuthority = SupportRide::Enabled();
		contacts.bicycle = p.bicycle;
		contacts.motorcycle = p.motorcycle;
		contacts.tandemRear = s_cfg.tandemRear != 0;
		contacts.airborne = s_airborne;
		contacts.rollover = s_rollover;
		contacts.physicalRollover = s_hkRollover.active;
		contacts.upDot = s_hkFrame.upDot;
		contacts.restLenF = s_cfg.restLenF;
		contacts.restLenR = s_cfg.restLenR;
		contacts.tyrePopped = s_tyrePopped;
		contacts.flatGrip = s_cfg.flatGrip;
		DrivingDynamics::PreparePatchContacts(input, contacts, {s_fPhHit, s_cur->springs.fWheelGnd, s_cur->springs.fWheelSupport, s_hkSuspN, s_cur->springs.fSuspF, s_cur->wheelSurfaceRuntime.wheelMu, s_cur->springs.fSpringLen, s_cur->springs.fLastLen});
		input.sprungMeasured = s_cfg.rideFrequencyHz > 0.05f
			&& !s_airborne && !rolloverActive
			&& !HkActive();
		return DrivetrainRuntime::Step(s_cur->drivetrain, s_dynamics, p, input,
			s_cfg, s_cur->audio.frame, s_cur->planarMotion.speed,
			{NotifySeatedRiderGear, ProfileAudio});
	}

	static bool QueueLandingResponse(const Config& c, float frontDistance,
		float rearDistance, float halfTrack)
	{
		return LandingRuntime::QueueResponse(s_cur->landing, s_airAttitude, c,
			s_cur->vehRefID, frontDistance, rearDistance, halfTrack, QueueVehicleDetonation);
	}

	static float ContactMaterialFriction(int material)
	{
		return WheelSurfaceRuntime::Friction(s_cfg, SurfaceClass(material));
	}

	void SampleSuspensionContacts(TESObjectREFR* veh, TESObjectREFR* ignore,
		UInt32 filterInfo, SuspensionContactFrame& frame)
	{
		ContactSampling::Sample(s_cur->contacts, veh, ignore, s_cfg, filterInfo, frame,
			{s_fAlpha, s_cur->springs.fAnchorF, s_cur->springs.fAnchorR, s_cur->springs.fGndZ,
				(s_cur == &s_playerSession && UsesWheelWidthGuard(s_cfg)) || (s_cfgGlobal.carCrush && CarCrushClimb::Supports(s_cfg))},
			{s_dbgGndStep, s_dbgMiss}, {CurrentSceneQueryContext, ContactMaterialFriction});
	}

	void UpdateSuspensionSprings(TESObjectREFR* veh, SuspensionContactFrame& frame,
		float dt, bool wheelEligible, float verticalSpeed, bool effects)
	{
		const Config& c = s_cfg;
		MountSuspension::Seed(s_cur->mountSuspension, s_cur->springs,
			s_cur->chassisPresentation, s_cur->contacts, c, veh, frame, s_tyreDeflate);
		bool authority = SuspensionSprings::BeginFrame(s_cur->springs, s_cur->contacts, c, veh, frame);
		for (int w = 0; w < 4; w++) {
			bool inhibited = w == 2 && c.bicycle && (s_airborne || s_rollover || s_jumpGrace > 0 || s_landingGate.flight || s_landingGate.candidate || s_landCaptureTime > 0 || s_landReboundTime > 0);
			auto result = SuspensionSprings::SolveWheel(s_cur->springs, s_cur->contacts,
				c, s_cur->mountSuspension, s_cur->chassisPresentation, frame, w, authority,
				{dt, veh->position.z, s_bodyOff, s_jumpGrace, HkActive(), wheelEligible, inhibited},
				s_tyreDeflate);
			if (effects) SuspensionSprings::PresentWheel(s_cur->springs, s_cur->chassisAttitude,
				s_cur->wheelSurfacePresentation, c, w, result, dt, verticalSpeed, s_jumpGrace);
		}
		SuspensionSprings::SolveTandem(s_cur->springs, s_cur->contacts, c,
			s_cur->mountSuspension, frame,
			{dt, veh->position.z, s_bodyOff, s_jumpGrace, HkActive(), wheelEligible, false});
		HkApplySuspension(veh, dt);
		SupportRide::PublishEvidence(s_cur->springs);
		TraceSuspensionBump(veh, dt);
	}

	namespace BoatRuntimeAccess {
		Physics ReadPhysics() { return {(hkpRigidBody*)s_hkBody, s_hkRoot, s_hkImpScale}; }
		bool Powered() { return s_engineOn && !s_cur->passiveMotion; }
		int HelmSide(std::uint32_t vehicleRefID) { return SteerIdleSide(vehicleRefID); }
		Motion ReadMotion()
		{
			return {s_hkFrame.fwdX * s_cur->planarMotion.fvWX + s_hkFrame.fwdY * s_cur->planarMotion.fvWY,
				s_hkFrame.leftX * s_cur->planarMotion.fvWX + s_hkFrame.leftY * s_cur->planarMotion.fvWY,
				s_fSpeedAlpha, s_fAlpha, s_dynamics.direction};
		}
		void Publish(const Feedback& feedback)
		{
			s_dynamics.forward = feedback.forward;
			s_dynamics.left = feedback.left;
			s_dynamics.yawRate = feedback.yawRate;
			s_dynamics.direction = feedback.direction;
			s_dynamics.gear = feedback.gear;
			s_dynamics.parkingBrake = feedback.parkingBrake;
			s_dynamics.engineOmega = feedback.engineOmega;
			s_cur->drivetrain.rpm = feedback.rpm;
			s_cur->planarMotion.speed = feedback.speed;
			s_cur->drivetrain.gear = static_cast<UInt8>(feedback.gear);
			s_cur->drivetrain.clutch = feedback.clutch;
			s_cur->drivetrain.torqueNorm = feedback.torque;
			s_cur->drivetrain.driveWheelMS = feedback.forward;
			s_heading = feedback.heading;
			s_airborne = feedback.airborne;
		}
		NiAVObject* Root() { return s_hkRoot; }
		LogMotion ReadLogMotion() { return {s_dynamics.forward, s_fVertVel}; }
	}

	static bool StepBoat(TESObjectREFR* veh, float dt, float throttle, float steer)
	{
		return BoatRuntime::Step(s_cur->boatMotion, s_cfg, veh, dt, throttle, steer);
	}

	struct VehicleStepContext {
		TESObjectREFR* vehicle;
		PlayerCharacter* player;
		Actor* actor;
		const Config& config;
		float dt;
		UInt32 filterInfo;
	};

	struct VehicleStepMotion {
		float sinHeading, cosHeading;
		float forward, left, horizontalSpeed;
		float absoluteForward, forwardSign, verticalSpeed;
	};

	static bool ResolveVehicleStepCollisions(const VehicleStepContext& context,
		VehicleStepMotion& motion, bool tyreContact, float& throttle, float& ffRoll)
	{
		TESObjectREFR* veh = context.vehicle;
		PlayerCharacter* pc = context.player;
		Actor* actor = context.actor;
		const Config& c = context.config;
		float dt = context.dt;
		UInt32 fi = context.filterInfo;
		float sinA = motion.sinHeading, cosA = motion.cosHeading;
		float velAbs = motion.absoluteForward, vxSign = motion.forwardSign;
		float& velX = motion.forward;
		float& velY = motion.left;
		float& headingVel = motion.horizontalSpeed;
		float& vzMS = motion.verticalSpeed;
		//bumper deflection, paired-height rays across the chassis, flipped in reverse.
		//world height rays read a steep support surface ahead as a wall
		if (SupportRide::OffLevel()) s_fWallNear = false;
		else {
			float dir = DrivingDynamics::ResolveWallProbeDirection(
				velX, throttle, s_wallProbeDirection);
			s_wallProbeDirection = dir;
			HoverGlideRuntime::Gate hoverGlideGate;
			if (s_cur->flightAuthority)
				HoverGlide::Abort(s_hoverGlide); //rigid shell owns lift and clearance
			else hoverGlideGate = HoverGlideRuntime::Advance(s_hoverGlide, veh, pc, c,
					 CurrentSceneQueryContext(), fi,
					 {sinA, cosA, velX, velY, dir, dt, s_cur->springs.fGndZ,
						 s_planePitchPrev, s_planeRollPrev, s_hoverMotion.height,
						 !s_airborne && s_fFrontGnd && s_fRearGnd,
						 s_cur->springs.fCalibrated && s_engineOn && !s_rollover
							 && !s_hkRollover.active && s_hkFollowLive});
			BumperProbe::Sweep probe;
			SceneQueries::Context bumperQuery = {s_hkBody, 0, nullptr, NiVector3(0, 0, 1),
				LooseBodies::SeeThrough};
			SupportRide::QueryUp(bumperQuery.up);
			BumperProbe::Scan(probe, veh, c, bumperQuery, fi,
				s_hoverGlide, hoverGlideGate, s_dbgWallActorReject,
				{sinA, cosA, dir, s_fPitchApply, s_planePitchPrev,
					velAbs, velX, throttle, dt, s_aiDriving});
			float frac;
			if (probe.destructionWorkKJ > 0) {
				float retain = RoadsideContact::Retain(probe.impactEnergyKJ, probe.destructionWorkKJ);
				//scaling published velocity does nothing to the body, take the momentum
				if (HkActive())
					HkApplySpeedChange(s_hkWorldObj, *(float*)(s_hkBody + 0x1AC),
						s_cur->planarMotion.fvWX * (retain - 1.0f), s_cur->planarMotion.fvWY * (retain - 1.0f), 0);
				s_cur->planarMotion.fvWX *= retain;
				s_cur->planarMotion.fvWY *= retain;
				s_fSpeedAlpha *= retain;
				TriggerCameraShake(0.34f, 0.24f, -dir, 0);
				Log("evt: PROP impact count %u energy %.1f work %.1f retain %.3f",
					probe.destroyedCount, probe.impactEnergyKJ, probe.destructionWorkKJ, retain);
			}
			BumperProbe::Finish(probe, hoverGlideGate);
			bool wallC = probe.wall.center;
			bool wallL = probe.wall.left;
			bool wallR = probe.wall.right;
			bool wasWallNear = s_fWallNear;
			s_fWallNear = probe.wall.blocked;
			if (s_fWallNear && !wasWallNear)
				Log("evt: WALL envelope dir %.0f cols %d hit %u%u%u dist %.1f/%.1f/%.1f z %.0f+%.0f width %.0f",
					dir, probe.wallColumns, wallL ? 1 : 0, wallC ? 1 : 0, wallR ? 1 : 0,
					probe.wall.leftDistance, probe.wall.centerDistance, probe.wall.rightDistance,
					probe.pfz, probe.height, probe.halfWidth);
			float wheelCast = 125.0f, wheelReach = 88.0f;
			float dWheelL = 4096.0f, dWheelR = 4096.0f;
			if (tyreContact && !s_rollover && s_tripCooldown <= 0
				&& velAbs > c.tripMinSpeed) {
				float wheelZ = probe.oz - 18.0f;
				if (ProbeRay(probe.ox + probe.lx * 68.0f, probe.oy + probe.ly * 68.0f, wheelZ,
						probe.ox + probe.lx * 68.0f + probe.bx * wheelCast, probe.oy + probe.ly * 68.0f + probe.by * wheelCast, wheelZ + probe.bz * wheelCast, fi, &frac))
					dWheelL = frac * wheelCast;
				if (ProbeRay(probe.ox - probe.lx * 68.0f, probe.oy - probe.ly * 68.0f, wheelZ,
						probe.ox - probe.lx * 68.0f + probe.bx * wheelCast, probe.oy - probe.ly * 68.0f + probe.by * wheelCast, wheelZ + probe.bz * wheelCast, fi, &frac))
					dWheelR = frac * wheelCast;
			}
			//wheelie climb assist: the proxy grinds kerb faces a reared front
			//wheel rolls over, a short face with a walkable top steps the bike up
			s_kerbClimbCooldown -= dt;
			//dev diagnostic: gate and probe values while a
			//wheelie is held so a refused kerb names the failing condition
			static float s_kerbDiag = 0;
			s_kerbDiag -= dt;
			bool kerbDiag = s_cur->cyclePresentation.wheelieTime > 0.02f && s_kerbDiag <= 0;
			if (kerbDiag) s_kerbDiag = 0.5f;
			if (kerbDiag)
				Log("kerb diag: wt %.2f dir %.0f vel %.2f wall %d air %d roll %d cd %.2f",
					s_cur->cyclePresentation.wheelieTime, dir, velAbs, s_fWallNear ? 1 : 0,
					s_airborne ? 1 : 0, s_rollover ? 1 : 0, s_kerbClimbCooldown);
			if (s_cur->cyclePresentation.wheelieTime > 0.1f && dir > 0 && velAbs > 0.8f
				&& !s_airborne && !s_rollover && !s_fWallNear
				&& s_kerbClimbCooldown <= 0) {
				//the followed wheel ground is the live datum, no fresh ray needed
				float curZ = s_cur->springs.fGndZ[0];
				for (int w = 1; w < 4; w++)
					if (s_cur->springs.fGndZ[w] > curZ) curZ = s_cur->springs.fGndZ[w];
				float kerbZ = curZ + 8.0f;
				float kerbCast = 105.0f;
				float faceDist = 4096.0f;
				if (ProbeRay(probe.ox, probe.oy, kerbZ, probe.ox + probe.bx * kerbCast,
						probe.oy + probe.by * kerbCast, kerbZ, fi, &frac))
					faceDist = frac * kerbCast;
				float lift = -1000.0f;
				float beyond = faceDist + 18.0f;
				if (faceDist < 95.0f
					&& ProbeRay(probe.ox + probe.bx * beyond, probe.oy + probe.by * beyond, curZ + 45.0f,
						probe.ox + probe.bx * beyond, probe.oy + probe.by * beyond, curZ - 10.0f, fi, &frac))
					lift = 45.0f - frac * 55.0f;
				if (kerbDiag)
					Log("kerb probe: face %.1f cur %.1f lift %.1f oz %.1f vz %.1f",
						faceDist, curZ, lift, probe.oz, veh->position.z);
				if (lift > 3.0f && lift < 24.0f) {
					if (HkActive()) {
						//pop just high enough to crest the face, momentum carries
						//it on, consumed by the hull launch site next frame
						float hop = sqrtf(2.0f * 19.6f * (lift + 8.0f) / 70.0f);
						if (s_hopperLaunchMS < hop) s_hopperLaunchMS = hop;
						s_kerbClimbCooldown = 0.6f;
						Log("evt: KERB hop %.2fm/s lift %.1f face %.1f",
							hop, lift, faceDist);
					} else if (actor) {
						NiVector3 step = veh->position;
						step.z += lift + 2.0f;
						TeleportActor(actor, step);
						s_kerbClimbCooldown = 0.35f;
						Log("evt: KERB climb %.1f face %.1f", lift, faceDist);
					}
				}
			}
			auto wall = WallResponse::Resolve(s_cur->wallResponse, veh, c, probe,
				{s_cur->planarMotion.fvWX, s_cur->planarMotion.fvWY, s_fSpeedAlpha}, {sinA, cosA, dir, dt, !(s_cur->flightAuthority && UsesHoverBikeThrusters(c))},
				{s_dbgWall, s_dbgRampReject},
				{[]() { return DrivingDynamics::YawInertia(DynamicsParameters()); },
					ExposedEngineFx::Impact, QueueVehicleDetonation, RespondToDrivingImpact});
			if (!wall.continuation) return false;
			if (wall.impact) {
				s_cur->chassisPresentation.fCarPitch = 0;
				s_fStuckFrames = 0;
				ResetDynamicsTyreMemory();
			}
			if (tyreContact && !s_fWallNear && !s_rollover && s_tripCooldown <= 0
				&& velAbs > c.tripMinSpeed) {
				bool clipL = dWheelL < wheelReach && dWheelR > dWheelL + 28.0f && probe.dBumperL > wheelReach;
				bool clipR = dWheelR < wheelReach && dWheelL > dWheelR + 28.0f && probe.dBumperR > wheelReach;
				if (clipL || clipR) {
					float hit = clipL ? dWheelL : dWheelR;
					float other = clipL ? dWheelR : dWheelL;
					float speedPart = (velAbs - c.tripMinSpeed) / 12.0f;
					if (speedPart > 1) speedPart = 1;
					float isolation = (other - hit) / 70.0f;
					if (isolation > 1) isolation = 1;
					float slipPart = fabsf(velY) / 8.0f;
					if (slipPart > 1) slipPart = 1;
					float sideLoad = clipL ? s_cur->drivetrain.tireLoadLeft : 1.0f - s_cur->drivetrain.tireLoadLeft;
					float loadPart = (sideLoad - 0.45f) / 0.3f;
					if (loadPart < 0) loadPart = 0;
					else if (loadPart > 1) loadPart = 1;
					float score = speedPart * 0.55f + isolation * 0.25f + slipPart * 0.15f + loadPart * 0.12f;
					if (score > s_dbgTripScore) s_dbgTripScore = score;
					if (score >= c.tripThreshold) {
						int wheel = velX >= 0 ? (clipL ? 0 : 1) : (clipL ? 2 : 3);
						BeginRollover(wheel, clipL ? 1.0f : -1.0f, velAbs, score, s_fRollApply - ffRoll, "wheel");
					}
				}
			}
		}

		vzMS = 0;
		{
			float vx = veh->position.x - s_fLastX, vy = veh->position.y - s_fLastY, vz = veh->position.z - s_fLastZ;
			s_fLastX = veh->position.x;
			s_fLastY = veh->position.y;
			s_fLastZ = veh->position.z;
			float trueHoriz = sqrtf(vx * vx + vy * vy) / 70.0f / dt;
			float trueVel = sqrtf(vx * vx + vy * vy + vz * vz) / 70.0f / dt;
			vzMS = vz / 70.0f / dt;
			s_trueHorizMS = trueHoriz;
			s_trueVzMS = vzMS;
			s_trueWX = vx / 70.0f / dt;
			s_trueWY = vy / 70.0f / dt;
			headingVel = sqrtf(s_cur->planarMotion.fvWX * s_cur->planarMotion.fvWX + s_cur->planarMotion.fvWY * s_cur->planarMotion.fvWY);
			float crashMinMS = c.crashMinSpeed / 70.0f;
			if (crashMinMS < 10.0f) crashMinMS = 10.0f;
			bool impactResponse = false;
			//under rigid flight the shell braking against geometry is the intended
			//response, never a car crash
			//a live body's speed is its own readback and its ref trails it by whole passes
			bool blocked = !HkActive() && !s_cur->flightAuthority && !s_fWallNear && s_jumpGrace <= 0
				&& headingVel > crashMinMS && trueHoriz < headingVel * 0.4f;
			bool abrupt = s_prevTrueVel > crashMinMS && trueHoriz < s_prevTrueVel * 0.45f
				&& s_prevTrueVel - trueHoriz > 6.0f;
			if (blocked) {
				if (!s_crashFrames && abrupt) {
					s_crashFrames = 1;
					s_crashSpeed = s_prevTrueVel < headingVel ? s_prevTrueVel : headingVel;
				} else if (s_crashFrames && ++s_crashFrames >= 2) {
					if (s_fCollTimer <= 0) {
						QueueCollisionDamage(s_crashSpeed);
					}
					//no defensible ray owner or material here, generic only
					VehicleImpact::Contact blockedHit;
					blockedHit.inwardSpeed = s_crashSpeed;
					blockedHit.energyKJ = 0.5f * c.mass * s_crashSpeed * s_crashSpeed * 0.001f;
					blockedHit.x = veh->position.x;
					blockedHit.y = veh->position.y;
					blockedHit.z = veh->position.z;
					VehicleImpact::SubmitContact(blockedHit);
					float actualWX = vx / 70.0f / dt, actualWY = vy / 70.0f / dt;
					float impactCmd = headingVel;
					float rejectX = s_cur->planarMotion.fvWX - actualWX, rejectY = s_cur->planarMotion.fvWY - actualWY;
					float rejectLen = sqrtf(rejectX * rejectX + rejectY * rejectY);
					float normalX, normalY;
					if (rejectLen > 0.1f) {
						normalX = rejectX / rejectLen;
						normalY = rejectY / rejectLen;
					} else {
						normalX = s_cur->planarMotion.fvWX / headingVel;
						normalY = s_cur->planarMotion.fvWY / headingVel;
					}
					float impactFrac = (s_crashSpeed - 10.0f) / 20.0f;
					if (impactFrac < 0) impactFrac = 0;
					else if (impactFrac > 1) impactFrac = 1;
					DrivingDynamics::PlanarImpact response = DrivingDynamics::ResolvePlanarImpact(
						s_cur->planarMotion.fvWX, s_cur->planarMotion.fvWY, normalX, normalY, 0.06f, 0.72f, 1.0f);
					if (!response.valid) {
						Log("evt: IMPACT response invalid, stopping vehicle");
						s_cur->planarMotion.fvWX = s_cur->planarMotion.fvWY = 0;
						s_crashFrames = 0;
						s_crashSpeed = 0;
					} else {
						s_cur->planarMotion.fvWX = response.velocityX;
						s_cur->planarMotion.fvWY = response.velocityY;
					}
					headingVel = sqrtf(s_cur->planarMotion.fvWX * s_cur->planarMotion.fvWX + s_cur->planarMotion.fvWY * s_cur->planarMotion.fvWY);
					float hitSide = -cosA * normalX + sinA * normalY;
					//no ray geometry here, so no defensible torque arm: the planar response
					//stays mass-only
					s_fPitchVel -= vxSign * (1.44f + impactFrac * 2.56f);
					s_fRollVel += hitSide * (0.4f + impactFrac * 0.8f);
					if (s_cur == &s_playerSession && !s_cur->passiveMotion) {
						DrivingCameraMotion::ImpactImpulse(s_cfg, impactFrac, hitSide);
					}
					float shakeMult = 0.55f + impactFrac * 1.10f;
					float shakeTime = 0.25f + impactFrac * 0.40f;
					TriggerCameraShake(shakeMult, shakeTime, -vxSign, hitSide);
					if (!RespondToDrivingImpact(veh, impactFrac)) return false;
					impactResponse = true;
					Log("evt: IMPACT blocked cmd %.1f actual %.1f vel %.1f out %.1f rebound %.1f tangent %.1f shake %.2f/%.2f dmg %u",
						impactCmd, trueHoriz, s_crashSpeed, headingVel, response.rebound,
						response.tangent, shakeMult, shakeTime, s_fCollTimer <= 0 ? 1 : 0);
					s_crashFrames = 0;
					s_crashSpeed = 0;
				}
			} else {
				s_crashFrames = 0;
				s_crashSpeed = 0;
			}
			s_prevTrueVel = trueHoriz;
			if (impactResponse) {
				s_realityFrames = 0;
				s_pushUX = s_pushUY = 0;
				s_fStuckFrames = 0;
				ResetDynamicsTyreMemory();
			} else {
				if (trueVel > 0.5f && headingVel > trueVel * 1.2f) {
					s_realityFrames++;
					if (s_realityFrames >= 3) {
						float target = trueVel * 1.2f;
						float scale = target / headingVel;
						s_cur->planarMotion.fvWX *= scale;
						s_cur->planarMotion.fvWY *= scale;
						headingVel = target;
						s_dbgRealityCuts++;
					}
				} else s_realityFrames = 0;
				float velocityDiff = headingVel - trueVel;
				if (headingVel > 0.3f && velocityDiff > 0.3f + trueVel * 0.25f) {
					if (!s_fWallNear) {
						s_pushUX = (s_cur->planarMotion.fvWX / headingVel) * velocityDiff * 70.0f * 0.2f;
						s_pushUY = (s_cur->planarMotion.fvWY / headingVel) * velocityDiff * 70.0f * 0.2f;
					} else if (headingVel > 8.0f) {
						s_fStuckFrames++;
						if (s_fStuckFrames > 3) {
							s_cur->planarMotion.fvWX *= -0.3f;
							s_cur->planarMotion.fvWY *= -0.3f;
							QueueCollisionDamage(fabsf(velX));
							VehicleImpact::Contact stuckHit;
							stuckHit.inwardSpeed = fabsf(velX);
							stuckHit.energyKJ = 0.5f * c.mass * velX * velX * 0.001f;
							stuckHit.x = veh->position.x;
							stuckHit.y = veh->position.y;
							stuckHit.z = veh->position.z;
							VehicleImpact::SubmitContact(stuckHit);
							s_cur->chassisPresentation.fCarPitch = 0;
							s_fStuckFrames = 0;
						}
					}
				} else s_fStuckFrames = 0;
			}
		}
		velX = sinA * s_cur->planarMotion.fvWX + cosA * s_cur->planarMotion.fvWY;
		velY = -cosA * s_cur->planarMotion.fvWX + sinA * s_cur->planarMotion.fvWY;

		if (actor) {
			ResetFallTime(actor);
			SetAngleZ(actor, actor->rotation.x, actor->rotation.y, s_fAlpha);
		}
		s_heading = s_fAlpha;
		s_cur->planarMotion.speed = velX * 70.0f;
		return true;
	}

	using VehicleStepGeometry = RoadSupportRuntime::Geometry;

	struct VehicleStepSupport {
		SuspensionContactFrame suspensionFrame;
		DrivingDynamics::AirborneContact airContact;
		bool railActive = 0;
		float planePitch = 0;
		float planeRoll = 0;
		float contactPitch = 0;
		float contactRoll = 0;
		float tpTerr = 0;
		float trTerr = 0;
		bool airContactValid = 0;
		float releaseSupport[4] = {};
		float releaseForce[4] = {};
		float releaseVelocity[4] = {};
	};

	static void SampleVehicleStepSupport(const VehicleStepContext& context,
		float vzMS, bool selfRightingAttitude, VehicleStepGeometry& geometry,
		VehicleStepSupport& support)
	{
		TESObjectREFR* veh = context.vehicle;
		PlayerCharacter* pc = context.player;
		const Config& c = context.config;
		float dt = context.dt;
		UInt32 fi = context.filterInfo;
		float& dynamicsFront = geometry.dynamicsFront;
		float& dynamicsRear = geometry.dynamicsRear;
		float& dynamicsHalfTrack = geometry.dynamicsHalfTrack;
		auto& planePitch = support.planePitch;
		auto& planeRoll = support.planeRoll;
		auto& contactPitch = support.contactPitch;
		auto& contactRoll = support.contactRoll;
		auto& tpTerr = support.tpTerr;
		auto& trTerr = support.trTerr;
		auto& airContactValid = support.airContactValid;
		auto& releaseSupport = support.releaseSupport;
		auto& releaseForce = support.releaseForce;
		auto& releaseVelocity = support.releaseVelocity;
		auto& suspensionFrame = support.suspensionFrame;
		auto& airContact = support.airContact;
		//suspension, springs measured from the simulated body datum, not the actor
		geometry.dynamicsFront = EffectiveDynamicsFrontDistance(c);
		geometry.dynamicsRear = EffectiveDynamicsRearDistance(c);
		geometry.dynamicsHalfTrack = c.bicycle ? 0 : EffectiveDynamicsHalfTrack(c);
		geometry.dynamicsWheelbase = dynamicsFront + dynamicsRear;
		geometry.dynamicsTrack = dynamicsHalfTrack * 2.0f;
		auto calibration = RoadSupportRuntime::Prepare(s_cur->roadSupport, s_cur->springs,
			s_cur->mountSuspension, s_cur->chassisPresentation, s_cur->contacts, c,
			{veh, pc, geometry, s_fAlpha, dt, fi}, {CurrentSceneQueryContext});
		if (calibration.calibrated) {
			s_bodyOff = 0;
			s_fVertVel2 = 0;
			s_fVertAcc = 0;
			s_iStuck = false;
			s_hoverAscend = 0;
			s_hoverVertCmd = 0;
			RoadSupportRuntime::Commit(s_cur->springs, s_cur->mountSuspension, calibration);
		}
		SampleSuspensionContacts(veh, pc, fi, suspensionFrame);
		s_cur->contacts.recoveryGroundFrame = DrivablesFrame();
		UInt8** groundBody = suspensionFrame.body;
		float* pg = suspensionFrame.ground;
		bool* ph = suspensionFrame.hit;
		UInt8** tandemBody = suspensionFrame.tandemBody;
		int* tandemMaterial = suspensionFrame.tandemMaterial;
		support.railActive = suspensionFrame.railActive;
		support.planePitch = suspensionFrame.planePitch;
		support.planeRoll = suspensionFrame.planeRoll;
		support.contactPitch = suspensionFrame.contactPitch;
		support.contactRoll = suspensionFrame.contactRoll;
		support.tpTerr = s_tpPrev;
		support.trTerr = s_trPrev;
		support.airContactValid = false;
		bool wasClearAir = s_landingGate.clearAir;
		float clearGap = -1, clearReach = -1;
		s_landingGate.clearAir = s_landingGate.flight;
		s_landingGate.groundGap = -1;
		if (s_landingGate.flight) {
			float highestGround = -1000000.0f;
			UInt32 groundHits = 0;
			for (int w = 0; w < 4; w++) {
				if (!ph[w]) continue;
				if (pg[w] > highestGround) highestGround = pg[w];
				groundHits++;
			}
			if (groundHits) {
				float groundGap = veh->position.z - highestGround;
				float halfHeight = c.dynamicsCGHeight > 10.0f ? c.dynamicsCGHeight : 42.0f;
				//a havok body lands in its real pose, the integrated attitude only drives presentation
				const float* body = HkActive() && s_hkRoot ? &s_hkRoot->m_transformWorld.rotate.cr[0][0] : nullptr;
				airContact = DrivingDynamics::EvaluateAirborneContact(
					body ? DrivingDynamics::BodyAttitude(body, s_airAttitude) : s_airAttitude,
					groundGap, vzMS, dynamicsFront, dynamicsRear,
					dynamicsHalfTrack, halfHeight, selfRightingAttitude);
				airContactValid = true;
				float reach = body ? DrivingDynamics::HullReachBelow(body[6], body[7], body[8],
										 (std::max)(dynamicsFront, dynamicsRear), dynamicsHalfTrack, halfHeight)
								   : airContact.contactGap;
				s_landingGate.clearAir = groundGap > reach + DrivingDynamics::kClearAirMargin;
				clearGap = groundGap;
				clearReach = reach;
				s_landingGate.groundGap = groundGap;
				s_dbgAirUp = airContact.upDot;
				s_dbgAirGap = groundGap;
				s_dbgAirContactGap = airContact.contactGap;
			}
		}
		if (s_cur == &s_playerSession && s_landingGate.clearAir != wasClearAir)
			Log("evt: CLEAR AIR %s gap %.0f reach %.0f up %.2f", s_landingGate.clearAir ? "enter" : "leave",
				clearGap, clearReach, s_hkFrame.upDot);
		bool airWheelEligible = !s_landingGate.flight || !airContactValid
			|| airContact.wheelEligible;
		//pass 2: plane-relative spring lengths
		for (int w = 0; w < 4; w++) {
			releaseSupport[w] = s_cur->springs.fWheelSupport[w];
			releaseForce[w] = s_cur->springs.fSuspF[w];
			float springStep = s_cur->springs.fLastLen[w] - s_cur->springs.fSpringLen[w];
			if (springStep > 4.0f) springStep = 4.0f;
			else if (springStep < -4.0f) springStep = -4.0f;
			releaseVelocity[w] = dt > 0.001f ? springStep / dt : 0;
		}
		UpdateSuspensionContactShadow(veh, pc, fi, dt);
		UpdateSuspensionSprings(veh, suspensionFrame, dt,
			airWheelEligible, vzMS, true);
		if (s_cur->springs.suspensionAuthorityValid) {
			planePitch = suspensionFrame.planePitch;
			planeRoll = suspensionFrame.planeRoll;
			contactPitch = suspensionFrame.contactPitch;
			contactRoll = suspensionFrame.contactRoll;
			tpTerr = s_tpPrev;
			trTerr = s_trPrev;
		}
		WheelSurfaceRuntime::Advance(s_cur->wheelSurfaceRuntime, s_cur->audio, s_cfg,
			s_dynamics, suspensionFrame, dt);
		unsigned groundedWheels = 0, dustyWheels = 0;
		for (int w = 0; w < 4; w++) {
			if (!suspensionFrame.hit[w]) continue;
			++groundedWheels;
			if (suspensionFrame.material[w] == kHavokDirt || suspensionFrame.material[w] == kHavokSand) ++dustyWheels;
		}
		VehicleDirt::Drive(veh->refID, veh->position.x, veh->position.y, veh->position.z, dustyWheels, groundedWheels, dt);
		UpdateSkidMarks(veh, c, dt, groundBody, tandemBody, tandemMaterial);
	}

	struct VehicleStepLanding {
		bool landedThisFrame;
		float carrierForward, carrierLeft;
		bool continuation = true;
	};

	static VehicleStepLanding AdvanceVehicleStepLanding(const VehicleStepContext& context,
		const VehicleStepGeometry& geometry, VehicleStepSupport& support,
		VehicleStepMotion& motion, bool selfRightingAttitude, bool stabilizedAttitude,
		float inclineAngle)
	{
		TESObjectREFR* veh = context.vehicle;
		Actor* actor = context.actor;
		const Config& c = context.config;
		float dt = context.dt;
		float sinA = motion.sinHeading;
		float cosA = motion.cosHeading;
		float& velX = motion.forward;
		float& velY = motion.left;
		float& headingVel = motion.horizontalSpeed;
		float& vzMS = motion.verticalSpeed;
		float dynamicsFront = geometry.dynamicsFront;
		float dynamicsRear = geometry.dynamicsRear;
		float dynamicsHalfTrack = geometry.dynamicsHalfTrack;
		float dynamicsWheelbase = geometry.dynamicsWheelbase;
		float dynamicsTrack = geometry.dynamicsTrack;
		auto& airContact = support.airContact;
		auto& airContactValid = support.airContactValid;
		auto& contactPitch = support.contactPitch;
		auto& contactRoll = support.contactRoll;
		auto& releaseSupport = support.releaseSupport;
		auto& releaseForce = support.releaseForce;
		auto& releaseVelocity = support.releaseVelocity;
		auto& ph = support.suspensionFrame.hit;
		//a rail the board grinds is ground under both trucks, whatever the probes found
		bool railSupport = DeckGrindRuntime::Active();
		s_fFrontGnd = s_cur->springs.fWheelGnd[0] || s_cur->springs.fWheelGnd[1] || railSupport;
		s_fRearGnd = s_cur->springs.fWheelGnd[2] || s_cur->springs.fWheelGnd[3] || railSupport;
		if (s_fFrontGnd) s_fFrontGrace = 0.35f;
		else s_fFrontGrace -= dt;
		if (s_fRearGnd) s_fRearGrace = 0.35f;
		else s_fRearGrace -= dt;
		bool chassisContact = s_landingGate.flight && airContactValid
			&& airContact.chassisContact;
		if (chassisContact) s_dbgAirChassis++;
		bool wheelContact = s_fFrontGnd || s_fRearGnd;
		s_airborne = !wheelContact && !chassisContact;
		float carrierForward = velX, carrierLeft = velY;
		if (wheelContact && !s_rollover)
			DrivingDynamics::PlaneCarrierInput(velX, velY, contactPitch, contactRoll,
				carrierForward, carrierLeft);
		//the controller projects horizontal input onto its support plane; invert that
		//projection so the road-surface velocity from the solver survives the handoff
		s_moveWX = (sinA * carrierForward - cosA * carrierLeft) * 70.0f;
		s_moveWY = (cosA * carrierForward + sinA * carrierLeft) * 70.0f;
		float supportTotal = s_cur->springs.fWheelSupport[0] + s_cur->springs.fWheelSupport[1]
			+ s_cur->springs.fWheelSupport[2] + s_cur->springs.fWheelSupport[3];
		if (railSupport && supportTotal < 1.0f) supportTotal = 1.0f;
		float candidateAge = s_landingGate.contactTime;
		bool landingContact = wheelContact || chassisContact;
		bool landingBothAxles = chassisContact || (s_fFrontGnd && s_fRearGnd);
		float landingSupport = chassisContact && supportTotal < 0.36f ? 0.36f : supportTotal;
		DrivingDynamics::LandingContactEvent contactEvent = IsVtolAircraft(c)
				&& s_cur->flightAuthority && !s_cur->passiveMotion
			? DrivingDynamics::kLandingContactNone
			: DrivingDynamics::AdvanceLandingContact(
				  s_landingGate, landingContact, landingBothAxles, landingSupport, dt);
		bool freshPlane = ph[0] && ph[1] && ph[2] && ph[3];
		float landingVz = freshPlane ? DrivingDynamics::SurfaceNormalSpeed(vzMS, velX, velY, contactPitch, contactRoll) : vzMS;
		if (c.deckPropulsion && contactEvent == DrivingDynamics::kLandingContactCandidate && SupportRide::Engaged() && SupportRide::Touching()) {
			NiVector3 n;
			SupportRide::QueryUp(n);
			landingVz = s_trueWX * n.x + s_trueWY * n.y + vzMS * n.z;
		}
		LandingDamage::Result landingDamage = TrackLandingDamage(veh, contactEvent, landingVz, dt, landingContact);
		bool landedThisFrame = false;
		if (contactEvent == DrivingDynamics::kLandingContactTakeoff) {
			float commandedHoriz = sqrtf(s_cur->planarMotion.fvWX * s_cur->planarMotion.fvWX + s_cur->planarMotion.fvWY * s_cur->planarMotion.fvWY);
			if (DrivingDynamics::Finite(s_trueHorizMS)
				&& DrivingDynamics::Finite(s_trueWX) && DrivingDynamics::Finite(s_trueWY)
				&& commandedHoriz > 2.0f && s_trueHorizMS > commandedHoriz * 0.65f
				&& s_trueHorizMS < commandedHoriz * 1.35f && s_trueHorizMS < 60.0f) {
				s_cur->planarMotion.fvWX = s_trueWX;
				s_cur->planarMotion.fvWY = s_trueWY;
				headingVel = s_trueHorizMS;
				velX = sinA * s_cur->planarMotion.fvWX + cosA * s_cur->planarMotion.fvWY;
				velY = -cosA * s_cur->planarMotion.fvWX + sinA * s_cur->planarMotion.fvWY;
				carrierForward = velX;
				carrierLeft = velY;
				s_moveWX = s_cur->planarMotion.fvWX * 70.0f;
				s_moveWY = s_cur->planarMotion.fvWY * 70.0f;
				s_cur->planarMotion.speed = velX * 70.0f;
				Log("evt: AIR carrier cmd %.1f actual %.1f world %.1f/%.1f",
					commandedHoriz, s_trueHorizMS, s_trueWX, s_trueWY);
			}
			if (s_cur == &s_playerSession && !s_cur->passiveMotion && !s_cfg.hopper) {
				DrivingCameraMotion::TrackFlight(velX, headingVel, s_cur->planarMotion.fvWX, s_cur->planarMotion.fvWY, s_fAlpha);
			}
			s_airDur = 0;
			s_airSpd = fabsf(s_cur->planarMotion.speed);
			s_airTerr = contactPitch;
			s_landCandidateImpact = LandingImpact();
			s_landReboundPending = false;
			s_landReboundHk = 0;
			ChassisAttitude::BeginFlight(s_cur->chassisAttitude, c,
				{releaseSupport, releaseForce, releaseVelocity},
				{dynamicsRear, dynamicsWheelbase, dynamicsTrack, vzMS,
					s_aiDriving, selfRightingAttitude, stabilizedAttitude});
		}
		if (contactEvent == DrivingDynamics::kLandingContactAbort) {
			s_landCandidateImpact = LandingImpact();
			if (s_airDur > 0.1f)
				Log("evt: LAND abort %.2fs support lost", candidateAge);
		}
		bool responseSeparated = s_airborne && supportTotal <= 0.02f
			&& !s_landReboundPending;
		if (DrivingDynamics::AdvanceLandingResponseSeparation(
				s_landResponse, responseSeparated, dt)) {
			float usedKJ = 0.5f * c.mass * s_landResponse.reboundSpeedSquared * 0.001f;
			float budgetKJ = 0.5f * c.mass
				* DrivingDynamics::LandingResponseBudgetSpeedSquared(s_landResponse) * 0.001f;
			Log("evt: LAND response rearmed impact %.1f energy %.1f/%.1fkJ",
				s_landResponse.servicedImpact, usedKJ, budgetKJ);
		}
		if (!s_landingGate.flight) s_airDur = 0;
		else if (s_airborne) s_airDur += dt;
		JumpSlowMotion::Advance(s_cur->jumpSlowMotion, s_cfg,
			{s_cur->passiveMotion, s_aiDriving, s_airborne,
				s_rollover || s_hkRollover.active || (HkActive() && SupportRide::Up(s_hkFrame.upDot) < 0.6f && !DrivingDynamics::InClearAir(s_landingGate)), s_airDur, s_fVertVel,
				s_landingGate.groundGap >= 0 ? s_landingGate.groundGap / 70.0f : -1.0f},
			dt);
		LandingRuntime::Capture(s_cur->landing, c, s_airAttitude,
			{s_cur->springs.fSpringLen, s_cur->springs.fWheelGnd, s_fFrontGnd, s_fRearGnd, chassisContact,
				supportTotal, airContactValid, airContact, s_dbgAirGap},
			contactEvent, landingVz, headingVel);
		if (contactEvent == DrivingDynamics::kLandingContactCommit) {
			s_landImpact = s_landCandidateImpact;
			if (s_cfg.whip) {
				float landVelX = s_cur->planarMotion.fvWX * s_hkFrame.fwdX + s_cur->planarMotion.fvWY * s_hkFrame.fwdY;
				float landVelY = s_cur->planarMotion.fvWX * s_hkFrame.leftX + s_cur->planarMotion.fvWY * s_hkFrame.leftY;
				MotorcycleWhip::Land(atan2f(landVelY, fabsf(landVelX) > 2.5f ? fabsf(landVelX) : 2.5f));
			}
			//the hopper's touchdown is the solver contact in HopperRuntime, the gate only ends a tumble
			if (s_cfg.hopper && s_landImpact.tumbled) {
				HopperDynamics::Land(s_hopperBounce);
				s_hopperLaunchMS = 0;
			}
			if (s_cur == &s_playerSession && !s_cur->passiveMotion)
				DrivingCameraMotion::StopTrajectory();
			bool landingResponse = !s_cfg.hopper && QueueLandingResponse(c, dynamicsFront, dynamicsRear, dynamicsHalfTrack);
			float impact = s_landImpact.severity;
			constexpr float kGroundAttitudeRateScale = 1.0f / 8.0f;
			s_fPitchApply = WrapDegrees(s_airAttitude.pitch + s_airPresentation.pitchJiggle);
			s_fRollApply = WrapDegrees(s_airAttitude.roll + s_airPresentation.rollJiggle);
			s_fPitchVel = (s_airAttitude.pitchRate + s_airPresentation.pitchJiggleRate)
				* kGroundAttitudeRateScale * 0.8f;
			s_fRollVel = (s_airAttitude.rollRate + s_airPresentation.rollJiggleRate)
				* kGroundAttitudeRateScale;
			s_airPresentation.pitchJiggle = s_airPresentation.rollJiggle = 0;
			s_airPresentation.pitchJiggleRate = s_airPresentation.rollJiggleRate = 0;
			s_airPresentation.flight = false;
			if (s_landImpact.tumbled && AllowsSyntheticRollover(c)) {
				s_landImpact.pitch = s_airAttitude.pitch;
				s_landImpact.roll = s_airAttitude.roll;
				s_landImpact.pitchRate = s_airAttitude.pitchRate;
				s_landImpact.rollRate = s_airAttitude.rollRate;
				BeginAirRollover(s_landImpact, headingVel);
			}
			if (impact > 0 && s_cur == &s_playerSession && !s_cur->passiveMotion
				&& !(s_cfg.hopper && HopperDynamics::RoutineLanding(s_cfg.hopVelocity, s_landImpact.vertical))) {
				DrivingCameraMotion::AddLandingKick(2.0f + impact * 5.0f, -7.0f);
			}
			if (s_landImpact.flight > 0.1f) {
				const char* axleName = s_landImpact.axle < 0 ? "F" : (s_landImpact.axle > 0 ? "R" : "B");
				const char* sideName = s_landImpact.side < 0 ? "L" : (s_landImpact.side > 0 ? "R" : "B");
				Log("evt: AIR %.2fs spd %.0f terr %.2f", s_landImpact.flight, s_airSpd, s_airTerr);
				Log("evt: LAND commit %.2fs vz %.1f axle %s%s pose %.1f/%.1f rate %.1f/%.1f E %.1fkJ sev %.2f chassis %u bot %u tumble %u veh %08X camera %u",
					candidateAge + dt, -s_landImpact.vertical, axleName, sideName,
					s_airAttitude.pitch, s_airAttitude.roll,
					s_airAttitude.pitchRate, s_airAttitude.rollRate,
					s_landImpact.energyKJ, s_landImpact.severity,
					s_landImpact.chassis ? 1 : 0, s_landImpact.bottomed ? 1 : 0,
					s_landImpact.tumbled ? 1 : 0, s_vehRefID,
					s_cur == &s_playerSession && !s_cur->passiveMotion ? 1u : 0u);
			}
			float dustPulse = 0.55f + s_landImpact.severity * 0.95f;
			for (int w = 0; w < 4; w++)
				if (s_dynamics.patch[w].supported)
					WheelSurfaceFx::TriggerPulse(s_tireFxPulse[w], dustPulse);
			landedThisFrame = true;
			s_cur->deckRide.flipTime = 0;
			if (s_cfg.deckPropulsion) {
				if (s_aiDriving) DeckAnim::NotifyLanding(s_deckAnim, s_landImpact.severity);
				else DeckAnim::NotifyLanding(s_landImpact.severity);
			}
			if (s_cfg.hopper) {
				s_landCaptureTime = 0;
				s_landCaptureHk = 0;
				s_landReboundHk = s_landReboundTime = 0;
				s_landReboundPending = false;
			} else if (landingResponse) {
				s_landCaptureTime = 0;
				s_landCaptureHk = 0;
			} else {
				s_landCaptureTime = 0.65f;
				s_landReboundHk = s_landReboundTime = 0;
				s_landReboundPending = false;
			}
			s_landCandidateImpact = LandingImpact();
		}
		LandingRuntime::Settle(s_cur->landing,
			s_airborne, s_fFrontGnd, s_fRearGnd, supportTotal, dt);
		if (s_cur == &s_playerSession) {
			JumpJudge::Frame jump;
			jump.riding = !s_cur->passiveMotion && !s_aiDriving && HkActive() && s_hkRoot;
			jump.takeoff = contactEvent == DrivingDynamics::kLandingContactTakeoff;
			jump.touchdown = contactEvent == DrivingDynamics::kLandingContactCommit;
			jump.contact = contactEvent == DrivingDynamics::kLandingContactCandidate;
			jump.x = veh->position.x;
			jump.y = veh->position.y;
			jump.z = veh->position.z;
			jump.rotation = s_hkRoot ? &s_hkRoot->m_transformWorld.rotate.cr[0][0] : nullptr;
			jump.planarSpeed = sqrtf(s_cur->planarMotion.fvWX * s_cur->planarMotion.fvWX
				+ s_cur->planarMotion.fvWY * s_cur->planarMotion.fvWY);
			jump.impactSpeed = jump.contact ? s_landCandidateImpact.vertical : s_landImpact.vertical;
			float groundNormal[3];
			if (freshPlane) {
				float tp = tanf(contactPitch), tr = tanf(contactRoll);
				float length = sqrtf(1.0f + tp * tp + tr * tr);
				groundNormal[0] = -(tp * s_hkFrame.fwdX + tr * s_hkFrame.leftX) / length;
				groundNormal[1] = -(tp * s_hkFrame.fwdY + tr * s_hkFrame.leftY) / length;
				groundNormal[2] = 1.0f / length;
				jump.groundNormal = groundNormal;
			}
			jump.airborne = supportTotal <= 0.001f;
			jump.scraped = s_hkLastTouchAge < 0.05f;
			jump.crashed = s_rollover || s_hkRollover.active || s_impactBailoutPending;
			jump.slowmo = s_cur->jumpSlowMotion.slowmoOn;
			jump.dt = dt;
			JumpJudge::Result verdict;
			if (JumpReadout::Update(jump, s_cfgGlobal.speedUnits == 0, verdict) && s_cfg.deckPropulsion)
				DeckTricksRuntime::Judged(verdict);
			LoopJudge::Frame loop;
			loop.riding = jump.riding;
			loop.x = jump.x;
			loop.y = jump.y;
			loop.z = jump.z;
			loop.rotation = jump.rotation;
			loop.planarSpeed = jump.planarSpeed;
			loop.supported = s_hkSuspN[0] > 0 || s_hkSuspN[1] > 0 || s_hkSuspN[2] > 0 || s_hkSuspN[3] > 0;
			loop.scraped = jump.scraped;
			loop.crashed = jump.crashed;
			loop.dt = dt;
			LoopReadout::Update(loop, s_cfgGlobal.speedUnits == 0);
			if (jump.riding && s_hkBody) {
				const float* m = jump.rotation;
				const hkVector4& av = ((hkpRigidBody*)s_hkBody)->motion.angVelocity;
				StuntDiagnostics::TakeoffSample sample;
				sample.pitch = asinf(DrivingDynamics::Clamp(m[6], -1.0f, 1.0f)) * 57.2958f;
				sample.pitchRate = -(av.x * m[1] + av.y * m[4] + av.z * m[7]) * 57.2958f;
				sample.rollRate = (av.x * m[0] + av.y * m[3] + av.z * m[6]) * 57.2958f;
				for (int w = 0; w < 4; w++) {
					sample.support[w] = s_cur->springs.fWheelSupport[w];
					sample.spring[w] = s_hkSuspN[w];
				}
				StuntDiagnostics::Sample(sample);
				if (jump.takeoff) StuntDiagnostics::Takeoff();
			}
		}
		if (landedThisFrame && s_cfg.hopper && HasExposedRider(s_cfg)
			&& !s_aiDriving && s_hkRoot) {
			float upDot = s_hkRoot->m_transformWorld.rotate.cr[2][2];
			if (upDot < 0.86f) {
				s_impactBailoutPending = true;
				Log("hopper: off-vertical landing up %.2f, bailing", upDot);
			}
		}
		if (landedThisFrame && s_cfg.deckPropulsion && !s_aiDriving && s_hkRoot) {
			float up = SupportRide::Up(s_hkRoot->m_transformWorld.rotate.cr[2][2]);
			float impact = s_landImpact.vertical;
			DeckRideRuntime::GradeLanding(s_cur->deckRide, up, impact, s_impactBailoutPending);
			DeckTricksRuntime::Landed(up, impact);
		}

		//short, violent drops still carry real landing energy even below the fall-time gate
		if (landedThisFrame) {
			bool hardLanding = s_fVertTimer > 0.8f
				|| (s_landImpact.vertical > 0 && s_landImpact.energyKJ > 35.0f)
				|| landingDamage.amount > 0;
			if (hardLanding) {
				bool flightAbsorbed = HoverBikeAbsorbsImpact() || HoverGlide::AbsorbsLanding(c.hoverBike != 0, s_hoverGlide);
				float landingCollVel = DrivingDynamics::LandingCollisionSpeed(
					s_landImpact.vertical, s_fVertTimer, s_landImpact.tumbled);
				if (!flightAbsorbed && !landingDamage.scaled) {
					QueueCollisionDamage(landingCollVel, s_landImpact.tumbled,
						s_landImpact.energyKJ);
					if (AllowsFatalFallDamage(s_cfg) && s_fVertTimer > 3.5f)
						QueueCollisionDamage(100000.0f);
				}
				s_fCollTimer = 0;
				s_cur->audio.frame.suspLoud = 1.0f;
				float tv = 0.45f + s_landImpact.severity * 0.55f;
				if (tv < 0.45f) tv = 0.45f;
				else if (tv > 1.0f) tv = 1.0f;
				if (!s_cfg.hopper) PlaySuspensionThud(tv, kSuspension_Landing);
				//the thud stays here, the event exists so the dispatcher can suppress a
				//same-frame rigid impact from the same contact
				VehicleImpact::Contact landing;
				landing.isLanding = true;
				landing.inwardSpeed = landingCollVel;
				landing.energyKJ = s_landImpact.energyKJ;
				landing.x = veh->position.x;
				landing.y = veh->position.y;
				landing.z = veh->position.z;
				VehicleImpact::SubmitContact(landing);
				float iFrac = s_landImpact.severity;
				LandingDamage::Curve curve;
				if (AssistLandingCurve(curve) && curve.wreck > 0
					&& fabsf(s_landImpact.vertical) / curve.wreck < iFrac)
					iFrac = fabsf(s_landImpact.vertical) / curve.wreck;
				if (iFrac < 0) iFrac = 0;
				if (iFrac > 1.0f) iFrac = 1.0f;
				TriggerCameraShake(0.3f + iFrac * 0.8f, 0.35f + iFrac * 0.4f, -0.75f, s_landImpact.side * 0.5f);
				if (!flightAbsorbed && !RespondToDrivingImpact(veh, iFrac - 0.25f))
					return {false, 0, 0, false};
				Log("sim: hard landing, fall %.1fs impact %.1f energy %.1fkJ chassis %u bottom %u flight %u", s_fVertTimer,
					s_landImpact.vertical, s_landImpact.energyKJ,
					s_landImpact.chassis ? 1 : 0, s_landImpact.bottomed ? 1 : 0,
					flightAbsorbed ? 1u : 0u);
			}
			s_fVertTimer = 0;
		}
		if (s_fCollTimer > 0) s_fCollTimer -= dt;
		if ((s_fCollTimer <= 0 && s_fCollVel > 10.0f) || landingDamage.amount > 0) {
			s_fCollTimer = 1.6f;
			TryPopTyre(BlowoutChance(s_cfg, s_fCollVel, landingDamage.amount));
			float dmg = s_fCollVel > 10.0f ? s_fCollVel * 6.0f : 0;
			float requestedDamage = dmg * s_cfg.crashDamageMult * 33.3f;
			float appliedDamage = requestedDamage;
			float damageBudget = 0;
			if (s_fCollTumble) {
				float baseHealth = VehicleBaseHealth(veh);
				if (baseHealth <= 0) baseHealth = 400.0f;
				damageBudget = baseHealth * kTumbleDamageBudgetFraction;
				appliedDamage = DrivingDynamics::AuthorizeTumbleDamage(s_tumbleDamage,
					s_fCollEnergyKJ, requestedDamage, damageBudget);
			}
			//the same landing may have queued a chassis hit; charge the larger bill, not both
			if (landingDamage.amount > appliedDamage) appliedDamage = landingDamage.amount;
			if ((dmg > 120.0f || landingDamage.amount > 120.0f) && appliedDamage > 0)
				EngineCut("impact");
			if (s_cur == &s_playerSession) {
				float baseHealth = VehicleBaseHealth(veh);
				Records::Crash(s_fCollVel > landingDamage.speed ? s_fCollVel : landingDamage.speed,
					baseHealth > 0 ? appliedDamage / baseHealth : 0);
			}
			if (appliedDamage > 0) {
				if (!DamageVehicle(veh, appliedDamage)) return {false, 0, 0, false};
				TryPopTyre(fminf(appliedDamage * 0.002f, 0.5f));
				//a landing the suspension carries leaves the body panels alone until it nears a wreck
				bool bodyHit = s_fCollVel > 10.0f || landingDamage.fraction >= LandingDamage::kBodyFraction;
				if (s_cfgGlobal.glassShatter && appliedDamage > 30.0f && bodyHit)
					ShatterGlass(veh, "crash");
				if (s_cfgGlobal.glassShatter && bodyHit)
					CrashLamps(veh, appliedDamage, Headlamps(s_cfg) == 1, s_cur == &s_playerSession);
				if (bodyHit)
					HoodDamage::Crash(s_cur->hoodDamage, veh, s_vehRefID,
						appliedDamage, s_cur->planarMotion.fvWX, s_cur->planarMotion.fvWY);
			}
			Log("sim: collision dmg %.0f raw %.0f vel %.1f tumble %u energy %.1fkJ budget %.0f/%.0f landing %.1f/%.1f",
				appliedDamage, requestedDamage, s_fCollVel, s_fCollTumble ? 1 : 0,
				s_fCollEnergyKJ, s_fCollTumble ? s_tumbleDamage.spent : 0, damageBudget,
				landingDamage.speed, landingDamage.amount);
			s_fCollVel = s_fCollEnergyKJ = 0;
			s_fCollTumble = false;
		}

		BodyHeaveRuntime::Advance(s_cur->bodyHeave, c,
			{s_cur->springs.fSuspF, s_cur->springs.fPlus, s_cur->springs.fSpringLen, s_cur->springs.fLastEff, s_cur->springs.fWheelGnd, s_airborne, inclineAngle},
			{s_landingGate.candidate, s_landCaptureTime, s_landReboundTime}, dt);

		s_jumpGrace -= dt;
		if (actor)
			if (UInt8* controller = GetCharCtrl(actor))
				ControllerSupport::Apply(s_cur->controllerSupport,
					(bhkCharacterController*)controller, c, s_cur->landing,
					{s_cur->springs.fGndZ, ph, contactPitch, contactRoll, s_cur->roadSupport.rideRest},
					{dt, veh->position.z, velX, velY, sinA, cosA, s_airborne, s_rollover},
					s_fVertVel2, {s_dbgZCaps, s_dbgRoadGapFrames, s_dbgAirTethers, s_dbgAssist, s_dbgRoadGap, s_dbgRoadPlane, s_dbgPushXY, s_dbgPushZ});

		return {landedThisFrame, carrierForward, carrierLeft};
	}

	struct VehicleStepAttitudeModes {
		bool selfRighting, stabilized, balanceSteering;
	};

	struct VehicleStepLean {
		float pitch, roll;
	};

	struct VehicleStepPose {
		float compF;
		float compR;
		float compL;
		float compRt;
		float posePitch;
		float poseRoll;
		float railBody;
		float rolloverHullClip;
		bool rolloverRecoveryCompleted;
		float railTravel[4];
		bool continuation = true;
	};

	namespace RolloverPoseAccess {
		void Settled(TESObjectREFR* vehicle)
		{
			LogRolloverVisualState(vehicle, "settled");
			BeginRecovery(RecoveryPolicy::Cause::Automatic);
		}

		void RetainRecoveryMotion(RolloverPose::Motion motion)
		{
			float motionBefore = motion.horizontalSpeed, yawBefore = s_fSpeedAlpha;
			s_cur->planarMotion.fvWX *= RolloverPose::kRecoveryMotionRetain;
			s_cur->planarMotion.fvWY *= RolloverPose::kRecoveryMotionRetain;
			s_cur->planarMotion.speed *= RolloverPose::kRecoveryMotionRetain;
			s_cur->planarMotion.prevSpeedCmd *= RolloverPose::kRecoveryMotionRetain;
			s_dynamics.forward *= RolloverPose::kRecoveryMotionRetain;
			s_dynamics.left *= RolloverPose::kRecoveryMotionRetain;
			s_fSpeedAlpha = 0;
			s_dynamics.yawRate = 0;
			motion.forward *= RolloverPose::kRecoveryMotionRetain;
			motion.left *= RolloverPose::kRecoveryMotionRetain;
			motion.horizontalSpeed *= RolloverPose::kRecoveryMotionRetain;
			Log("evt: ROLLOVER recovery settle %.2f/%.3f -> %.2f/0.000",
				motionBefore, yawBefore, motion.horizontalSpeed);
		}

		void FinishRecoveryPresentation(RolloverPose::Attitude& attitude)
		{
			s_fPitchApply = s_fRollApply = s_fPitchVel = s_fRollVel = 0;
			s_visualGroundLift = 0;
			attitude.pitch = attitude.roll = 0;
			ResetDynamicsTyreMemory();
		}
	}

	static VehicleStepPose ApplyVehicleStepPose(const VehicleStepContext& context,
		const VehicleStepGeometry& geometry, VehicleStepSupport& support,
		VehicleStepMotion& motion, const DrivingDynamics::Parameters& dp,
		bool landedThisFrame, VehicleStepAttitudeModes modes, VehicleStepLean& lean)
	{
		TESObjectREFR* veh = context.vehicle;
		Actor* actor = context.actor;
		const Config& c = context.config;
		float dt = context.dt;
		float sinA = motion.sinHeading;
		float cosA = motion.cosHeading;
		float& velX = motion.forward;
		float& velY = motion.left;
		float& headingVel = motion.horizontalSpeed;
		float& vzMS = motion.verticalSpeed;
		float& ffPitch = lean.pitch;
		float& ffRoll = lean.roll;
		bool selfRightingAttitude = modes.selfRighting;
		bool stabilizedAttitude = modes.stabilized;
		bool balanceSteering = modes.balanceSteering;
		float dynamicsHalfTrack = geometry.dynamicsHalfTrack;
		float dynamicsWheelbase = geometry.dynamicsWheelbase;
		float dynamicsTrack = geometry.dynamicsTrack;
		auto& planePitch = support.planePitch;
		auto& planeRoll = support.planeRoll;
		auto& contactPitch = support.contactPitch;
		auto& contactRoll = support.contactRoll;
		auto& railActive = support.railActive;
		auto& wx = support.suspensionFrame.side;
		auto& wy = support.suspensionFrame.forward;
		auto& pg = support.suspensionFrame.ground;
		auto& ph = support.suspensionFrame.hit;
		auto& railWheel = support.suspensionFrame.rail;
		auto attitude = ChassisAttitude::Advance(s_cur->chassisAttitude, c, s_dynamics, dp,
			{s_cur->springs.fSpringLen, s_cur->springs.fLastLen, s_cur->springs.fWheelGnd, contactPitch, contactRoll},
			{dt, headingVel, vzMS, dynamicsWheelbase, dynamicsTrack, s_landCaptureTime,
				s_landingGate.flight, s_airborne, landedThisFrame, s_aiDriving,
				selfRightingAttitude, stabilizedAttitude});
		float compF = attitude.compF, compR = attitude.compR;
		float compL = attitude.compL, compRt = attitude.compRt;
		float posePitch = attitude.pitch, poseRoll = attitude.roll;
		RolloverPose::Attitude rolloverAttitude = {posePitch, poseRoll, ffPitch, ffRoll};
		RolloverPose::Advance(s_cur->rolloverPose, c, veh,
			{dt, s_cur->planarMotion.fvWX, s_cur->planarMotion.fvWY, ph,
				s_landingGate.flight, s_landingGate.candidate, s_landCaptureTime,
				s_landReboundTime, s_landReboundPending, s_cur->passiveMotion,
				s_cur->hkFollowSolverOwned},
			{velX, velY, headingVel}, rolloverAttitude, s_tumbleBounceHk);
		posePitch = rolloverAttitude.pitch;
		poseRoll = rolloverAttitude.roll;
		ffPitch = rolloverAttitude.forcePitch;
		ffRoll = rolloverAttitude.forceRoll;
		bool rolloverRecoveryCompleted = rolloverAttitude.recovered;
		float outPitch = (posePitch + ffPitch) * 0.01745329f;
		float outRoll = (poseRoll - ffRoll) * 0.01745329f;
		ChassisPresentation::AdvanceSprung(s_cur->chassisPresentation,
			s_sprungVisBlend, s_cfg, s_dynamics, dt);
		float sprungVisZ = s_sprungVisZOut;
		float sprungSway = s_sprungSwayOut;
		float sprungNod = s_sprungNodOut;
		float airHeave = s_dynamics.sprungValid ? 0 : s_airPresentation.heave;
		float hoverHeight = 0;
		if (c.hoverBike) {
			float topMS = c.topSpeed > 0 ? c.topSpeed / 70.0f : 1.0f;
			float speedFraction = sqrtf(velX * velX + velY * velY) / topMS;
			hoverHeight = HoverDynamics::AdvanceHeight(s_hoverMotion,
				s_engineOn && !s_rollover && !s_hkRollover.active,
				!s_airborne, speedFraction, dt, c.hoverHeight, c.hoverSpring,
				c.hoverDamping, c.hoverBobAmplitude * (1.0f - (s_cur == &s_playerSession ? BeamStation::Hold() : 0)),
				c.hoverBobFrequency);
		}
		float glideLift = c.hoverBike ? s_hoverGlide.lift + s_hoverAscend : 0;
		float outZ = s_bodyOff + airHeave - s_cur->mountSuspension.rigDropAuto + sprungVisZ
			+ hoverHeight + glideLift;
		VehiclePoseDiagnostics::Observe(dt, poseRoll - ffRoll, outZ);
		auto rail = ChassisPresentation::AdvanceRails(s_cur->chassisPresentation, c,
			{wy, railWheel, velX, dt, railActive, s_airborne}, s_dbgRailAmp, s_dbgRailFrames);
		auto& railTravel = rail.travel;
		float railBody = rail.body;
		outZ += railBody;
		if (rail.tick > 0 && !SoundDisabled(s_cfg.sndRailTick)) PlayAttachedVehicleSound(s_cfg.sndRailTick, rail.tick);
		if (s_cfg.motorcycle && !s_cfg.hoverBike && HkActive()
			&& !s_aiDriving && !s_cur->passiveMotion && !s_mountPhase && !s_airborne
			&& !s_rollover && !s_hkRollover.active && !s_cur->flightAuthority) {
			bool boost = RideControls::Held(RideControls::Action::Boost);
			MotorcyclePitch::Input pitch;
			pitch.dt = dt;
			pitch.throttle = s_actions.throttle;
			pitch.leanBack = s_cfg.actionWheelie && RideControls::Held(RideControls::Action::Jump) && !boost
				&& s_dynamics.forward > 2.0f && s_actions.brake < 0.1f && s_actions.reverse < 0.1f
				&& s_actions.handbrake < 0.1f && !s_dbDrawn;
			pitch.backPressed = RideControls::Held(RideControls::Action::MoveBack) && s_actions.reverse > 0.1f
				&& s_actions.handbrake < 0.1f && s_actions.throttle < 0.1f && !boost && !s_dbDrawn;
			pitch.rearForce = s_dynamics.patch[2].forceLong;
			pitch.frontForce = s_dynamics.patch[0].forceLong;
			pitch.mass = s_cfg.mass;
			pitch.cgHeight = s_cfg.dynamicsCGHeight / 70.0f;
			pitch.frontDistance = EffectiveDynamicsFrontDistance(s_cfg) / 70.0f;
			pitch.rearDistance = EffectiveDynamicsRearDistance(s_cfg) / 70.0f;
			pitch.speed = s_dynamics.forward;
			pitch.frontGrounded = s_cur->springs.fWheelSupport[0] > 0.5f;
			pitch.rearGrounded = s_cur->springs.fWheelSupport[2] > 0.5f;
			pitch.wheelieCap = s_cfg.wheelieMax;
			pitch.stoppieCap = MotorcyclePitch::kStoppieCap;
			pitch.riderPull = s_cfg.wheelieRiderPull;
			pitch.riderPush = s_cfg.stoppieRiderPush;
			pitch.yank = s_cfg.wheelieYank;
			pitch.rearOmega = s_dynamics.patch[2].wheelOmega;
			unsigned events = MotorcyclePitch::Step(s_cur->motorcyclePitch, pitch);
			MotorcyclePitch::UpdateBalance(s_cur->motorcyclePitch, dt, s_actions.steer,
				pitch.rearGrounded, s_dynamics.forward);
			MotorcyclePitch::UpdateSwing(s_cur->motorcyclePitch, dt, s_actions.steer, s_dynamics.forward);
			if (events & MotorcyclePitch::kStoppieTouchdown)
				PlayAttachedVehicleSound("Data\\Sound\\fx\\drivables\\motorcycle\\wheelie_land.wav", 0.8f);
			if (events & MotorcyclePitch::kStoppieLift)
				PlayAttachedVehicleSound("Data\\Sound\\fx\\drivables\\motorcycle\\stoppie.wav",
					0.85f + 0.15f * s_cur->motorcyclePitch.strength);
			static float pitchTraceTimer = 0;
			pitchTraceTimer += dt;
			bool trace = s_cur->motorcyclePitch.angle != 0 && pitchTraceTimer >= 0.25f;
			if (events || trace) {
				pitchTraceTimer = 0;
				Log("motorcycle pitch: %08X events %u angle %.2f rate %.2f rear %.0f front %.0f throttle %.2f back %.2f fwd %.2f speed %.2f",
					s_vehRefID, events, s_cur->motorcyclePitch.angle, s_cur->motorcyclePitch.rate,
					pitch.rearForce, pitch.frontForce, pitch.throttle, s_cur->motorcyclePitch.leanBack,
					s_cur->motorcyclePitch.leanForward, s_dynamics.forward);
			}
		} else s_cur->motorcyclePitch = {};
		//space wheelie nose-up on the actor path, the hull path does this inside
		//ApplyChassisLeanBody. positive pitch is nose up in the creature frame,
		//the pose turns about the model centre so the tail drop is bought back
		if (s_cur->cyclePresentation.wheelieTime > 0) {
			float ramp = s_cur->cyclePresentation.wheelieTime / 0.35f;
			if (ramp > 1.0f) ramp = 1.0f;
			float wobble = s_cur->cyclePresentation.wheelieTime > 1.6f
				? sinf(s_cur->cyclePresentation.wheelieTime * 9.0f) * (s_cur->cyclePresentation.wheelieTime - 1.6f) * 0.10f
				: 0;
			outPitch += s_cfg.wheelieMax * ramp + wobble;
			outZ += sinf(s_cfg.wheelieMax * ramp) * c.dynamicsRearDistance;
		}
		if (balanceSteering) {
			float leanTarget = !s_rollover ? s_dynamics.leanAngle : 0;
			s_bicycleLean = Approach(s_bicycleLean, leanTarget, 8.0f, dt);
			outRoll += s_bicycleLean;
			s_bicycleRiderPitch = outPitch;
			s_bicycleRiderRoll = outRoll;
		} else if (c.bicycle) {
			float wheelbase = (c.dynamicsFrontDistance + c.dynamicsRearDistance) / 70.0f;
			float leanTarget = wheelbase > 0.1f && !s_airborne && !s_rollover
				? DrivingDynamics::SingleTrackLeanTarget(velX,
					  s_fSteerDeg * 0.0174532925f, wheelbase, 0.48f)
				: 0;
			s_bicycleLean = Approach(s_bicycleLean, leanTarget, 6.0f, dt);
			outRoll += s_bicycleLean;
			s_bicycleRiderPitch = outPitch;
			s_bicycleRiderRoll = outRoll;
		} else {
			s_bicycleLean = 0;
			s_bicycleRiderPitch = 0;
			s_bicycleRiderRoll = 0;
		}
		UInt8* appliedRot = nullptr;
		if (!HkFollowerUpdate(veh, dt)) {
			VehicleStepPose cancelled = {};
			cancelled.continuation = false;
			return cancelled;
		}
		HkShiftMotorcycleAirWeight(dt);
		MotorcycleWhip::Update(dt);
		JumpAssist::Update(dt);
		if (!DeckGrindRuntime::Update(dt)) DeckAir::Update(dt);
		DeckSlopeRuntime::Update(dt);
		DeckSpinRuntime::Update(dt);
		DeckGrabRuntime::Update(dt, s_actions.handbrake > 0.05f);
		if (HkActive()) {
			HkPoseVehicle(veh);
			ApplyChassisLeanBody(veh);
		} else if (actor && s_hkPoseHandoff) {
			ApplyParkedPose(actor, s_hkHandoffPose);
		} else if (actor) {
			if (s_hkLive && s_hkLeanDiag != 9) {
				s_hkLeanDiag = 9;
				Log("hkL: seam reached but body null");
			}
			appliedRot = ApplyChassisLean(veh, outPitch, outRoll, outZ, sprungNod, sprungSway);
		}
		VehiclePoseDiagnostics::Trace(s_cur->hoverPublication, veh, s_cfg.hoverBike, s_hoverMotion);
		DrivingDynamics::SupportPose tumblePose;
		float rolloverHullClip = !s_landingGate.flight && s_rollover
			? RolloverHullClearance((NiAVObject*)appliedRot, veh, pg, ph, wx, wy,
				  planePitch, planeRoll, sinA, cosA, &tumblePose)
			: 1000.0f;
		auto rolloverContact = RolloverPose::Contacts(s_cur->rolloverPose, c,
			s_cfg.rolloverSupportHull, dt, rolloverHullClip, tumblePose,
			{s_cur->planarMotion.fvWX, s_cur->planarMotion.fvWY, s_fVertVel, s_dynamics.yawRate});
		if (rolloverContact.horizontal) {
			s_cur->planarMotion.fvWX = rolloverContact.worldX;
			s_cur->planarMotion.fvWY = rolloverContact.worldY;
		}
		if (rolloverContact.bounce) s_tumbleBounceHk = rolloverContact.bounceHk;
		if (rolloverContact.yaw) {
			s_dynamics.yawRate = rolloverContact.yawRate;
			s_fSpeedAlpha = rolloverContact.clockwiseYaw;
		}
		return {compF, compR, compL, compRt, posePitch, poseRoll, railBody, rolloverHullClip, rolloverRecoveryCompleted,
			{railTravel[0], railTravel[1], railTravel[2], railTravel[3]}};
	}

	static void PresentVehicleStepWheels(const VehicleStepContext& context,
		const VehicleStepMotion& motion, VehicleStepSupport& support, VehicleStepPose& pose,
		bool balanceSteering, bool rolloverActive, bool tyreSurfaceFx)
	{
		TESObjectREFR* veh = context.vehicle;
		PlayerCharacter* pc = context.player;
		const Config& c = context.config;
		float dt = context.dt;
		UInt32 fi = context.filterInfo;
		float sinA = motion.sinHeading;
		float cosA = motion.cosHeading;
		float velX = motion.forward;
		auto& suspensionFrame = support.suspensionFrame;
		auto& railWheel = support.suspensionFrame.rail;
		auto& tandemMaterial = support.suspensionFrame.tandemMaterial;
		auto& railBody = pose.railBody;
		auto& railTravel = pose.railTravel;
		auto& rolloverHullClip = pose.rolloverHullClip;
		auto& rolloverRecoveryCompleted = pose.rolloverRecoveryCompleted;
		float wheelSteer = s_fSteerDeg / s_cfg.steerMax;
		if ((s_cfg.motorcycle || s_cfg.balanceSteering) && s_cfg.steerMax > 0.01f)
			wheelSteer = -s_dynamics.patch[0].steer * 57.2957795f / s_cfg.steerMax;
		ApplyWheelSteer(veh, DrivingDynamics::Clamp(wheelSteer, -1.0f, 1.0f), dt);
		if (UInt8* root = GetVehicleNode(veh)) {
			BindNodeRest(root);
			if (c.tracked) Tracks::Update(veh, c, root, {s_dynamics.forward, s_dynamics.yawRate, dt});
			if (CarCrushClimb::Supports(c)) CarCrushContact::Capture(veh, c, suspensionFrame, s_dynamics, dt);
			if (s_cfg.nodeWheels) {
				if (s_cur->wheelClearance.wheelClipLogCooldown > 0) {
					s_cur->wheelClearance.wheelClipLogCooldown -= dt;
					if (s_cur->wheelClearance.wheelClipLogCooldown < 0)
						s_cur->wheelClearance.wheelClipLogCooldown = 0;
				}
				float frontOmega = c.bicycle ? s_dynamics.patch[0].wheelOmega
											 : (s_dynamics.patch[0].wheelOmega + s_dynamics.patch[1].wheelOmega) * 0.5f;
				float rearOmega = c.bicycle ? s_dynamics.patch[2].wheelOmega
											: (s_dynamics.patch[2].wheelOmega + s_dynamics.patch[3].wheelOmega) * 0.5f;
				if (c.motorcycle) rearOmega = MotorcyclePitch::RearSpin(s_cur->motorcyclePitch, rearOmega);
				s_wheelAng += frontOmega * dt;
				s_rearWheelAng += rearOmega * dt;
				if (c.bicycle && !(s_cur == &s_playerSession ? CycleAnim::Active() : CycleAnim::Active(s_cycleAnim)))
					s_crankAng += rearOmega * c.crankRatio * dt;
				while (s_wheelAng > 6.2831853f) s_wheelAng -= 6.2831853f;
				while (s_wheelAng < -6.2831853f) s_wheelAng += 6.2831853f;
				while (s_rearWheelAng > 6.2831853f) s_rearWheelAng -= 6.2831853f;
				while (s_rearWheelAng < -6.2831853f) s_rearWheelAng += 6.2831853f;
				while (s_crankAng > 6.2831853f) s_crankAng -= 6.2831853f;
				while (s_crankAng < -6.2831853f) s_crankAng += 6.2831853f;
				SuspensionWheelVisualFrame wheelVisual;
				const char* authorityFailure = nullptr;
				bool contactAuthority = UsesSuspensionContactAuthority(c);
				bool authorityPose = contactAuthority
					&& PoseSuspensionAuthorityWheels(veh, root, dt, wheelVisual,
						authorityFailure);
				if (!authorityPose) {
					PoseSuspensionWheels(root, railTravel, wheelVisual);
					if (contactAuthority)
						SuspensionRuntime::Fallback(veh, authorityFailure, dt);
				}
				bool wheelieTouchdown = PoseMotorcycleContacts(veh, pc, fi, wheelVisual);
				if (wheelieTouchdown && !s_aiDriving && !s_cur->passiveMotion && !s_cfg.hoverBike)
					PlayAttachedVehicleSound("Data\\Sound\\fx\\drivables\\motorcycle\\wheelie_land.wav", 1.0f);
				WheelClearance::Correct(s_cur->wheelClearance, c,
					{veh, pc, root, fi, s_vehRefID, s_dynamics.lastSubsteps, dt},
					{sinA, cosA, velX, s_wheelAng, s_rearWheelAng, s_trueHorizMS, s_trueVzMS,
						s_airborne, s_landingGate.flight, s_rollover, rolloverActive,
						s_hkRollover.active, s_tumbleGrounded, s_cur->mountSuspension.restingWheelPose},
					{s_tyreDeflate, s_cur->springs.fWheelXl, s_cur->springs.tandemWheelXl, s_cur->springs.fSpringLen,
						s_cur->roadSupport.rideRawF, s_cur->roadSupport.rideRawR, s_cur->springs.fAnchorF, s_cur->springs.fAnchorR, s_fPitchApply, s_fRollApply,
						s_cur->mountSuspension.hkRigDrop, railBody, rolloverHullClip},
					s_cur->chassisPresentation, suspensionFrame, wheelVisual, authorityPose, authorityFailure);
			} else {
				s_visualGroundLift = Approach(s_visualGroundLift, 0, 25.0f, dt);
				float restF = -c.restLenF + 58.0f - c.wheelRadF, restR = -c.restLenR + 58.0f - c.wheelRadR;
				float tv[4];
				for (int w = 0; w < 4; w++) {
					tv[w] = s_cur->springs.fWheelXl[w] - (w < 2 ? restF : restR)
						+ railTravel[w] + s_airPresentation.wheelOffset[w];
					float travelUp = w < 2 ? c.wheelTravelUpF : c.wheelTravelUpR;
					if (tv[w] > travelUp) tv[w] = travelUp;
				}
				ApplyWheelTravel(root, "Bip01 ClavicleLeft", "##DrvArmFL", tv[0]);
				ApplyWheelTravel(root, "Bip01 ClavicleRight", "##DrvArmFR", tv[1]);
				ApplyWheelTravel(root, "Bip01 PelvisLeft", "##DrvArmRL", tv[2]);
				ApplyWheelTravel(root, "Bip01 PelvisRight", "##DrvArmRR", tv[3]);
			}
			WheelSurfacePresentation::Update(s_cur->wheelSurfacePresentation, root, c, s_dynamics,
				{s_cur->wheelSurfaceRuntime.wheelMaterial, s_cur->wheelSurfaceRuntime.wheelSurface, tandemMaterial, s_cur->springs.tandemWheelSupport},
				{s_cur->wheelPose.motorcycleRearContact, s_cur->wheelPose.motorcycleRearContactValid}, tyreSurfaceFx, dt);
			UpdateVehicleDamageSmoke(veh, s_cfg, s_dmgHpFrac, s_engineOn);
			if (rolloverRecoveryCompleted) {
				UpdateSceneObject(root);
				LogRolloverVisualState(veh, "complete");
			} else if (s_rollover) ((NiAVObject*)root)->UpdateWorldBound();
		}
	}

	struct VehicleStepControls {
		float throttle, serviceBrake, handbrake, steerInput;
		bool boost;
	};

	struct VehicleStepDrive {
		SteeringRuntime::Frame steeringFrame;
		DrivingDynamics::Parameters dp;
		bool tyreContact;
		bool tyreSurfaceFx;
		bool selfRightingAttitude;
		bool stabilizedAttitude;
		bool rolloverActive;
		bool balanceSteering;
		bool drivenContact;
		float requestedThrottle;
		float bodyThrottle;
		float wheelThrottle;
		float inclineAngle;
		float forceX;
		float forceY;
		float forceXPrime;
		float forceYPrime;
		float crushDriveImpulse;
	};

	static VehicleStepDrive PrepareVehicleStepDynamics(VehicleStepContext& context,
		VehicleStepControls& controls, VehicleStepMotion& motion, VehicleStepLean& lean)
	{
		TESObjectREFR* veh = context.vehicle;
		Actor* actor = context.actor;
		const Config& c = context.config;
		float dt = context.dt;
		float& throttle = controls.throttle;
		float& serviceBrake = controls.serviceBrake;
		float& handbrake = controls.handbrake;
		float& steerInput = controls.steerInput;
		bool& boost = controls.boost;
		float hopperIntent = c.hopper
			? HopperDynamics::CommandIntent(throttle)
			: 0;
		if (c.hopper) s_hopperBounce.commanded = hopperIntent >= 0.08f;
		const bool tyreContact = UsesTyreContact(c);
		const bool tyreSurfaceFx = UsesTyreSurfaceFx(c) && !UserSettings::PotatoMode();
		const bool selfRightingAttitude = UsesSelfRightingAttitude(c);
		const bool stabilizedAttitude = UsesStabilizedAttitude(c);
		const bool rolloverActive = s_rollover || s_hkRollover.active;
		const bool rolloverWheelDrive = rolloverActive && tyreContact
			&& c.nodeWheels && IsMotorized(c);
		const float requestedThrottle = throttle;
		const float drivetrainThrottle = rolloverActive
			? (rolloverWheelDrive ? throttle : 0)
			: throttle;
		for (int w = 0; w < 6; w++) {
			bool popped = (s_tyrePopped >> w) & 1, leaking = (s_tyreLeak >> w) & 1;
			float flatTgt = popped || leaking ? 1.0f : 0;
			NiNode* puncture = s_cfg.nodeWheels && flatTgt > s_tyreDeflate[w]
				? PuncturedTyre::FindOnVehicle((NiAVObject*)GetVehicleNode(veh), w)
				: nullptr;
			//a leak lets the air out over most of a minute, a burst drops in under a second
			float step = (leaking && !popped                              ? TyreDeformation::kLeakRate
								 : puncture && flatTgt > s_tyreDeflate[w] ? TyreDeformation::kDeflateRate
																		  : TyreDeformation::kInflateRate)
				* dt;
			if (s_tyreDeflate[w] < flatTgt) {
				if (puncture && s_tyreDeflate[w] == 0)
					Log("tyre: deform %08X %s start drop %.2f", s_vehRefID, kWheelNames6[w],
						PuncturedTyre::Drop(puncture, 1));
				s_tyreDeflate[w] += step;
				if (s_tyreDeflate[w] > flatTgt) s_tyreDeflate[w] = flatTgt;
				if (leaking && !popped && s_tyreDeflate[w] >= 1.0f) {
					s_tyrePopped |= 1 << w;
					s_tyreLeak &= ~(1 << w);
					Log("tyre: leak %08X %s is flat", s_vehRefID, kWheelNames6[w]);
				}
			} else if (s_tyreDeflate[w] > flatTgt) {
				s_tyreDeflate[w] -= step;
				if (s_tyreDeflate[w] < flatTgt) s_tyreDeflate[w] = flatTgt;
			}
		}
		{
			TyreSparks::Wheel sparkWheels[6];
			for (int w = 0; w < 6; w++) {
				//support and surface stop at the second axle, the third shares its side
				int axle = w < 4 ? w : w - 2;
				sparkWheels[w] = {s_tyreDeflate[w], s_cur->springs.fWheelSupport[axle],
					s_cur->wheelSurfaceRuntime.wheelSurface[axle]};
			}
			TyreSparks::Update(veh, c, sparkWheels, 6, s_dynamics.forward, dt);
		}
		if (tyreContact && RoadWetness::g_amount > 0) {
			//the rear wheels throw the sheet that is seen, an inline pair has one
			float rear = -EffectiveDynamicsRearDistance(c), half = c.bicycle ? 0 : EffectiveDynamicsHalfTrack(c);
			WheelSpray::Wheel sprayWheels[2] = {
				{rear, -half, s_cur->springs.fGndZ[2], s_cur->springs.fWheelSupport[2]},
				{rear, half, s_cur->springs.fGndZ[3], s_cur->springs.fWheelSupport[3]}};
			WheelSpray::Update(veh, sprayWheels, c.bicycle ? 1 : 2, s_fAlpha, s_dynamics.forward, dt);
		}
		if (c.brakeGlow) {
			BrakeGlow::Wheel glowWheels[4];
			for (int w = 0; w < 4; w++)
				glowWheels[w] = {s_dynamics.brakeTorque[w], s_dynamics.patch[w].wheelOmega};
			BrakeGlow::Update(veh, c, glowWheels, 4, s_dynamics.forward, dt);
		}
		s_roadFollowHk = 0;
		s_snagRampNear = false;
		if (s_landCaptureTime > 0) {
			s_landCaptureTime -= dt;
			if (s_landCaptureTime <= 0) {
				s_landCaptureTime = 0;
				s_landCaptureHk = 0;
			}
		}
		if (s_landReboundTime > 0) {
			s_landReboundTime -= dt;
			if (s_landReboundTime < 0) s_landReboundTime = 0;
		}
		UInt32 fi = VehicleFilterInfo(veh, 37);

		if (s_tripCooldown > 0) s_tripCooldown -= dt;
		if (rolloverActive) {
			throttle = 0;
			serviceBrake = 0;
			handbrake = 0;
			boost = false;
			steerInput = 0;
			//nothing loads a wheel that is off the ground, so without this they freewheel forever
			if (fabsf(drivetrainThrottle) < 0.001f) {
				float spinDown = powf(0.22f, dt);
				for (int w = 0; w < 4; w++)
					s_dynamics.patch[w].wheelOmega *= spinDown;
			}
		}
		s_pushUX = s_pushUY = 0;
		s_cur->springs.thudCooldown -= dt;
		float maxFX = boost ? 1000.0f : c.maxForceX;
		float maxFY = c.maxForceY;

		//bodies struck since the last step each carried off their share of the momentum
		if (float struck = OrganicHits::TakeMass(s_vehRefID)) {
			float retain = OrganicHits::Retain(s_vehRefID, c.mass, struck);
			float massInv = HkActive() && s_hkBody && s_hkWorldObj ? *(float*)(s_hkBody + 0x1AC) : 0;
			//under havok the body is the truth and is read back each frame, so it takes the
			//same impulse a broken roadside prop takes off it
			if (massInv > 0) {
				float k = (retain - 1.0f) / massInv * kHavokPerGameVel * 70.0f * s_hkImpScale;
				__declspec(align(16)) float v[4] = {s_cur->planarMotion.fvWX * k, s_cur->planarMotion.fvWY * k, 0, 0};
				ThisCall<void>(kFunc_ApplyLinearImpulse, s_hkWorldObj, &v);
				s_hkImpulsedThisFrame = true;
			} else {
				s_cur->planarMotion.fvWX *= retain;
				s_cur->planarMotion.fvWY *= retain;
				s_cur->planarMotion.speed *= retain;
				s_cur->planarMotion.prevSpeedCmd *= retain;
			}
			for (int w = 0; w < 4; w++)
				s_dynamics.patch[w].wheelOmega *= retain;
			if (!s_aiDriving) Log("organic hits: %.0f kg struck, speed kept %.3f%s", struck, retain, massInv > 0 ? " (havok)" : "");
		}
		float sinA = sinf(s_fAlpha), cosA = cosf(s_fAlpha);
		float velX = sinA * s_cur->planarMotion.fvWX + cosA * s_cur->planarMotion.fvWY; //forward m/s
		float velY = -cosA * s_cur->planarMotion.fvWX + sinA * s_cur->planarMotion.fvWY; //leftward m/s
		SupportRide::SeedSolver(velX, velY, s_fSpeedAlpha);
		FlatTyreFeel::Frame flatFrame{s_tyreDeflate, velX, s_steerEnvelopeG, s_airborne, s_aiDriving, s_cur == &s_playerSession && !s_aiDriving};
		float flatPull = FlatTyreFeel::Pull(c, flatFrame);
		FlatTyreFeel::Update(c, flatFrame);
		float velAbs = fabsf(velX);
		float vxSign = velX >= 0 ? 1.0f : -1.0f;
		auto steeringFrame = SteeringRuntime::Advance(s_cur->steering, c,
			{velX, velY, s_fSpeedAlpha, s_dynamics.patch[0].steer},
			{dt, steerInput, throttle, handbrake, s_actions.analogueSteer,
				s_airborne || s_rollover || s_fWallNear || s_fCollTimer > 0
					|| s_landingGate.flight || s_landingGate.candidate
					|| s_landCaptureTime > 0 || s_landReboundTime > 0,
				s_aiDriving && (s_cur->navigation.mode == kNav_Race || s_cur->rideSource == kRide_Journey),
				s_riderStep.steer, RiderFitness::Wobble(s_riderStep.wobble, velX, dt) + MotorcycleWhip::SteerWobble(),
				FlatTyre::FlatAxleGrip(s_cur->wheelSurfaceRuntime.wheelMu, s_tyrePopped,
					c.tandemRear != 0, c.bicycle != 0, c.flatGrip),
				s_aiDriving ? 0 : MotorcycleDabWeight(), s_aiDriving ? 0 : MotorcycleLegOutWeight(), flatPull, EasyBikes::Preset(c)},
			{s_cur->springs.fWheelGnd, s_cur->springs.fWheelSupport});
		steerInput = steeringFrame.command;
		float steer = steeringFrame.wheelAngle;
		float differentialCommand = steeringFrame.differential;
		float motorcycleRiderCommand = steeringFrame.rider;
		float headingVel = steeringFrame.referenceSpeed, wheelbase = steeringFrame.wheelbase;
		float steerMaxAngle = steeringFrame.maxAngle, rackInputRate = steeringFrame.rackRate;
		auto steeringEnvelope = steeringFrame.envelope;
		bool balanceSteering = c.motorcycle || c.balanceSteering;

		float inclineAccX = 0;
		float inclineAngle = -s_tpPrev;
		float gradeSupport = DrivingDynamics::RoadGradeSupport(
			s_cur->springs.fWheelSupport[0], s_cur->springs.fWheelSupport[1],
			s_cur->springs.fWheelSupport[2], s_cur->springs.fWheelSupport[3]);
		//the body feels real gravity on grades, feeding the solver a slope too would double it
		if (!s_airborne && !s_rollover && !HkActive())
			inclineAccX = DrivingDynamics::RoadPitchGradeAcceleration(s_tpPrev) * gradeSupport;
		serviceBrake = DrivingDynamics::CoastGovernorBrake(velX, inclineAccX,
			fabsf(rolloverActive ? drivetrainThrottle : throttle), serviceBrake, handbrake,
			s_cfg.coastBrakeSpeed / 70.0f, s_cfg.coastBrakeGain);
		float crushDriveScale = CarCrushClimb::DriveScale(veh, c);
		float assistedThrottle = throttle * s_stability.throttleScale * crushDriveScale;
		differentialCommand *= crushDriveScale;
		if (crushDriveScale < 1) boost = false;
		float bodyThrottle = rolloverActive ? 0 : assistedThrottle;
		float wheelThrottle = rolloverActive ? drivetrainThrottle * crushDriveScale : assistedThrottle;
		bool dynamicsOk = StepPatchDynamics(dt, velX, velY, steer, differentialCommand,
			motorcycleRiderCommand, steeringEnvelope.lateralG,
			serviceBrake, handbrake, wheelThrottle, boost, inclineAccX,
			9.81f * cosf(s_tpPrev) * cosf(s_trPrev),
			!s_cur->passiveMotion
				&& DrivingDynamics::ParkingHoldRequested(s_engineOn,
					wheelThrottle, handbrake),
			s_stability.brakeFraction, s_stability.brakePatch, crushDriveScale);
		bool drivenContact = dynamicsOk && (s_dynamics.patch[2].supported || (!c.bicycle && s_dynamics.patch[3].supported));
		float forceX = dynamicsOk ? s_dynamics.accelerationLong : 0;
		float forceY = dynamicsOk ? s_dynamics.accelerationLat : 0;
		float forceYPrime = dynamicsOk ? fabsf(s_dynamics.accelerationLat) : 0;
		DrivingDynamics::Parameters dp = DynamicsParameters();
		float driveRequest = dynamicsOk ? s_dynamics.axleTorque / dp.wheelRadiusR : 0;
		float brakeRequest = dynamicsOk
			? (fabsf(s_dynamics.brakeTorque[0]) + fabsf(s_dynamics.brakeTorque[1])) / dp.wheelRadiusF
				+ (fabsf(s_dynamics.brakeTorque[2]) + fabsf(s_dynamics.brakeTorque[3])) / dp.wheelRadiusR
			: 0;
		float brakeDirection = velX < 0 ? -1.0f : 1.0f;
		float forceXPrime = (driveRequest - brakeRequest * brakeDirection) / dp.mass;
		DrivetrainRuntime::ObservePatchLoads(s_cur->drivetrain, s_dynamics);
		float weaponAccel = -s_fFired * 80.0f * cosf(s_fFiringAngle);
		float deckAccel = 0;
		if (c.deckPropulsion && dynamicsOk)
			//back is the foot on the ground while the board rolls and a backward push from a standstill
			deckAccel = DeckRideRuntime::Advance(s_cur->deckRide, s_dynamics, c, actor,
				{dt, throttle, serviceBrake, handbrake, inclineAccX + DeckSlopeRuntime::Grade(), boost,
					s_airborne, s_cur->wheelSurfaceRuntime.surface, DeckGrindRuntime::Active(), DeckSlopeRuntime::Turning(), velX},
				s_balanceBailoutPending);
		float bodyForward = (dynamicsOk ? s_dynamics.forward : velX)
			+ (c.deckPropulsion ? weaponAccel : weaponAccel + deckAccel) * dt;
		float bodyLeft = dynamicsOk ? s_dynamics.left : velY;
		bool crushDrive = CarCrushClimb::Supports(c);
		float crushDriveBefore = crushDrive ? CarCrushClimb::LongitudinalSpeed(veh) : 0;
		auto bodyMotion = PlanarMotionRuntime::Advance(s_cur->planarMotion, s_dynamics,
			s_hopperBounce, s_hoverMotion, c, {velX, velY}, {bodyForward, bodyLeft},
			{dt, throttle, serviceBrake, handbrake, steer, wheelbase,
				boost, dynamicsOk, s_cur->flightAuthority, s_airborne, s_rollover, steerInput,
				s_cur == &s_playerSession ? BeamStation::Hold() : 0});
		float crushDriveImpulse = crushDrive ? c.mass * (CarCrushClimb::LongitudinalSpeed(veh) - crushDriveBefore) : 0;
		bodyForward = bodyMotion.forward;
		bodyLeft = bodyMotion.left;
		if (c.deckPropulsion && HkActive())
			DriveSceneDiagnostics::TraceDeck(s_cur->springs, s_cur->landing,
				s_cur->chassisPresentation, s_cur->mountSuspension,
				{veh, s_hkRoot, dt, s_fVertVel, s_airborne});
		if (HkActive() && s_mountSettle > 0 && HasExposedRider(c) && !c.deckPropulsion) {
			auto sample = DriveSceneDiagnostics::SampleMount(veh, s_cur->springs, dt, s_mountSettle);
			if (sample.traceRider) DriveSceneDiagnostics::TraceRider(s_bicycleRiderVisualPivot);
			DriveSceneDiagnostics::TraceMount(sample, {veh->position.z, s_fVertVel, s_dbgSuspImpZ, s_dbgSuspTx, s_dbgSuspTy, s_hkRoot ? s_hkRoot->m_transformWorld.rotate.cr[2][2] : 0, {s_cur->springs.fWheelSupport[0], s_cur->springs.fWheelSupport[1], s_cur->springs.fWheelSupport[2], s_cur->springs.fWheelSupport[3]}, s_visualGroundLift, s_cur->mountSuspension.hkRigDrop, s_mountSettle});
		}
		//the actor landing capture never reaches a hull, apply the armed descent
		//clamp to the body so it cannot bury itself while support builds. only
		//vehicles that jump on purpose need it, and a mounted unicycle tips over
		//when its settle is slowed
		if ((c.deckPropulsion || c.actionJump) && !c.hopper && HkActive()
			&& s_landCaptureTime > 0 && s_landCaptureHk < 0) {
			float maxDescent = -s_landCaptureHk / (70.0f * 0.0699219f);
			if (s_fVertVel < -maxDescent) HkSetVerticalVelocity(-maxDescent);
		}
		//hull vehicles never pass the creature move hook, the queued native launch
		//fires here for every hull with one pending
		ControllerSupport::TryBodyLaunch(s_cur->controllerSupport, c,
			(!c.hopper && s_airborne) || s_rollover || s_hkRollover.active,
			c.hopper ? s_hopperContact : (s_fFrontGnd || s_fRearGnd));
		auto heading = PlanarMotionRuntime::Publish(s_cur->planarMotion, s_dynamics,
			{bodyForward, bodyLeft}, dt, {s_rollover, s_tumbleGrounded, s_rolloverRecovering});
		sinA = heading.sine;
		cosA = heading.cosine;

		auto forceLean = ChassisPresentation::AdvanceForceLean(s_cur->chassisPresentation,
			c, s_dynamics, dt, maxFX, maxFY, s_cur->drivetrain.rpm);
		float ffPitch = forceLean.pitch, ffRoll = forceLean.roll;

		context.filterInfo = fi;
		motion = {sinA, cosA, velX, velY, headingVel, velAbs, vxSign, 0};
		lean = {ffPitch, ffRoll};
		return {steeringFrame, dp, tyreContact, tyreSurfaceFx, selfRightingAttitude, stabilizedAttitude, rolloverActive, balanceSteering, drivenContact,
			requestedThrottle, bodyThrottle, wheelThrottle, inclineAngle, forceX, forceY, forceXPrime, forceYPrime, crushDriveImpulse};
	}

	static void FinishVehicleStep(const VehicleStepContext& context,
		const VehicleStepControls& controls, const VehicleStepMotion& motion,
		const VehicleStepDrive& drive, const VehicleStepSupport& support,
		const VehicleStepLanding& landing, const VehicleStepPose& pose,
		const VehicleStepLean& lean)
	{
		TESObjectREFR* veh = context.vehicle;
		Actor* actor = context.actor;
		const Config& c = context.config;
		float dt = context.dt;
		UInt32 fi = context.filterInfo;
		float velX = motion.forward;
		float velY = motion.left;
		float headingVel = motion.horizontalSpeed;
		float vzMS = motion.verticalSpeed;
		float ffPitch = lean.pitch;
		float ffRoll = lean.roll;
		float carrierForward = landing.carrierForward;
		float carrierLeft = landing.carrierLeft;
		float motorcycleRiderCommand = drive.steeringFrame.rider;
		float steer = drive.steeringFrame.wheelAngle;
		float steerMaxAngle = drive.steeringFrame.maxAngle;
		float rackInputRate = drive.steeringFrame.rackRate;
		const auto& steeringEnvelope = drive.steeringFrame.envelope;
		auto tyreContact = drive.tyreContact;
		auto rolloverActive = drive.rolloverActive;
		auto drivenContact = drive.drivenContact;
		auto requestedThrottle = drive.requestedThrottle;
		auto bodyThrottle = drive.bodyThrottle;
		auto wheelThrottle = drive.wheelThrottle;
		auto forceX = drive.forceX;
		auto forceY = drive.forceY;
		auto forceXPrime = drive.forceXPrime;
		auto forceYPrime = drive.forceYPrime;
		auto throttle = controls.throttle;
		auto serviceBrake = controls.serviceBrake;
		auto handbrake = controls.handbrake;
		auto boost = controls.boost;
		const auto& planePitch = support.planePitch;
		const auto& planeRoll = support.planeRoll;
		const auto& tpTerr = support.tpTerr;
		const auto& trTerr = support.trTerr;
		const auto& compF = pose.compF;
		const auto& compR = pose.compR;
		const auto& compL = pose.compL;
		const auto& compRt = pose.compRt;
		const auto& posePitch = pose.posePitch;
		const auto& poseRoll = pose.poseRoll;
		float slipL = fabsf(s_dynamics.patch[2].wheelOmega
				* (c.wheelRadR / 70.0f)
			- s_dynamics.patch[2].velocityLong);
		float slipR = fabsf(s_dynamics.patch[3].wheelOmega
				* (c.wheelRadR / 70.0f)
			- s_dynamics.patch[3].velocityLong);
		float slipSpeed = slipL > slipR ? slipL : slipR;
		float speedSpin = slipSpeed / 8.0f;
		if (speedSpin > 1) speedSpin = 1;
		s_wheelspin = speedSpin;
		{
			TrackedRollTrace::StageScope rollTraceAssist(TrackedRollDiagnostic::kAssist);
			HkApplySnagAssist(veh, dt, c.tracked ? drive.wheelThrottle : throttle, serviceBrake, handbrake, headingVel, fi);
			BeachedAssist::Step(veh, dt, c.tracked ? drive.wheelThrottle : throttle, serviceBrake, handbrake, headingVel);
		}
		if (CarCrushClimb::Supports(c) && s_engineOn && !s_airborne && !rolloverActive && !s_cur->passiveMotion) {
			TrackedRollTrace::StageScope rollTraceCrush(TrackedRollDiagnostic::kCrush);
			CarCrushClimb::Step(veh, c, s_dynamics, support.suspensionFrame, {dt, throttle, (std::max)(serviceBrake, handbrake), fi, true, drive.crushDriveImpulse});
		}
		float yeeet = slipSpeed * 20.0f;
		s_driftP = (!s_airborne) ? forceYPrime + yeeet : 0;
		float traceSin = sinf(s_fAlpha), traceCos = cosf(s_fAlpha);
		float traceLong = traceSin * s_cur->planarMotion.fvWX + traceCos * s_cur->planarMotion.fvWY;
		float traceLat = -traceCos * s_cur->planarMotion.fvWX + traceSin * s_cur->planarMotion.fvWY;
		bool wheelAirTrace = tyreContact && c.nodeWheels
			&& (rolloverActive
				|| (!drivenContact && fabsf(requestedThrottle) > 0.001f));
		if (wheelAirTrace) {
			s_wheelAirTelem -= dt;
			if (s_wheelAirTelem <= 0) {
				s_wheelAirTelem = 1.0f;
				const char* wheelMode = rolloverActive ? "rollover"
													   : (s_airborne ? "airborne" : "unsupported");
				Log("wheelair: session %c ref %08X base %08X mode %s flags %u/%u/%u input/body/wheel %.2f/%.2f/%.2f coupled %u probe %u%u%u%u solver %u%u%u%u support %.2f/%.2f/%.2f/%.2f forceR %.2f/%.2f accel %.3f/%.3f vel %.2f->%.2f hk %u up %.3f rpm %.0f clutch %.3f axle %.1f omega %.2f/%.2f/%.2f/%.2f angle %.3f/%.3f",
					s_cur->passiveMotion ? 'C' : (s_cur == &s_playerSession ? 'P' : 'A'), s_cur->vehRefID,
					veh->baseForm ? veh->baseForm->refID : 0, wheelMode,
					s_rollover ? 1 : 0, s_hkRollover.active ? 1 : 0,
					s_airborne ? 1 : 0,
					requestedThrottle, bodyThrottle, wheelThrottle,
					drivenContact ? 1 : 0,
					s_cur->springs.fWheelGnd[0] ? 1 : 0, s_cur->springs.fWheelGnd[1] ? 1 : 0,
					s_cur->springs.fWheelGnd[2] ? 1 : 0, s_cur->springs.fWheelGnd[3] ? 1 : 0,
					s_dynamics.patch[0].supported ? 1 : 0,
					s_dynamics.patch[1].supported ? 1 : 0,
					s_dynamics.patch[2].supported ? 1 : 0,
					s_dynamics.patch[3].supported ? 1 : 0,
					s_dynamics.patch[0].support, s_dynamics.patch[1].support,
					s_dynamics.patch[2].support, s_dynamics.patch[3].support,
					s_dynamics.patch[2].forceLong, s_dynamics.patch[3].forceLong,
					s_dynamics.contactAccelerationLong, s_dynamics.accelerationLong,
					velX, traceLong, HkActive() ? 1 : 0, s_hkFrame.upDot, s_cur->drivetrain.rpm, s_cur->drivetrain.clutch,
					s_dynamics.axleTorque, s_dynamics.patch[0].wheelOmega,
					s_dynamics.patch[1].wheelOmega, s_dynamics.patch[2].wheelOmega,
					s_dynamics.patch[3].wheelOmega, s_wheelAng, s_rearWheelAng);
			}
		} else s_wheelAirTelem = 0;
		DynamicsDiagnostics::Frame diagnostics = {s_cfg, s_actions, s_stability};
		diagnostics.motion = {s_cur->springs.fCalibrated, s_trueHorizMS, s_trueVzMS, s_fSpeedAlpha,
			s_roadFollowHk, s_tpPrev, s_trPrev, s_cur->springs.fWheelGnd};
		diagnostics.presentation = {s_boostActive, s_boostCharge, s_cur->drivetrain.tireLoadFront,
			s_cur->drivetrain.tireLoadLeft, s_cur->chassisPresentation.fCarPitch, s_cur->chassisPresentation.fCarRoll, s_cur->wheelSurfaceRuntime.wheelSurface, s_cur->wheelSurfaceRuntime.wheelMaterial,
			s_tireSmokeWheel, s_tireDustWheel, s_tireSmokeScale, s_tireDustScale};
		diagnostics.steering = {s_steerEnvelopeG, s_fSteerDeg, s_steerCapDeg,
			s_steerBaseCap, s_steerAlignAngle};
		diagnostics.vehicle = s_vehRefID;
		diagnostics.driver = s_cur->passiveMotion ? "coast" : (s_cur == &s_playerSession ? "player" : "ai");
		DynamicsDiagnostics::Update(s_dynamics, diagnostics, s_cur->loadWindow, dt, traceLong, traceLat);
		SpringHealthDiagnostics::Update(s_cur->springHealth, s_cfg, s_actions,
			{s_cur->springs.fCalibrated, s_trueHorizMS, s_cur->springs.fSpringLen, s_cur->springs.fWheelGnd, s_cur->roadSupport.rideFallback,
				s_cur->roadSupport.rideRawF, s_cur->roadSupport.rideRawR, s_cur->springs.fAnchorF, s_cur->springs.fAnchorR, s_bodyOff},
			dt);
		DynamicsDiagnostics::Trace(diagnostics,
			{velX, velY, headingVel, forceXPrime, forceX, forceYPrime, forceY}, dt);
		s_simDbgTimer += dt;
		s_dbgTrueT += dt;
		if (s_simDbgTimer >= 1.0f) {
			s_simDbgTimer = 0;
			if (c.motorcycle)
				Log("motorcycle donut: active %u blocked %u hold %.2f blend %.2f input %.2f/%.2f/%.2f speed %.2f yaw %.2f spin %.2f tyreGap %.2f/%.2f -> %.2f/%.2f measured %u smokeContact %u",
					s_dynamics.donut.active, s_dynamics.donut.blocked, s_dynamics.donut.held,
					s_dynamics.donut.blend, s_actions.throttle, s_actions.handbrake, s_actions.steer,
					DrivingDynamics::SteeringReferenceSpeed(s_dynamics.forward, s_dynamics.left),
					s_dynamics.yawRate, s_cur->drivetrain.driveWheelMS,
					s_cur->wheelPose.motorcycleTyreGap[0], s_cur->wheelPose.motorcycleTyreGap[1],
					s_cur->wheelPose.motorcycleTyreResidual[0], s_cur->wheelPose.motorcycleTyreResidual[1],
					s_cur->wheelPose.motorcycleTyreMeasured,
					s_cur->wheelPose.motorcycleRearContactValid);
			float trueDbg = headingVel;
			if (s_dbgTrueValid && s_dbgTrueT > 0)
				trueDbg = sqrtf((veh->position.x - s_dbgTrueX) * (veh->position.x - s_dbgTrueX)
							  + (veh->position.y - s_dbgTrueY) * (veh->position.y - s_dbgTrueY))
					/ 70.0f / s_dbgTrueT;
			s_dbgTrueX = veh->position.x;
			s_dbgTrueY = veh->position.y;
			s_dbgTrueT = 0;
			s_dbgTrueValid = true;
			Log("fsim2: true %.1f cmd %.1f vz %.1f terr %.2f %.2f plane %.2f %.2f carry %.1f/%.1f comp %.1f %.1f %.1f %.1f ffP %.2f ffR %.2f bst %u fx %.1f/%.1f cut %u push %.0f/%.0f leash %u zcap %u truexy %.1f/%.1f", trueDbg, headingVel,
				vzMS, tpTerr, trTerr, planePitch, planeRoll, carrierForward, carrierLeft, compF, compR, compL, compRt, ffPitch, ffRoll, boost ? 1 : 0, forceXPrime, forceX,
				s_dbgRealityCuts, s_dbgPushXY, s_dbgPushZ, SuspensionSprings::Stats().contactLeash, s_dbgZCaps,
				s_trueWX, s_trueWY);
			Log("fsim: vX %.1f vY %.1f hv %.1f steer %.0f/%.1f env %.2f/%.2f rate %.1f alpha %.2f yawV %.2f moto %.3f/%.3f/%.3f/%+.3f ctl %.3f/%.3f beta %.3f yaw %.3f/%.3f tc %.2f spring [%.0f %.0f %.0f %.0f] whl [%.0f %.0f %.0f %.0f] gnd %d%d%d%d zOff %.0f vertV %.1f pApply %.1f rApply %.1f ffP %.1f ffR %.1f drift %.0f wall %u actor %u ramp %u asst %u",
				velX, velY, headingVel, s_fSteerDeg, steerMaxAngle,
				steeringEnvelope.blend, steeringEnvelope.lateralG,
				rackInputRate,
				s_fAlpha, s_fSpeedAlpha, s_dynamics.leanAngle, s_dynamics.leanRate,
				s_dynamics.patch[0].steer, s_dynamics.motorcycleRiderCommand,
				s_motorcycleIntent, s_motorcycleControl,
				s_dynamics.motorcycleSideslip,
				s_dynamics.motorcycleTargetYaw, s_dynamics.yawRate,
				s_dynamics.motorcycleThrottleScale,
				s_cur->springs.fSpringLen[0], s_cur->springs.fSpringLen[1], s_cur->springs.fSpringLen[2], s_cur->springs.fSpringLen[3],
				s_cur->springs.fWheelXl[0], s_cur->springs.fWheelXl[1], s_cur->springs.fWheelXl[2], s_cur->springs.fWheelXl[3],
				s_cur->springs.fWheelGnd[0] ? 1 : 0, s_cur->springs.fWheelGnd[1] ? 1 : 0, s_cur->springs.fWheelGnd[2] ? 1 : 0, s_cur->springs.fWheelGnd[3] ? 1 : 0,
				s_bodyOff, s_fVertVel2, posePitch, poseRoll, ffPitch, ffRoll, s_driftP,
				s_dbgWall, s_dbgWallActorReject, s_dbgRampReject, s_dbgAssist);
			Log("fsim3: sMin %.0f sMax %.0f miss %u wash %.1f zC %.1f ride %.1f rollMax %.1f clip %.1f@%u hull %.1f/%.1f anchorZ %.1f lift %.1f pen %.1f/%u body %.1f/%u airV %.1f/%.1f airP %.1f/%.1f/%.1f/%.1f airctl %.2f/%.4f airpull %u post %u cap %u road %.1f+%.1f/%u rail %.1f/%u sup %.2f/%.2f/%.2f/%.2f load %.2f/%.2f use %.2f/%.2f wh %.1f cl %.2f trip %.2f roll %u/%d/%.1f cam %.0f aircam %u/%.2f tumble %u up %.2f gap %.0f/%.0f body %u",
				SuspensionSprings::Stats().minimum, SuspensionSprings::Stats().maximum, s_dbgMiss,
				s_rollWash, s_cur->roadSupport.zConst, veh->position.z - (s_cur->springs.fGndZ[0] + s_cur->springs.fGndZ[1] + s_cur->springs.fGndZ[2] + s_cur->springs.fGndZ[3]) * 0.25f, VehiclePoseDiagnostics::PeakRoll(), WheelClearance::stats.clipMin, WheelClearance::stats.clipWheel,
				s_dbgHullClip, s_dbgHullPost, s_dbgHullAnchorZ, WheelClearance::stats.groundLift,
				s_dbgPlusMax, s_dbgBodyConstraint,
				s_dbgBodyTarget, s_dbgBodySettled,
				s_landingGate.flight ? s_airAttitude.pitchRate : 0.0f,
				s_landingGate.flight ? s_airAttitude.rollRate : 0.0f,
				s_airPresentation.cameraLag, s_airPresentation.heave,
				s_airPresentation.pitchJiggle, s_airPresentation.rollJiggle,
				s_cur->motorcycleAirPitchInput, s_cur->motorcycleAirPitchDelta,
				s_dbgAirTethers, s_dbgRoadPost, s_dbgLandCapture,
				s_dbgRoadPlane, s_dbgRoadGap, s_dbgRoadGapFrames,
				s_dbgRailAmp, s_dbgRailFrames,
				s_cur->springs.fWheelSupport[0], s_cur->springs.fWheelSupport[1], s_cur->springs.fWheelSupport[2], s_cur->springs.fWheelSupport[3],
				s_cur->drivetrain.tireLoadFront, s_cur->drivetrain.tireLoadLeft, s_cur->drivetrain.tireUseFront, s_cur->drivetrain.tireUseRear, s_cur->drivetrain.driveWheelMS, s_cur->drivetrain.clutch, s_dbgTripScore,
				s_rollover ? 1 : 0, s_rolloverWheel, s_rolloverTimer, DrivingCameraMotion::Read().distance,
				DrivingCameraMotion::Read().airTracking ? 1 : 0, DrivingCameraMotion::Read().airYaw,
				s_airAttitude.tumbling ? 1 : 0, s_dbgAirUp,
				s_dbgAirGap, s_dbgAirContactGap, s_dbgAirChassis);
			Log("fsim7: snag %s mode %s gate %02X dir %d stalled %.2f assist %.2f retry %.2f slip %.2f rise %.1f/%.1f/%.1f base %08X/%08X/%08X ramp %u probes %u starts %u lift %.3f support %.2f/%.2f/%.2f/%.2f reach %.2f/%.2f/%.2f/%.2f hkN %.0f/%.0f/%.0f/%.0f",
				HkSnagName(s_snag.kind), HkSnagSupportName(s_snag.supportMode),
				s_snag.gateMask, s_snag.direction, s_snag.stalledTime,
				s_snag.assistTime, s_snag.retryCooldown, s_snag.drivenSlip,
				s_snag.centerRise, s_snag.leadRise, s_snag.exitRise, s_snag.centerBase,
				s_snag.leadBase, s_snag.exitBase, s_snag.ramp ? 1 : 0,
				s_snagProbeCount, s_snagAssistCount, s_snag.liftDelta,
				s_cur->springs.fWheelSupport[0], s_cur->springs.fWheelSupport[1],
				s_cur->springs.fWheelSupport[2], s_cur->springs.fWheelSupport[3],
				s_cur->springs.suspensionReachExcess[0], s_cur->springs.suspensionReachExcess[1],
				s_cur->springs.suspensionReachExcess[2], s_cur->springs.suspensionReachExcess[3],
				s_hkSuspN[0], s_hkSuspN[1], s_hkSuspN[2], s_hkSuspN[3]);
			Log("wheelground: corrections %u max %.2f capped %u footprint %u/%.2f presentation %u/%.2f",
				WheelClearance::stats.groundCount, WheelClearance::stats.groundMax, WheelClearance::stats.groundCapped,
				WheelClearance::stats.footprintCount, WheelClearance::stats.footprintMax,
				WheelClearance::stats.presentationCount, WheelClearance::stats.presentationMax);
			if (s_cur == &s_playerSession && UsesWheelWidthGuard(c))
				WheelGuardDiagnostics::Summary(veh, s_cur->vehRefID, c,
					s_cur->wheelClearance.wheelClearanceLift, LandscapeHeightAt);
			if (c.tandemRear)
				Log("fsim6: tandem hit %u%u%u%u z %.1f/%.1f/%.1f/%.1f whl %.1f/%.1f/%.1f/%.1f sup %.2f/%.2f/%.2f/%.2f",
					s_tandemPhHit[0] ? 1 : 0, s_tandemPhHit[1] ? 1 : 0,
					s_tandemPhHit[2] ? 1 : 0, s_tandemPhHit[3] ? 1 : 0,
					s_tandemGndZ[0], s_tandemGndZ[1], s_tandemGndZ[2], s_tandemGndZ[3],
					s_cur->springs.tandemWheelXl[0], s_cur->springs.tandemWheelXl[1], s_cur->springs.tandemWheelXl[2], s_cur->springs.tandemWheelXl[3],
					s_cur->springs.tandemWheelSupport[0], s_cur->springs.tandemWheelSupport[1],
					s_cur->springs.tandemWheelSupport[2], s_cur->springs.tandemWheelSupport[3]);
			s_dbgWall = s_dbgWallActorReject = s_dbgRampReject = s_dbgAssist = 0;
			s_dbgRealityCuts = 0;
			SuspensionSprings::ResetContactLeash();
			s_dbgZCaps = s_dbgAirTethers = 0;
			s_dbgRoadPost = s_dbgLandCapture = 0;
			s_dbgRoadPlane = s_dbgRoadGap = 0;
			s_dbgRoadGapFrames = 0;
			s_dbgAirChassis = 0;
			s_dbgRailAmp = 0;
			s_dbgRailFrames = 0;
			WheelClearance::stats.groundLift = 0;
			s_dbgPushXY = s_dbgPushZ = 0;
			SuspensionSprings::ResetRange();
			s_dbgMiss = 0;
			VehiclePoseDiagnostics::ClearPeakRoll();
			WheelClearance::stats.clipMin = 999.0f;
			WheelClearance::stats.clipWheel = 0;
			WheelClearance::stats.groundMax = 0;
			WheelClearance::stats.groundCount = WheelClearance::stats.groundCapped = 0;
			WheelClearance::stats.footprintMax = 0;
			WheelClearance::stats.footprintCount = 0;
			WheelClearance::stats.presentationMax = 0;
			WheelClearance::stats.presentationCount = 0;
			s_dbgHullClip = s_dbgHullPost = 999.0f;
			s_dbgHullAnchorZ = 0;
			s_dbgPlusMax = 0;
			s_dbgBodyConstraint = 0;
			s_dbgBodySettled = 0;
			s_dbgTripScore = 0;
			if (SuspensionSprings::Stats().rearGraceMasked || SuspensionSprings::Stats().rearGraceReleased)
				Log("contact grace: rear masked %u released %u",
					SuspensionSprings::Stats().rearGraceMasked, SuspensionSprings::Stats().rearGraceReleased);
			SuspensionSprings::ResetRearGrace();
			s_snagProbeCount = s_snagAssistCount = 0;
		}
		ExhaustPresentation::Input exhaust;
		exhaust.dt = dt;
		exhaust.rpm = s_cur->drivetrain.rpm;
		exhaust.idleRPM = s_cfg.engineIdleRPM;
		exhaust.redlineRPM = s_cfg.engineRedlineRPM;
		exhaust.throttle = s_actions.throttle;
		exhaust.reverse = s_cfg.paddleReverse ? 0 : s_actions.reverse;
		exhaust.speed = s_cur->planarMotion.speed;
		exhaust.topSpeed = s_cfg.topSpeed;
		exhaust.healthFraction = s_dmgHpFrac;
		exhaust.engineOn = s_engineOn;
		ExhaustFx::Update(s_cur->exhaust, veh, exhaust);
		if (s_cfg.hotPipe) HotPipe::Ride(veh, s_cfg, s_engineOn, s_cur->drivetrain.rpm, s_actions.throttle,
			s_cur->planarMotion.speed / 70.0f, dt);
		//a hover platform has no exhaust to bang, the flag only lends it the motorcycle rig
		if (s_cfg.motorcycle && !s_cfg.hoverBike) MotorcycleDramaFx::Update(veh, dt);
		if (s_cfg.roost > 0) Roost::Update(veh, dt);
		if (s_cfg.hoverBike) {
			if (!UsesHoverBikeThrusters(s_cfg)) UpdateHoverJets(veh, dt);
			if (IsVtolAircraft(s_cfg)) {
				UpdateFlightAudio(veh, dt);
			}
		}
		if (!s_aiDriving && s_cfg.weaponLow && !DrivingWeapons::Stowed()) {
			if (UsesTankTurret(s_cfg)) TankTurret::Steer(veh, s_cfg, s_heading, dt, {s_hkBody, 0, nullptr});
			else DrivingWeapons::Steer(veh, s_heading, dt, {s_hkBody, 0, nullptr});
		}
	}

	static bool VehicleStep(TESObjectREFR* veh, PlayerCharacter* pc, float dt, float throttle,
		float serviceBrake, float handbrake, bool boost, float steerInput)
	{
		if (s_cfg.fixedWing) {
			auto impact = Plane::Step(veh, dt, serviceBrake);
			if ((s_engineOn || s_engStartTimer > 0) && Plane::EnginesFailed(veh->refID)) EngineCut("plane engines failed");
			//the one-body health api queues wreck swaps after this physics pass
			if (impact.damage > 0) {
				UInt32 id = veh->refID;
				float before = OneBody::Health(id);
				float amount = impact.damage * VehicleBaseHealth(veh) * s_cfg.crashDamageMult / .04f;
				if (impact.cutEngine && amount > 0) EngineCut("plane impact");
				if (!DamageVehicle(veh, amount)) return false;
				Log("plane damage %08X: impact %.2f fraction %.4f amount %.1f health %.1f>%.1f",
					id, impact.speed, impact.damage, amount, before, OneBody::Health(id));
			}
			s_fCollVel = 0;
			return true;
		}
		if (s_cfg.boat) {
			return StepBoat(veh, dt, throttle, steerInput);
		}
		Actor* actor = veh && veh->IsActor() ? (Actor*)veh : nullptr;
		static Config s_riderCfg;
		bool riderScaled = s_cur == &s_playerSession && !s_aiDriving && pc;
		s_riderStep = riderScaled ? RiderFitness::Evaluate(pc, veh, s_cfg) : ::RiderFitness::Factors();
		if (riderScaled) {
			s_riderCfg = s_cfg;
			RiderFitness::ScaleConfig(s_riderCfg, s_riderStep);
		}
		VehicleStepContext context = {veh, pc, actor, riderScaled ? s_riderCfg : s_cfg, dt, 0};
		VehicleStepControls controls = {throttle, serviceBrake, handbrake, steerInput, boost};
		VehicleStepMotion motion = {};
		VehicleStepLean lean = {};
		auto drive = PrepareVehicleStepDynamics(context, controls, motion, lean);
		CarCrushClimb::Input crushInput{dt, controls.throttle, (std::max)(controls.serviceBrake, controls.handbrake),
			context.filterInfo, s_engineOn && !s_airborne && !drive.rolloverActive && !s_cur->passiveMotion};
		if (!CarCrushClimb::Begin(veh, context.config, crushInput)
			|| !HkDrainBumpCandidate(veh, context.config, crushInput, fabsf(s_cur->planarMotion.speed))) return false;
		if (!ResolveVehicleStepCollisions(context, motion, drive.tyreContact, controls.throttle, lean.roll)) return false;
		VehicleStepGeometry geometry;
		VehicleStepSupport support;
		SampleVehicleStepSupport(context, motion.verticalSpeed, drive.selfRightingAttitude, geometry, support);
		auto landing = AdvanceVehicleStepLanding(context, geometry, support, motion,
			drive.selfRightingAttitude, drive.stabilizedAttitude, drive.inclineAngle);
		if (!landing.continuation) return false;
		auto pose = ApplyVehicleStepPose(context, geometry, support, motion, drive.dp,
			landing.landedThisFrame,
			{drive.selfRightingAttitude, drive.stabilizedAttitude, drive.balanceSteering}, lean);
		if (!pose.continuation) return false;
		PresentVehicleStepWheels(context, motion, support, pose,
			drive.balanceSteering, drive.rolloverActive, drive.tyreSurfaceFx);
		FinishVehicleStep(context, controls, motion, drive, support, landing, pose, lean);
		return true;
	}

	bool UpdatePassiveVehiclePhysics(TESObjectREFR* veh, float dt)
	{
		if (!veh || !s_cur->passiveMotion || !HkFramePrep(veh, dt)) return false;
		s_actions = DriveActions();
		s_handbrake = false;
		UpdateHkRollover(dt);
		VehicleImpact::FrameBegin(dt);
		if (UsesHoverBikeThrusters(s_cfg) && s_cfg.oneBody) {
			s_cur->planarMotion.speed = (s_hkFrame.fwdX * s_cur->planarMotion.fvWX + s_hkFrame.fwdY * s_cur->planarMotion.fvWY) * 70;
			HkPoseVehicle(veh);
		} else if (s_cfg.motorcycle && s_cfg.oneBody && !s_cfg.hoverBike) {
			//a riderless bike is a free rigid body, with no tyre solver or suspension preload
			s_cur->planarMotion.speed = (s_hkFrame.fwdX * s_cur->planarMotion.fvWX + s_hkFrame.fwdY * s_cur->planarMotion.fvWY) * 70;
			HkPoseVehicle(veh);
			s_wheelAng = fmodf(s_wheelAng + s_dynamics.patch[0].wheelOmega * dt, 6.2831853f);
			s_rearWheelAng = fmodf(s_rearWheelAng + s_dynamics.patch[2].wheelOmega * dt, 6.2831853f);
			float spinDown = expf(-dt);
			s_dynamics.patch[0].wheelOmega *= spinDown;
			s_dynamics.patch[2].wheelOmega *= spinDown;
			if (UInt8* root = GetVehicleNode(veh)) {
				SuspensionWheelVisualFrame wheels;
				const float rail[4] = {};
				PoseSuspensionWheels(root, rail, wheels);
			}
			s_hkTelem -= dt;
			if (s_hkTelem <= 0) {
				s_hkTelem = 2;
				const auto& motion = ((hkpRigidBody*)s_hkBody)->motion;
				const auto& pos = motion.motionState.transform.translation;
				Log("coast: motorcycle %08X native ref %.1f/%.1f/%.1f body %.1f/%.1f/%.1f velocity %.2f/%.2f/%.2f up %.2f motion %u",
					veh->refID, veh->position.x, veh->position.y, veh->position.z,
					pos.x * kGameUnitsPerHavok, pos.y * kGameUnitsPerHavok,
					pos.z * kGameUnitsPerHavok, s_cur->planarMotion.fvWX, s_cur->planarMotion.fvWY, s_fVertVel,
					s_hkFrame.upDot, motion.type);
			}
		} else if (!VehicleStep(veh, PlayerCharacter::GetSingleton(), dt, 0, 0, 0, false, 0)) return false;
		if (HkActive() && (IsMotorized(s_cfg) || s_cfg.hopper))
			UpdateRunOver(veh, dt, s_cfg.hopper ? kRunOver_RagdollOnly : kRunOver_Damage);
		VehicleImpact::FramePresent();
		return HkActive();
	}

	static void UpdateVehicleAudio(float dt, float throttle, float brake, bool boosting)
	{
		auto start = VehicleAudioFrame::Prepare(s_aiDriving, s_loadAudioFade, s_engStartTimer, dt);
		if (start != VehicleAudioFrame::Start::Continue) {
			if (start == VehicleAudioFrame::Start::StartLoops) StartVehicleLoops();
			return;
		}
		float audioRpm = s_cur->drivetrain.rpm, audioThrottle = throttle, audioTorque = s_cur->drivetrain.torqueNorm;
		//a rotor carrying the aircraft is the engine: its speed is the rpm and its load the
		//throttle, the car gearbox underneath says nothing about what the air is doing
		if (IsVtolAircraft(s_cfg)) {
			float rotor = Rotorcraft::Get(s_vehRefID).speed;
			rotor = rotor < 0 ? 0 : rotor > 1 ? 1
											  : rotor;
			audioRpm = s_cfg.engineIdleRPM + (s_cfg.engineRedlineRPM - s_cfg.engineIdleRPM) * rotor;
			audioThrottle = audioTorque = Rotorcraft::AudioLoad(s_vehRefID);
		}
		SessionAudio::MixInput input;
		input.speed = s_cur->planarMotion.speed;
		input.rpm = audioRpm;
		input.throttle = audioThrottle;
		input.brake = brake;
		input.boosting = boosting;
		input.torqueNorm = audioTorque;
		input.clutch = s_cur->drivetrain.clutch;
		input.engineOn = s_engineOn;
		input.exiting = s_cur->audio.frame.dismountAudioStarted;
		input.profileAudio = ProfileAudio();
		input.airborne = s_airborne;
		input.mountPhase = s_mountPhase;
		input.load = s_dynamics.sumLoad;
		input.accelerationLat = s_dynamics.accelerationLat;
		for (unsigned w = 0; w < 4; ++w)
			input.wheel[w] = {s_dynamics.patch[w].slipPower, s_cur->wheelSurfaceRuntime.wheelSurface[w]};
		VehicleAudioFrame::Present(s_cur->audio, s_cfg, input,
			{audioRpm, audioTorque, s_cur->drivetrain.clutch, s_cur->drivetrain.gear,
				s_cur->boostCharge, s_cur->dynamics},
			CurrentSoundSource(), dt);
	}

	ShipWeapons::Shot FireAimedVehicleWeapon(TESObjectREFR* veh, TESForm* wf,
		const float* dir, bool dirValid, bool missile, UInt32 targetID,
		const ShipWeapons::LaunchOptions& options)
	{
		float fallback[3] = {sinf(s_heading), cosf(s_heading), 0};
		Actor* attacker = s_cur == &s_playerSession && s_playerSession.driveActive
				&& veh && veh->refID == s_playerSession.vehRefID
			? PlayerCharacter::GetSingleton()
			: nullptr;
		ShipWeapons::Shot shot = ShipWeapons::Fire(veh, attacker, (TESObjectWEAP*)wf,
			dirValid ? dir : fallback, missile, targetID, options);
		return shot;
	}

	static HorseFall::LandingForecast HorseLandingForecast(Actor* mount,
		PlayerCharacter* pc, const HorseFall::Sample& sample)
	{
		if (!mount || !mount->parentCell
			|| !mount->parentCell->IsAttached()
			|| !sample.valid || sample.velocity.z >= 0) return HorseFall::kUnknown;
		UInt32 filter = VehicleFilterInfo(mount, LAYER_CAMERAPICK);
		for (unsigned i = 1; i <= HorseFall::kLandingProbes; ++i) {
			float t = HorseFall::kLandingLookahead * i / HorseFall::kLandingProbes;
			float x = (sample.position.x + sample.velocity.x * t) * HavokBody::kMetresToGame;
			float y = (sample.position.y + sample.velocity.y * t) * HavokBody::kMetresToGame;
			float z = sample.position.z * HavokBody::kMetresToGame;
			GroundProbePolicy policy;
			policy.above = 0;
			policy.below = (HorseFall::kLandingMargin - sample.velocity.z * t) * HavokBody::kMetresToGame;
			GroundContactTrace trace;
			NiVector3 normal;
			float ground = 0;
			bool hit = ProbeGroundSelected(x, y, z, filter, &ground, nullptr, nullptr,
				mount, pc, nullptr, nullptr, &normal, &trace, &policy);
			if (trace.busy || trace.budget || trace.invalid) return HorseFall::kUnknown;
			if (hit && std::isfinite(ground) && ground <= z && ground >= z - policy.below
				&& std::isfinite(normal.z) && normal.z > 0) return HorseFall::kSoon;
		}
		return HorseFall::kClear;
	}

	static bool ProcessHorseFall(Actor* mount, PlayerCharacter* pc, float dt)
	{
		if (s_cur->livingMountFallCooldown > 0) s_cur->livingMountFallCooldown -= dt;
		if (s_cur->livingMountFallLogTimer > 0) s_cur->livingMountFallLogTimer -= dt;
		HorseFalls::Event event, strongest;
		bool sampled = false;
		unsigned cursor = 0;
		while (HorseFalls::TakeEvent(mount, event, cursor)) {
			if (!sampled || event.impact.severity > strongest.impact.severity
				|| (event.impact.severity == strongest.impact.severity
					&& (event.impact.speed > strongest.impact.speed
						|| (event.impact.speed == strongest.impact.speed && event.impact.landing)))) strongest = event;
			sampled = true;
		}
		if (!sampled) return false;
		if (s_cur->livingMountFallLogTimer <= 0 || strongest.impact.landing
			|| strongest.impact.severity != HorseFall::kClean) {
			s_cur->livingMountFallLogTimer = 0.5f;
			Log("horse fall: %08X state %u/%u support %u/%u velocity %.2f/%.2f/%.2f -> %.2f/%.2f/%.2f m/s gravity %.2f restoredZ %.2f impact %.2f kind %u scale %.6f contact %u/%u landed %u normal %.2f/%.2f/%.2f continuous %u drop %.2fm native %.2f/%.2fm air %.2fs tracked %u descent %.2fs qualified %u",
				mount->refID, strongest.before.state, strongest.after.state,
				strongest.before.support, strongest.after.support,
				strongest.before.velocity.x, strongest.before.velocity.y, strongest.before.velocity.z,
				strongest.after.velocity.x, strongest.after.velocity.y, strongest.after.velocity.z,
				strongest.after.gravity, strongest.restoredZ, strongest.impact.speed,
				(unsigned)strongest.impact.severity, strongest.after.velocityUnits,
				(unsigned)strongest.before.supported, (unsigned)strongest.after.supported,
				(unsigned)strongest.after.landed, strongest.after.normal.x,
				strongest.after.normal.y, strongest.after.normal.z, (unsigned)strongest.before.continuous,
				strongest.after.flight.drop, strongest.before.nativeDrop, strongest.after.nativeDrop,
				strongest.after.flight.seconds, (unsigned)strongest.after.flight.active,
				strongest.after.flight.descentSeconds, (unsigned)strongest.after.flight.falling);
		}
		if (s_mountPhase || ActorInWater(mount) || ActorInWater(pc)) return false;
		if (strongest.impact.severity == HorseFall::kClean) {
			if (HorseFall::WantsLandingPresentation(strongest.impact,
					strongest.after.flight)
				&& s_cur->livingMountFallPresentation.falling
				&& s_cur->livingMountFallCooldown <= 0
				&& !mount->GetDead()) {
				auto mountContinuation = RideContinuation::Capture(mount);
				auto riderContinuation = RideContinuation::Capture(pc);
				HorseMount::ReleaseJumpForFall(pc, mount);
				if (!RideContinuation::Current(mountContinuation)
					|| !RideContinuation::Current(riderContinuation)) return true;
				s_livingMountJumping = false;
				s_livingMountLandTimer = HorseFall::kHeavySeconds;
				s_cur->livingMountFallCooldown = HorseFall::kHeavySeconds;
				Log("horse fall: heavy landing %.2f m/s after %.2fm", strongest.impact.speed,
					strongest.after.flight.drop);
			}
			return false;
		}
		if (strongest.impact.severity == HorseFall::kStumble) {
			if (s_cur->livingMountFallCooldown > 0 || mount->GetDead()) return false;
			s_cur->livingMountFallCooldown = HorseFall::kStumbleSeconds;
			s_livingMountLandTimer = 0;
			auto mountContinuation = RideContinuation::Capture(mount);
			auto riderContinuation = RideContinuation::Capture(pc);
			if (s_livingMountSolo != 0xFF) HorseMount::StopSoloClip(mount);
			if (!RideContinuation::Current(mountContinuation)
				|| !RideContinuation::Current(riderContinuation)) return true;
			s_livingMountSolo = 0xFF;
			bool paired = HorseMount::Stumble(pc, mount);
			if (!RideContinuation::Current(mountContinuation)
				|| !RideContinuation::Current(riderContinuation)) return true;
			Log("horse fall: stumble %.2f m/s, brace pair %u", strongest.impact.speed, paired ? 1u : 0u);
			return false;
		}
		UInt32 horseID = mount->refID;
		uint32_t generation = HorseTravel::CurrentGeneration();
		float heading = s_heading;
		auto mountContinuation = RideContinuation::Capture(mount);
		auto riderContinuation = RideContinuation::Capture(pc);
		auto rideContinuation = RideContinuation::CapturePlayer(mount);
		auto* controller = GetCharCtrl(mount);
		auto current = [&]() {
			return RideContinuation::Current(mountContinuation)
				&& RideContinuation::Current(riderContinuation)
				&& RideContinuation::CurrentPlayer(rideContinuation)
				&& HorseTravel::CurrentBinding(horseID, generation)
				&& GetCharCtrl(mount) == controller;
		};
		bool horseRagdoll = HorseFalls::BeginCrash(mount);
		if (!current()) return true;
		float damage = HorseFall::RiderDamage(strongest.impact.speed);
		if (s_cfg.mountSurfaceJumpSounds) {
			HorseImpactAudio::Configure(mount, generation, true);
			HorseHoofContact::Surface surface;
			bool haveSurface = HorseHoofContact::ReadSurface(0, surface);
			auto cue = HorseImpactAudio::Crash(horseID, generation,
				{mount->position.x, mount->position.y, mount->position.z},
				reinterpret_cast<uintptr_t>(mount->parentCell), haveSurface ? &surface : nullptr);
			if (cue.path) PlayAttachedVehicleSound(cue.path, 1.0f);
		} else {
			PlayVehicleSound("Data\\Sound\\fx\\drivables\\hap_horse\\jump\\landing.wav");
		}
		if (!current()) return true;
		//the rider's controller, visibility and gravity must be released before native
		//knockdown; placing him at the normal exit would teleport away the impact.
		StopLivingMount(false, false, nullptr, VehicleCamera::kNormalExit);
		pc = PlayerCharacter::GetSingleton();
		HorseFalls::Push(pc, strongest.before.velocity, 1.25f, heading);
		TESForm* form = LookupForm(horseID);
		mount = form && form->IsActor() ? (Actor*)form : nullptr;
		if (horseRagdoll) HorseFalls::Push(mount, strongest.before.velocity, -0.5f, heading);
		pc = PlayerCharacter::GetSingleton();
		if (pc && !pc->GetDead()) pc->DamageHealthAndFatigue(damage, 0, nullptr);
		Log("horse fall: crash %08X at %.2f m/s, rider damage %.1f, horse ragdoll requested %u",
			horseID, strongest.impact.speed, damage, horseRagdoll ? 1u : 0u);
		return true;
	}

	static float MountSeatHeight(bool firstPerson, float saddleHeight)
	{
		return MountSeat::Height(s_cfg, firstPerson, saddleHeight);
	}

	static void SetRiderCapsuleCollision(Actor* rider, Actor* mount, bool ignorePartner)
	{
		if (ignorePartner) MountProxyPair::Bind(rider, mount);
		else if (rider) MountProxyPair::Unbind(rider->refID);
	}

	float HorseBoarding::ExitSpeed(unsigned id)
	{
		const auto& bank = s_playerSession;
		if (!bank.driving || bank.vehRefID != id || bank.mountSwimming.livingMountSwimming
			|| bank.mountJump.livingMountJumping || bank.mountTemperament.seconds > 0) return NAN;
		return bank.planarMotion.speed;
	}

	static void UpdateLivingMount(Actor* mount, PlayerCharacter* pc, float dt)
	{
		TraceCameraHandoff("mount-update");
		SetVehicleLifeState(mount, Actor::kLifeState_Restrained);
		MountSeat::SyncHome(s_cur->mountSeat, mount);
		bool exitKey = RideControls::Held(RideControls::Action::Exit);
		if (exitKey && !s_prevExitKey && !s_mountPhase && !Racing::Hold(mount->refID)) {
			s_prevExitKey = true;
			bhkCharacterController* gateController = (bhkCharacterController*)GetCharCtrl(mount);
			bool settled = !s_livingMountJumping && s_livingMountSolo == 0xFF
				&& s_livingMountAirSeconds <= 0 && gateController
				&& gateController->chrContext.hkState == hkpCharacterState::kState_OnGround;
			TESObjectREFR* crosshair = GetCrosshairRef();
			if (HorseGateTransit::TryActivate(pc, mount, crosshair, settled)) return;
			if (HorseTethers::IsPost(crosshair)) {
				float dx = mount->position.x - crosshair->position.x;
				float dy = mount->position.y - crosshair->position.y;
				float dz = mount->position.z - crosshair->position.z;
				if (dx * dx + dy * dy + dz * dz <= 384.0f * 384.0f
					&& TryBeginHorseTether(mount, crosshair))
					return;
			}
			RideTransition::BeginExit(s_cur->transition);
			return;
		}
		s_prevExitKey = exitKey;
		auto mountContinuation = RideContinuation::Capture(mount);
		auto riderContinuation = RideContinuation::Capture(pc);
		auto rideContinuation = RideContinuation::CapturePlayer(mount);
		uint32_t travelGeneration = HorseTravel::CurrentGeneration();
		uint32_t mountID = mount->refID;
		auto currentMount = [&]() {
			return HorseTravel::CurrentBinding(mountID, travelGeneration)
				&& RideContinuation::Current(mountContinuation)
				&& RideContinuation::Current(riderContinuation)
				&& RideContinuation::CurrentPlayer(rideContinuation);
		};
		HorseImpactAudio::Configure(mount, HorseTravel::CurrentGeneration(), s_cfg.mountSurfaceJumpSounds);
		bool waterChanged = MountSwimming::Observe(s_cur->mountSwimming, mount);
		if (waterChanged) HorseObstacleRuntime::Reset();
		if (!currentMount()) return;
		ClearMountHeadTrack(mount);
		bool rearChord = MountAbility::Rear(s_cfg) && !s_mountPhase && !RideControls::Held(RideControls::Action::MoveForward)
			&& RideControls::Held(RideControls::Action::Boost) && RideControls::Held(RideControls::Action::MoveBack);
		s_actions = s_mountPhase == 1 ? DriveActions() : SampleDriveActions();
		if (Racing::Hold(mount->refID)) {
			s_actions = DriveActions();
			s_actions.brake = 1;
		}
		bhkCharacterController* controller =
			(bhkCharacterController*)GetCharCtrl(mount);
		bool onGround = controller
			&& controller->chrContext.hkState == hkpCharacterState::kState_OnGround;
		bool inAir = controller
			&& (controller->chrContext.hkState == hkpCharacterState::kState_Jumping
				|| controller->chrContext.hkState == hkpCharacterState::kState_InAir);
		auto fallSample = HorseFalls::Read(mount, controller);
		auto flight = HorseFalls::FlightFor(fallSample, dt);
		auto& fallPresentation = s_cur->livingMountFallPresentation;
		bool wasFalling = fallPresentation.falling;
		auto oldForecast = fallPresentation.forecast;
		bool falling = s_cfg.mountFallClips && HorseFall::PresentFall(fallPresentation, fallSample, flight, dt, [&]() { return HorseLandingForecast(mount, pc, fallSample); });
		if (!s_cfg.mountFallClips) {
			fallPresentation = {};
			falling = false;
		}
		if (s_cfg.mountFallClips && flight.falling && !falling
			&& oldForecast == HorseFall::kUnchecked
			&& fallPresentation.forecast != HorseFall::kUnchecked)
			Log("horse fall: pose held (%s), lookahead %.2fs, descent %.2fs speed %.2f m/s",
				fallPresentation.forecast == HorseFall::kSoon ? "landing imminent" : "ground query unavailable",
				HorseFall::kLandingLookahead, flight.descentSeconds, -fallSample.velocity.z);
		if (falling) {
			bool released = HorseMount::ReleaseJumpForFall(pc, mount);
			if (!currentMount() || GetCharCtrl(mount) != (UInt8*)controller) return;
			if (!wasFalling || released || s_livingMountJumping)
				Log("mount: fall pose after %.2fm below takeoff, %.2fs airborne, descent %.2fs speed %.2f m/s, ground clear %.2fs",
					flight.takeoffZ - fallSample.position.z, flight.seconds, flight.descentSeconds,
					-fallSample.velocity.z, HorseFall::kLandingLookahead);
			s_livingMountJumping = false;
			s_livingMountSawAirborne = false;
			s_livingMountJumpTime = 0;
			s_hopperLaunchMS = 0;
			s_jumpGrace = 0;
		}
		//dev probe: what the engine does with a ridden horse in water
		{
			static float s_mountWaterLog = 0;
			s_mountWaterLog -= dt;
			float waterZ = 0;
			if (s_mountWaterLog <= 0 && VehicleWaterRuntime::WaterHeight(mount, waterZ)
				&& waterZ > mount->position.z - 40.0f) {
				s_mountWaterLog = 1.0f;
				static NiVector3 s_mountWaterPrev;
				float mx = mount->position.x - s_mountWaterPrev.x, my = mount->position.y - s_mountWaterPrev.y;
				Log("mount: water %.1f horse z %.1f (%.1f under) cc state %u inWater %u swimming %u rider z %.1f speed %.0f measured %.0f u/s",
					waterZ, mount->position.z, waterZ - mount->position.z,
					controller ? (UInt32)controller->chrContext.hkState : 99u,
					mount->inWater, mount->isSwimming, pc->position.z, s_cur->planarMotion.speed, sqrtf(mx * mx + my * my));
				s_mountWaterPrev = mount->position;
			}
		}
		bool actionLocked = HorseMount::ActionActive();
		//a jump pair keeps its takeoff momentum, every other pair holds the horse still
		bool actionCoasts = actionLocked && HorseMount::ActionCoasts();
		//a fright: the horse is hurt or a blast goes off beside it. the rider's foe
		//is the likely source, without one the horse runs straight on
		MountTemperament::PollHealth(s_cur->mountTemperament, mount, pc,
			{s_driving, s_cfg.livingMount != 0, s_heading, !s_cfg.mountGhoul}, dt);
		bool patActive = HorseMount::PatActive();
		if (patActive) {
			UInt32 cancel = s_mountedPatInput.Update(MountedPatControls(OSInputGlobals::GetSingleton()));
			if (s_mountPhase || !onGround || inAir || s_livingMountSwimming
				|| s_cur->mountTemperament.seconds > 0 || s_livingMountJumping
				|| pc->GetDead() || mount->GetDead()
				|| pc->pcInCombat || mount->IsInCombat(false)
				|| pc->GetHasKnockedState() || mount->GetHasKnockedState() || cancel) {
				HorseMount::CancelPat(cancel ? "player-input" : "unsafe");
				patActive = false;
			} else {
				s_actions = DriveActions();
				s_actions.brake = 1.0f;
				rearChord = false;
			}
		}
		bool panicRear = MountTemperament::TakeRear(s_cur->mountTemperament,
			actionLocked, onGround, s_livingMountJumping, s_cur->planarMotion.speed);
		if (panicRear && MountAbility::Rear(s_cfg)) rearChord = true;
		bool rearReady = rearChord && !actionLocked && onGround
			&& !s_livingMountJumping && !s_livingMountSwimming && std::fabs(s_cur->planarMotion.speed) <= 0.5f;
		//a drawn weapon hands the turn back to the keys so aiming never swings the horse
		if (HorseLook::state.owner == mount->refID && HorseLook::state.TakeTap()) StepRideView(pc, true, 0);
		bool freeLook = HorseLook::state.owner == mount->refID && HorseLook::state.Detached();
		bool lookKey = !freeLook && pc->IsThirdPerson() && RideControls::Held(RideControls::Action::LookBack);
		bool viewSteer = !lookKey && s_cfg.mountViewSteer && !(pc->baseProcess && (pc->baseProcess->IsWeaponOut() || pc->baseProcess->GetWantsWeaponOut()));
		float intentYaw = HorseLook::state.owner == mount->refID ? HorseLook::state.Intent(pc->rotation.z) : pc->rotation.z;
		float steer = viewSteer && s_actions.reverse <= 0.05f
			? LivingMount::ViewSteer(intentYaw, s_heading, s_actions.throttle,
				  s_actions.steer, s_cfg.mountViewSteerCone, s_cur->mountMotion.viewForwardBlend, dt)
			: (s_cur->mountMotion.viewForwardBlend = 0, s_actions.steer);
		{
			//lightweight 10hz forward feelers gently deflect around isolated rocks/trees/posts without fighting open gates or explicit steering
			static float s_feelerTimer = 0, s_feelerBias = 0;
			static UInt32 s_feelerMount = 0;
			if (s_feelerMount != mountID || s_mountPhase || !onGround || inAir || actionLocked || s_livingMountSwimming
				|| Racing::Hold(mountID) || s_actions.throttle <= 0.05f || s_cur->planarMotion.speed <= 60.0f
				|| std::fabs(s_actions.steer) >= 0.5f) {
				s_feelerMount = mountID;
				s_feelerTimer = 0;
				s_feelerBias = 0;
			} else {
				s_feelerTimer -= dt;
				if (s_feelerTimer <= 0) {
					s_feelerTimer = 0.1f;
					float reach = LivingMount::Clamp(s_cur->planarMotion.speed * 0.45f, 110.0f, 260.0f);
					UInt32 filter = 0;
					((UInt32 * (__thiscall*)(Actor*, UInt32*)) kAddr_GetActorFilterInfo)(mount, &filter);
					filter = (filter & 0xFFFF0000) | 37;
					float oz = mount->position.z + 65.0f;
					auto cast = [&](float offsetRad, float& frac) {
						float ang = s_heading + offsetRad;
						float f = 1.0f;
						UInt32 hitActor = 0;
						TESObjectREFR* owner = nullptr;
						if (!ProbeRay(mount->position.x, mount->position.y, oz,
								mount->position.x + sinf(ang) * reach, mount->position.y + cosf(ang) * reach, oz,
								filter, &f, &hitActor, &owner)) return false;
						if (owner == mount || owner == pc || hitActor == mountID || hitActor == pc->refID) return false;
						frac = f;
						return f < 0.92f;
					};
					float leftFrac = 1.0f, rightFrac = 1.0f;
					bool hitLeft = cast(-0.35f, leftFrac);
					bool hitRight = cast(0.35f, rightFrac);
					if (hitLeft && !hitRight) s_feelerBias = 0.32f * (1.0f - leftFrac);
					else if (hitRight && !hitLeft) s_feelerBias = -0.32f * (1.0f - rightFrac);
					else s_feelerBias = 0;
				}
				steer = LivingMount::Clamp(steer + s_feelerBias, -1.0f, 1.0f);
			}
		}
		LivingMount::Input command = MountGaitInput::Read(s_cur->mountGaitInput, s_actions, s_cfg,
			s_cfgGlobal.horseGaitLadder, s_mountPhase != 0, patActive, rearChord, s_cur->planarMotion.speed, steer, dt,
			s_livingMountSwimming);
		auto& stop = s_cur->mountMotion.hardStop;
		bool stopAllowed = !s_mountPhase && onGround && !inAir && !s_livingMountJumping
			&& !s_livingMountSwimming && !falling && (!actionLocked || HorseMount::PivotActive())
			&& !patActive && !rearChord
			&& !rearReady && s_cur->mountTemperament.seconds <= 0 && !Racing::Hold(mountID)
			&& command.forward <= .05f;
		bool wasBraking = stop.active;
		bool stopPlant = stop.Step(stopAllowed, s_cur->planarMotion.speed, s_cfg.mountCanterThreshold,
			std::fmax(command.brake, command.reverse), s_actions.steer, dt);
		if (stopPlant) {
			command.reverse = 0;
			command.brake = 1;
			if (stop.stopped > 0) command.steer = s_actions.steer;
		}
		if (wasBraking != stop.active)
			Log("horse hard stop: %08X %s speed %.1f steer %.2f", mountID,
				stop.active ? "engaged" : "released", s_cur->planarMotion.speed, s_actions.steer);
		auto& footwork = s_cur->horseFootwork;
		auto oldFootwork = footwork.mode;
		bool footworkSafe = !s_mountPhase && onGround && !inAir && !s_livingMountSwimming
			&& !s_livingMountJumping && !falling && !actionLocked && !patActive && !rearChord
			&& s_cur->mountTemperament.seconds <= 0 && s_cur->livingMountFallCooldown <= 0
			&& !pc->GetDead() && !mount->GetDead() && !pc->GetHasKnockedState() && !mount->GetHasKnockedState()
			&& MountAbility::Footwork(s_cfg) && !DriveByArmed(pc) && !Racing::Hold(mount->refID)
			&& !RideControls::Held(RideControls::Action::Jump) && !RideControls::Held(RideControls::Action::Horn)
			&& !RideControls::Held(RideControls::Action::HorseCare)
			&& !HorseMovingCare::OwnsPose(mountID, pc->refID)
			&& s_actions.throttle <= .05f && s_actions.reverse <= .05f && s_actions.brake <= .05f
			&& s_actions.handbrake <= .05f && !s_actions.boost;
		HorseFootwork::Step(footwork, {mountID, travelGeneration, RideControls::Held(RideControls::Action::Footwork), footworkSafe, HorseMotion::FootworkReady(0), s_actions.steer, s_cur->planarMotion.speed, s_cfg.animSpeedBase, s_heading, dt});
		bool footworkOwned = HorseFootwork::Owns(footwork);
		bool footworkStepping = HorseFootwork::Stepping(footwork);
		if (oldFootwork != footwork.mode)
			Log("horse footwork: %08X mode %u -> %u held %u ready %u", mountID,
				unsigned(oldFootwork), unsigned(footwork.mode), unsigned(footwork.held), unsigned(HorseMotion::FootworkReady(0)));
		if (footworkOwned) {
			command = {};
			command.brake = 1;
			viewSteer = false;
		}
		float walkTop = s_cfg.mountRunThreshold > 0 ? s_cfg.mountRunThreshold * 0.875f : 0;
		HorseObstacle::Input obstacleInput;
		obstacleInput.dt = dt;
		obstacleInput.walkSpeed = s_cfg.animSpeedBase;
		obstacleInput.blockedSeconds = s_cfg.mountBlockedSeconds;
		obstacleInput.cooldownSeconds = s_cfg.mountBlockedCooldown;
		obstacleInput.enabled = s_cfg.mountBlockedResponse;
		obstacleInput.forward = command.forward > 0.05f;
		obstacleInput.reverse = command.reverse > 0.05f;
		obstacleInput.supported = onGround;
		obstacleInput.swimming = s_livingMountSwimming;
		obstacleInput.action = actionLocked;
		obstacleInput.excluded = s_mountPhase || patActive || falling
			|| s_cur->mountTemperament.seconds > 0 || s_cur->livingMountFallCooldown > 0;
		auto obstruction = HorseObstacleRuntime::Update(obstacleInput, HorseImpactAudio::Observe);
		if (obstruction.notify) {
			Log("horse obstacle: %08X blocked after measured travel, feedback only", mount->refID);
			HorseVoice::Play(mount->refID, "Data\\Sound\\fx\\drivables\\hap_horse\\reactions\\alarm_snort.wav",
				.35f, HorseVoice::Recovery, .7f);
			if (!currentMount() || GetCharCtrl(mount) != (UInt8*)controller) return;
		}
		MountMotion::Plan plan = MountMotion::Prepare(s_cur->mountMotion, s_cur->planarMotion.speed, s_heading,
			s_cfg, actionLocked && !actionCoasts, {s_vehRefID, false, 0});
		auto& state = plan.motion;
		auto& params = plan.params;
		if (footworkOwned) {
			state.heading = footwork.heading;
			state.yawRate = 0;
			state.steerSide = 0;
		}
		auto rider = RiderFitness::Evaluate(pc, mount, s_cfg);
		params.topSpeed *= rider.topSpeed;
		params.acceleration *= rider.accel;
		params.turnRateDegrees *= rider.steer;
		if (!currentMount() || GetCharCtrl(mount) != (UInt8*)controller) return;
		LivingMount::Input presentationCommand = command;
		if (obstruction.presentationStopped) {
			presentationCommand.forward = 0;
			presentationCommand.sprint = false;
			presentationCommand.brake = 1;
		}
		float sweepYaw = MountSolo::Update(s_cur->mountSolo, mount, pc, s_cfg,
			MountMotion::Read(s_cur->mountMotion, s_cur->planarMotion.speed, s_heading), presentationCommand,
			{s_mountPhase, s_curAnimGroup, s_cur->mountMotion.locomotionGroup, actionLocked || footworkOwned, patActive,
				onGround, inAir, s_livingMountJumping, s_livingMountSwimming, rearReady, viewSteer, s_cur->mountTemperament.seconds, intentYaw},
			dt);
		if (!currentMount() || GetCharCtrl(mount) != (UInt8*)controller) return;
		if (obstruction.presentationStopped && s_cfg.animSpeedBase > 0
			&& s_cur->planarMotion.speed > s_cfg.animSpeedBase) {
			//shed gallop/trot momentum down to walk against an obstruction without dropping below HorseObstacle's effort floor
			s_cur->planarMotion.speed = LivingMount::Approach(s_cur->planarMotion.speed,
				s_cfg.animSpeedBase, s_cfg.mountAccel * 4.0f * dt);
			state.speed = s_cur->planarMotion.speed;
		}
		if (s_cur->mountSolo.livingMountSoloSweepReleased) state.yawRate = 0;
		if ((actionLocked && !actionCoasts) || rearReady || IsMountStandClip(s_livingMountSolo)
			|| s_mountPhase == 6)
			command = LivingMount::Input();
		if (actionCoasts) command = {0, 0, 0, steer, false, true};
		//the bolt: full gallop toward the away heading, the reins get a third of a say
		MountTemperament::ApplyBolt(s_cur->mountTemperament, command, s_heading, steer,
			!(actionLocked && !actionCoasts) && !rearReady && s_mountPhase != 6, dt);
		if (onGround && !inAir && !falling && !s_livingMountJumping && !s_livingMountSwimming
			&& !actionLocked && s_cur->mountTemperament.seconds <= 0)
			HorseBoarding::Drive(mountID, HorseMount::ShoulderStep(), command, s_mountPhase == 6);
		if (s_livingMountSwimming)
			command.sprint = s_cfg.mountSwimSprint && s_actions.boost && command.forward > 0.05f;
		if (stopPlant && stop.stopped > 0 && HorseMount::PivotActive()) command.steer = s_actions.steer;
		command.sweepYaw = sweepYaw;
		//a first stride is a walk, the throttle is held to the walk share of the trot
		//cap so the body never outruns the legs under the clip
		MountMotion::CapWalkStart(command, s_livingMountSolo == HorseMount::kSoloWalkStart,
			s_livingMountSoloTimer, s_cfg);
		GatherMountTurn(command, s_cur->mountSolo, s_cfg.animSpeedBase);
		bool nearGround = HorseMount::UpdateGroundContact(onGround, inAir,
			falling || s_livingMountJumping || s_hopperLaunchMS > 0
				|| (inAir && !HorseFall::TerrainMotion(fallSample)),
			dt);
		if (!currentMount() || GetCharCtrl(mount) != (UInt8*)controller) return;
		bool terrainMotion = nearGround && !actionLocked && !s_mountPhase
			&& s_cur->livingMountFallCooldown <= 0 && HorseFall::TerrainMotion(fallSample);
		HorseFall::Control(state, command, fallSample, s_cur->livingMountFallAirborne,
			s_cur->livingMountFallCooldown, s_cfg.animSpeedBase, params.topSpeed, terrainMotion);
		s_cur->livingMountFallAirborne = HorseFall::Air(fallSample);
		Racing::MountFenceControls(s_vehRefID, {mount->position.x, mount->position.y, mount->position.z},
			onGround && !s_mountPhase, inAir && !s_mountPhase, s_cfg.mountRunAnimSpeed, dt, state, command);
		UpdateHorseStamina(command, onGround, s_livingMountSwimming,
			actionLocked || rearReady || IsMountStandClip(s_livingMountSolo),
			s_cur->mountTemperament.seconds > 0, dt, true, rider.staminaDrain);
		if (!currentMount() || GetCharCtrl(mount) != (UInt8*)controller) return;
		LivingMount::Output motion = MountMotion::Advance(s_cur->mountMotion, plan, command,
			{s_cur->planarMotion.speed, s_heading, s_moveWX, s_moveWY}, mount, s_cfg, s_livingMountSwimming, dt, footworkStepping);
		if (!currentMount()) return;
		if (footworkStepping) {
			HorseFootwork::Velocity(footwork, s_moveWX, s_moveWY);
		}
		if (obstruction.presentationStopped && !footworkOwned) {
			motion.animationGroup = LivingMount::kIdleGroup;
			motion.animationFrequency = 1;
		}
		bool jumpInput = MountAbility::Jump(s_cfg) && !s_mountPhase && !patActive && !s_livingMountSwimming
			&& !rearReady && !HorseMount::RearActionActive();
		bool jumpGrounded = onGround || (nearGround && s_livingMountAirSeconds <= 0.12f);
		MountJump::Frame jumpFrame = MountJump::Player(s_cur->mountJump,
			{s_hopperLaunchMS, s_jumpGrace},
			{jumpInput, RideControls::Held(RideControls::Action::Jump), actionLocked, jumpGrounded, inAir,
				s_cur->mountMotion.cantering || s_cur->mountMotion.galloping || s_cur->mountMotion.sprinting,
				s_cfg.jumpVelocity, s_cur->livingMountFallCooldown, s_cfg.mountSurfaceJumpSounds},
			dt);
		auto jumpOutput = jumpFrame.output;
		bool pairedTakeoff = jumpFrame.pairedTakeoff, pairedJump = jumpFrame.pairedJump;
		if (jumpOutput.request || pairedTakeoff) nearGround = false;

		bool presentationAir = inAir && !nearGround;
		bool presentationGround = onGround || nearGround;
		bool landed = presentationGround && s_livingMountSoundAirborne;
		if (LivingMount::MeaningfulAir(presentationAir, falling,
				jumpOutput.present, pairedJump))
			s_livingMountSoundAirborne = true;
		else if (landed) {
			s_livingMountSoundAirborne = false;
			if (!s_cfg.mountSurfaceJumpSounds)
				PlayVehicleSound(
					"Data\\Sound\\fx\\drivables\\hap_horse\\jump\\landing.wav");
		}
		//only a presented fall gets the slow touchdown clip; ordinary jumps keep theirs.
		if (inAir) s_livingMountAirSeconds += dt;
		else {
			if (landed && s_cfg.mountFallClips && wasFalling
				&& !pairedJump && std::fabs(s_cur->planarMotion.speed) < walkTop) {
				s_livingMountLandTimer = 0.833333f;
				Log("mount: landing after %.2fs in the air", s_livingMountAirSeconds);
			}
			s_livingMountAirSeconds = 0;
		}
		if (s_livingMountLandTimer > 0) s_livingMountLandTimer -= dt;
		bool fallLoop = s_cfg.mountFallClips && LivingMount::WantsFallLoop(presentationAir, falling, pairedJump);
		//the land clip owns the touchdown edge, a takeoff never restarts on the ground
		bool landClip = s_cfg.mountFallClips && presentationGround && !pairedJump
			&& s_livingMountLandTimer > 0;
		bool takeoff = jumpOutput.present && !pairedJump
			&& !(s_livingMountSawAirborne && presentationGround);
		UInt32 presentedGroup = fallLoop ? LivingMount::kJumpLoopGroup
			: landClip                   ? LivingMount::kJumpLandGroup
			: takeoff                    ? LivingMount::kJumpStartGroup
										 : motion.animationGroup;
		MountAnimation::Frame animation = MountAnimation::Player(s_cur->mountAnimation,
			mount, s_curAnimGroup, {presentedGroup, motion.animationFrequency},
			{s_livingMountSolo, s_livingMountSoloHold, actionLocked, s_livingMountSwimming,
				s_cur->planarMotion.speed, s_livingMountLastOverlay, s_livingMountSinceOverlay},
			s_cfg.animSpeedBase, dt);
		if (!currentMount() || GetCharCtrl(mount) != (UInt8*)controller) return;
		presentedGroup = animation.group;
		float presentedFrequency = animation.frequency;
		float swimWaterZ = 0;
		float swimDepth = (mount->inWater || s_cur->mountSwimming.loopOn) && VehicleWaterRuntime::WaterHeight(mount, swimWaterZ)
			? swimWaterZ - mount->position.z
			: 0;
		MountSwimming::Update(s_cur->mountSwimming, mount, s_livingMountSolo,
			s_livingMountSoundAirborne, s_curAnimGroup, s_cur->planarMotion.speed, steer, dt,
			s_cfg.mountSwimSpeed, s_cfg.mountSurfaceJumpSounds, CurrentSoundSource(), s_cur->audio.sndSwim,
			s_cfgGlobal.horseSwimLoopGain, swimDepth);
		if (!currentMount() || GetCharCtrl(mount) != (UInt8*)controller) return;
		//the rider follows the gait the horse actually reached so a deferred switch
		//keeps the pair together
		HorseMount::Signals horseSignals = {
			s_curAnimGroup == 0xFF ? presentedGroup : s_curAnimGroup, presentedFrequency,
			rearChord,
			!s_mountPhase && !jumpOutput.present
				&& presentedGroup == LivingMount::kIdleGroup
				&& std::fabs(s_cur->planarMotion.speed) <= 0.5f
				&& controller != nullptr && onGround,
			onGround, inAir, controller != nullptr, pairedTakeoff,
			s_mountPhase ? 0 : motion.pivot,
			rearChord ? (RideControls::Held(RideControls::Action::MoveRight) ? 1.0f : 0.0f)
					- (RideControls::Held(RideControls::Action::MoveLeft) ? 1.0f : 0.0f)
					  : 0,
			s_livingMountSolo != 0xFF, s_cur->mountMotion.yawRate, motion.turnCapacity};
		//the last hoof plant can finish over a held horse slot after the rider settles
		if (IsMountWalkEndClip(s_livingMountSolo) && std::fabs(s_cur->planarMotion.speed) <= 0.5f) {
			horseSignals.animationGroup = LivingMount::kIdleGroup;
			horseSignals.animationFrequency = 1.0f;
		}
		horseSignals.locomotionRequested = s_actions.throttle > 0.05f || (!stopPlant && s_actions.reverse > 0.05f);
		horseSignals.turnDeadZone = motion.turnDeadZone;
		horseSignals.footwork = footworkStepping;
		horseSignals.footworkSide = footwork.side;
		horseSignals.terrainSupported = terrainMotion && !jumpOutput.present && !pairedJump;
		horseSignals.manualRear = rearChord && !panicRear;
		horseSignals.jumpHeld = RideControls::Held(RideControls::Action::Jump);
		horseSignals.rearJumpSafe = !s_mountPhase && !patActive && !falling
			&& !s_livingMountSwimming && onGround && !inAir
			&& s_cur->livingMountFallCooldown <= 0 && s_cur->mountTemperament.seconds <= 0;
		horseSignals.swimClip = s_livingMountSwimming ? s_cur->mountSwimming.livingMountSwimClip : 0xFF;
		horseSignals.swimFrequency = horseSignals.swimClip == HorseMount::kSoloSwimForward
			? MountSwimPolicy::Frequency(s_cur->planarMotion.speed, s_cfg.mountSwimSpeed)
			: 1.0f;
		HorseMount::Update(pc, mount, horseSignals, dt);
		if (!currentMount() || GetCharCtrl(mount) != (UInt8*)controller) return;
		if (footworkStepping && !HorseMotion::FootworkReady(0)) s_moveWX = s_moveWY = 0;
		Trailer::UpdateDriving(mount, dt);
		bool hoofBlocked = jumpOutput.present || HorseMount::ActionActive() || !MountAbility::HorseBody(s_cfg);
		unsigned hoofContacts = LivingMount::StepFastHooves(s_cur->livingMountFastHooves,
			s_curAnimGroup, presentedFrequency, onGround && !hoofBlocked, dt, HorseAnimClock::SourcePhaseOffset(mount));
		HorseHoofTrace::Playback hoofPlayback;
		if (hoofContacts) PlayHorseHoofSound(mount, hoofPlayback);
		HorseHoofTrace::Frame(0, mount->refID, s_curAnimGroup, presentedFrequency,
			onGround, hoofBlocked, hoofContacts, hoofPlayback, dt);
		if (!currentMount() || GetCharCtrl(mount) != (UInt8*)controller) return;
		MountJump::PlayerLaunch({s_hopperLaunchMS, s_jumpGrace}, pairedTakeoff,
			s_cfg.jumpVelocity * HorseMount::JumpVelocityScale(),
			s_cfg.mountSurfaceJumpSounds);
		if (!currentMount() || GetCharCtrl(mount) != (UInt8*)controller) return;
		if (s_hopperLaunchMS > 0) {
			BeginHopperLaunch(mount, controller);
			if (!currentMount() || GetCharCtrl(mount) != (UInt8*)controller) return;
		}
		HorseHoofContact::Surface surface;
		bool haveSurface = HorseHoofContact::ReadSurface(0, surface);
		auto cue = HorseImpactAudio::Update(dt, {mount->position.x, mount->position.y, mount->position.z},
			reinterpret_cast<uintptr_t>(mount->parentCell), haveSurface ? &surface : nullptr);
		if (cue.path) {
			PlayAttachedVehicleSound(cue.path, 1.0f);
			if (!currentMount() || GetCharCtrl(mount) != (UInt8*)controller) return;
		}
		if (HorseMount::ActionActive() && !HorseMount::ActionCoasts()) {
			s_cur->planarMotion.speed = 0;
			s_moveWX = 0;
			s_moveWY = 0;
		}
		s_fAlpha = s_heading;
		bool firstPerson = !pc->IsThirdPerson();
		bool viewAims = viewSteer && s_actions.reverse <= 0.05f
			&& LivingMount::ViewAims(s_actions.throttle, s_actions.steer);
		bool steppingOff = s_mountPhase == 6 || s_mountPhase == 2;
		if (!steppingOff)
			DrivingCameraMotion::FollowMount(pc, s_cfg, s_heading, dt, freeLook, lookKey, viewSteer, viewAims);
		TraceCameraHandoff("mount-seat");
		float seatHeight = MountSeat::Place(s_cur->mountSeat, mount, pc, s_cfg, s_heading, firstPerson, dt);
		MountedPlayerController::Hold(pc);
		if (const char* message = CamTrim::UpdateInput(dt, s_mountPhase == 0))
			CornerMessage(message);
		DrivingCameraMotion::MountBoom(s_cfg, dt, seatHeight, firstPerson, inAir, steppingOff);
		if (!HorseMount::PatActive()) UpdateDriveByFire(pc, dt, lookKey);
		else if (MountedMelee::Active()) MountedMelee::Reset(HorseMount::SwingAdapter());
		if (!currentMount() || GetCharCtrl(mount) != (UInt8*)controller) return;
		SetCrosshairVisible(s_dbCrosshair);
		s_cur->planarMotion.prevSpeedCmd = s_cur->planarMotion.speed;
		s_prevPos = mount->position;
		static float logTimer = 0;
		logTimer -= dt;
		if (logTimer <= 0) {
			logTimer = 1.0f;
			UInt32 activeGroup = 0xFFFF;
			BSAnimGroupSequence* movementSequence = nullptr;
			if (AnimData* animData = (AnimData*)GetVehicleAnimData(mount)) {
				activeGroup = animData->animGroupIDs[AnimData::kSequence_Movement] & 0xFF;
				movementSequence = animData->animSequence[AnimData::kSequence_Movement];
			}
			Log("mount: speed %.1f heading %.2f gait %u active %u seq %p/%u/%s freq %.2f move %.1f/%.1f pov %s mover %u/%08X/%08X reins %.2f/%.2f/%.2f sprint %u yaw %.1f clock-fixes %u",
				s_cur->planarMotion.speed, s_heading, motion.animationGroup, activeGroup,
				movementSequence, movementSequence ? movementSequence->state : 0xFFFFFFFFu,
				movementSequence && movementSequence->sequenceName
					? movementSequence->sequenceName
					: "none",
				presentedFrequency,
				s_moveWX, s_moveWY, firstPerson ? "1st" : "3rd",
				mount->actorMover ? mount->actorMover->forcedMoveMode : 0,
				mount->actorMover ? mount->actorMover->forcedMovementFlags : 0,
				mount->actorMover ? mount->actorMover->movementFlags2 : 0,
				command.forward, command.reverse, command.brake, command.sprint ? 1u : 0u,
				state.yawRate, HorseAnimClock::LoopCorrections());
		}
		if (!s_mountPhase && controller && !HorseMount::ActionActive())
			UpdateRunOver(mount, dt, kRunOver_Mount);
		//the redirect swaps the rider for the horse in every hostile group and drops
		//him from it, a low seat makes the rider the honest target so it stays off
		if (!s_cfg.mountLowSeat) UpdateCombatProxy(mount, dt);
	}

	static void AiBrainFrame(TESObjectREFR* veh, float dt);

	namespace CompanionCatchupAccess {
		bool FollowingTarget(CompanionMounts::FollowTarget& target)
		{
			return !s_cur->navigation.chaseTargetID
				&& !s_cur->aiDismountStage && s_playerSession.driving
				&& s_playerSession.cfg.livingMount && !s_playerSession.transition.phase
				&& s_cur->navigation.leaderID == s_playerSession.vehRefID
				&& CompanionMounts::GetFollowTarget(s_cur->navigation.groupSide, s_cur->navigation.groupBack, target);
		}
		Progress ReadProgress() { return {s_trueHorizMS, s_cur->navigation.formation.recoveries}; }
		Destination ReadDestination() { return {s_playerSession.vehRefID, s_playerSession.heading, s_cur->navigation.groupSlot}; }
		Ride ReadRide() { return {s_driving, s_vehRefID}; }
		Actor* OwnedRider() { return s_aiNpc.OwnedActor(); }
		TESObjectREFR* CurrentHorse() { return ResolveVehicleRef(); }
		void Hold(Actor* mount)
		{
			s_cur->planarMotion.speed = s_moveWX = s_moveWY = 0;
			s_trueHorizMS = s_trueVzMS = s_trueWX = s_trueWY = 0;
			s_fLastX = mount->position.x;
			s_fLastY = mount->position.y;
			s_fLastZ = mount->position.z;
			s_prevPos = mount->position;
			s_cur->planarMotion.prevSpeedCmd = 0;
			s_actions = DriveActions();
			s_cur->navigation.formation = FormationFollow::State();
			s_hopperLaunchMS = s_jumpGrace = 0;
			s_livingMountJumping = s_livingMountSawAirborne = false;
			s_livingMountJumpTime = s_cur->mountJump.livingMountJumpBuffered = 0;
		}
		void PrepareMove(float heading)
		{
			s_heading = heading;
			s_curAnimGroup = 0xFF;
			MountMotion::Stop(s_cur->mountMotion);
			s_livingMountCarryPending = false;
			s_cur->livingMountFastHooves = LivingMount::FastHoofState();
			HorseHoofTrace::Reset(s_vehRefID);
		}
	}

	constexpr UInt8 kAiDismountComplete = 3;
	static_assert(kAiDismountComplete == RideStop::kDone);

	static bool AiRideCanStepOff(VehicleSessionState* bank, bool pullingUp)
	{
		if (!IsAiBank(bank)) return false;
		UInt32 index = (UInt32)(bank - s_aiSessions);
		TESForm* form = bank->vehRefID ? LookupForm(bank->vehRefID) : nullptr;
		TESObjectREFR* ride = form && (form->IsActor() || form->typeID == kFormType_TESObjectREFR) ? (TESObjectREFR*)form : nullptr;
		Actor* mount = ride && ride->IsActor() ? (Actor*)ride : nullptr;
		bool living = bank->cfg.livingMount != 0;
		bool riderAlive = bank->aiNpc.Resolve() != nullptr;
		return AiRideEnd::CanStepOff({living, living ? HorseMount::AiActive(index) : riderAlive,
			HorseMount::AiMountClipActive(index), riderAlive,
			living ? mount && !mount->GetDead() : AiVehicleAlive(ride), mount && ActorInWater(mount), pullingUp});
	}

	//the player takes the ride an ai session gave up, a robbed rider is shoved off first
	static void HandRideToPlayer(UInt32 vehicleID, UInt32 robbedRiderID)
	{
		TESForm* form = LookupForm(vehicleID);
		TESObjectREFR* ride = form && (form->typeID == kFormType_TESObjectREFR || form->IsActor())
			? (TESObjectREFR*)form
			: nullptr;
		if (robbedRiderID) RobRider(robbedRiderID, ride);
		form = LookupForm(vehicleID);
		ride = form && (form->typeID == kFormType_TESObjectREFR || form->IsActor())
			? (TESObjectREFR*)form
			: nullptr;
		if (AiVehicleAlive(ride)) {
			BankScope player(&s_playerSession);
			BeginMount(ride);
		}
	}

	//ends the current ai ride, a handover pending on it stops the ride and mounts the player
	static void StopAiRide(bool careen = false)
	{
		UInt32 handover = s_aiHandoverMountID;
		UInt32 robbed = s_cur->aiHandoverRob ? s_aiNpc.RefID() : 0;
		bool fires = handover && AiRideEnd::HandoverFires(AiRideEnd::ReadClaimant(handover));
		if (handover && !fires) Log("rob: handover of %08X lapsed, the player is not there to take it", handover);
		s_aiEndReason = nullptr;
		StopDriving(false, false, false, careen && !fires);
		if (fires) HandRideToPlayer(handover, robbed);
	}

	//a handover the player asked for becomes the ride's end reason, a race keeps its rides
	static bool ClaimAiHandover()
	{
		if (!s_aiHandoverMountID) return false;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!Racing::MayUse(s_aiHandoverMountID, player ? player->refID : 0)) {
			s_aiHandoverMountID = 0;
			s_cur->aiHandoverRob = false;
			return false;
		}
		//until the step off clip starts the rider's side follows the player round the horse
		if (s_cfg.livingMount && s_cur->aiDismountStage < 2)
			if (TESObjectREFR* mount = ResolveVehicleRef())
				s_cur->aiMountRight = AiRideEnd::HandoverStepOffRight(mount, s_cfg, s_cur->aiMountRight);
		bool rob = s_cur->aiHandoverRob;
		UInt8 reason = rob ? kEnd_Robbed : kEnd_Handover;
		if ((s_aiEndReason && s_cur->rideEndReason == reason)
			|| !AiRideEnd::ClaimsEnd(true, s_cur->rideEndReason == kEnd_DriverLost)) return true;
		s_cur->rideEndReason = reason;
		s_aiEndReason = rob ? "robbed" : "handover";
		Log("ai: ride ended for player mount %s", s_aiEndReason);
		return true;
	}

	static bool ConsumeAiEndReason(bool canStepOff)
	{
		bool arrived = s_aiEndReason == AiRideEnd::kArrivedReason;
		const bool carriesPlayer = PlayerSeat::Vehicle() == s_vehRefID;
		auto action = AiRideEnd::Decide({s_aiEndReason != nullptr,
			s_cur->rideEndReason == kEnd_DriverLost, s_cur->navigation.holdAtDestination,
			s_cur->intent.enabled, arrived, s_cur->aiDismountStage != 0, canStepOff, carriesPlayer});
		if (action == AiRideEnd::kHold) {
			//the package's rider waits where it arrived, the brain decides what is next, the player's driver its script
			s_aiEndReason = nullptr;
			s_cur->navigation.mode = kNav_Hold;
			s_cur->navigation.wander = WanderSteer::State();
			s_cur->navigation.wander.rng = s_vehRefID * 2654435761u + 1;
			Log("ai: %08X holds at its destination%s", s_vehRefID, carriesPlayer ? ", the player is aboard" : "");
			if (carriesPlayer) QueueVehicleEvent(s_vehRefID, s_aiNpc.RefID(), kVev_Arrive);
			return false;
		}
		if (action == AiRideEnd::kContinue) return false;
		s_cur->rideEndReason = AiRideEnd::ResolveReason(s_cur->rideEndReason, arrived);
		if (action == AiRideEnd::kStepOff && RideStopRuntime::Begin(RideStop::Reason::Calm)) {
			if (arrived) RideStopRuntime::Arrived();
			Log("ai: %08X rider steps off (%s)", s_vehRefID, s_aiEndReason);
			return false;
		}
		Log("ai: ride ended (%s)", s_aiEndReason);
		if (s_cur->rideSource == kRide_Hotkey)
			PlayerMessage(arrived ? "The ride arrives." : "The ride is abandoned.");
		StopAiRide(AiRideEnd::Careens(s_cur->rideEndReason));
		return true;
	}

	//a vehicle's ride ends as a stopped ride once its pull up and its rider's exit are over
	static bool EndAiVehicleStop(float dt)
	{
		RideStopRuntime::Frame((UInt32)(s_cur - s_aiSessions), dt);
		if (s_cur->aiDismountStage != kAiDismountComplete) return false;
		if (s_cur->aiStop.parks)
			if (Actor* npc = s_aiNpc.Resolve()) RiderBrain::NoteParked(npc->refID, s_vehRefID);
		Log("ai: %08X rider out after %.2f s (%s)", s_vehRefID, s_cur->aiStop.seconds,
			s_aiEndReason ? s_aiEndReason : s_cur->aiStop.parks ? "parked for its package"
																: "stopped");
		s_cur->rideEndReason = kEnd_Stopped;
		StopAiRide();
		return true;
	}

	static void UpdateAiLivingMount(Actor* mount, float dt)
	{
		MountSeat::SyncHome(s_cur->mountSeat, mount);
		UInt32 index = IsAiBank(s_cur) ? (UInt32)(s_cur - s_aiSessions) : kMaxAiSessions;
		Actor* npc = s_cur->rideSource == kRide_Companion ? s_aiNpc.OwnedActor() : s_aiNpc.Resolve();
		if (s_cur->rideSource == kRide_Companion && index < kMaxAiSessions) {
			auto mountContinuation = RideContinuation::Capture(mount);
			auto riderContinuation = RideContinuation::Capture(npc);
			bool ready = HorseMount::AiReady(index, npc, mount);
			if (!RideContinuation::Current(mountContinuation)
				|| !RideContinuation::Current(riderContinuation)) return;
			if (CompanionMountCatchup::Update(s_cur->companionCatchup, s_cfg,
					index, npc, mount, ready, dt)) return;
		}
		const bool native = s_cur->rideSource == kRide_Traveller && s_cur->navigation.leaderID;
		if (!native) AiRideEnd::HoldMountRestrained(mount);
		ClearMountHeadTrack(mount);
		if (ActorInWater(mount)) s_aiEndReason = "submerged";
		if (std::isfinite(dt) && dt > 0) {
			float vx = mount->position.x - s_fLastX;
			float vy = mount->position.y - s_fLastY;
			float vz = mount->position.z - s_fLastZ;
			s_trueHorizMS = sqrtf(vx * vx + vy * vy) / 70.0f / dt;
			s_trueVzMS = vz / 70.0f / dt;
			s_trueWX = vx / 70.0f / dt;
			s_trueWY = vy / 70.0f / dt;
		}
		s_fLastX = mount->position.x;
		s_fLastY = mount->position.y;
		s_fLastZ = mount->position.z;
		if (native) {
			s_heading = mount->rotation.z;
			s_cur->planarMotion.speed = s_trueHorizMS * 70.0f;
			s_actions = {};
		} else {
			auto navigationRide = RideContinuation::Capture(mount);
			auto navigationRider = RideContinuation::Capture(npc);
			AiBrainFrame(mount, dt);
			if (!RideContinuation::Current(navigationRide) || !RideContinuation::Current(navigationRider)) return;
			auto actions = AiDriveActions(mount, dt);
			if (!RideContinuation::Current(navigationRide) || !RideContinuation::Current(navigationRider)) return;
			s_actions = actions;
		}
		ClaimAiHandover();
		if (ConsumeAiEndReason(AiRideCanStepOff(s_cur, s_cur->aiDismountStage != 0))) return;
		auto seatHoldMount = RideContinuation::Capture(mount);
		auto seatHoldRider = RideContinuation::Capture(npc);
		if (index < kMaxAiSessions) AiHorseSeatHold(index, mount, dt);
		if (!RideContinuation::Current(seatHoldMount)
			|| !RideContinuation::Current(seatHoldRider)) return;
		if (s_cur->aiDismountStage == kAiDismountComplete) {
			Log("ai: mount %08X dismount complete (%s)", mount->refID, s_aiEndReason);
			StopAiRide();
			return;
		}
		//a race rider works the sprint rein himself, a companion gallops with the player
		if (s_cur->rideSource == kRide_Companion)
			s_actions.boost = !s_cur->aiDismountStage && s_playerSession.driving
				&& s_playerSession.cfg.livingMount
				&& (s_playerSession.mountMotion.galloping
					|| s_playerSession.mountMotion.sprinting);
		else if (s_cur->rideSource != kRide_Race)
			s_actions.boost = false;
		bhkCharacterController* controller =
			(bhkCharacterController*)GetCharCtrl(mount);
		bool onGround = controller
			&& controller->chrContext.hkState == hkpCharacterState::kState_OnGround;
		bool inAir = controller
			&& (controller->chrContext.hkState == hkpCharacterState::kState_Jumping
				|| controller->chrContext.hkState == hkpCharacterState::kState_InAir);
		bool actionLocked = index < kMaxAiSessions && HorseMount::AiActionActive(index);
		bool actionCoasts = actionLocked && HorseMount::AiActionCoasts(index);
		LivingMount::Output motion = {};
		MountJump::Frame jumpFrame = {};
		UInt32 presentedGroup = LivingMount::kIdleGroup;
		float presentedFrequency = 1;
		bool aiPanicRear = false;
		if (native) {
			NativeTravellerFollow::Frame frame;
			auto continuation = RideContinuation::Capture(mount);
			auto riderContinuation = RideContinuation::Capture(npc);
			const char* failure = NativeTravellerFollow::Update(index, mount,
				s_cur->navigation.leaderID, s_cur->aiDismountStage || actionLocked || HorseMount::AiMountClipActive(index), dt, frame);
			if (!RideContinuation::Current(continuation)
				|| !RideContinuation::Current(riderContinuation)
				|| GetCharCtrl(mount) != (UInt8*)controller) return;
			if (failure) {
				s_aiEndReason = failure;
				StopAiRide();
				return;
			}
			s_curAnimGroup = (UInt8)frame.group;
			s_cur->livingMountLifeStateLent = false;
			presentedGroup = motion.animationGroup = frame.group;
			presentedFrequency = motion.animationFrequency = frame.frequency;
			s_cur->mountMotion.yawRate = frame.yawRate;
			s_cur->mountMotion.running = frame.group == LivingMount::kFastForwardGroup;
		} else {
			UInt32 experienceHorse = s_cur->rideSource == kRide_Companion
					&& s_playerSession.vehRefID
				? s_playerSession.vehRefID
				: s_vehRefID;
			MountMotion::Plan plan = MountMotion::Prepare(s_cur->mountMotion, s_cur->planarMotion.speed, s_heading,
				s_cfg, actionLocked && !actionCoasts, {experienceHorse, s_cur->rideSource == kRide_Companion, s_cur->navigation.cruise});
			auto& state = plan.motion;
			auto& params = plan.params;
			LivingMount::Input command = AiMountReins::Reins({s_actions.throttle, s_actions.reverse,
				s_actions.brake > s_actions.handbrake ? s_actions.brake : s_actions.handbrake,
				s_actions.steer, s_cur->navigation.cruise, s_actions.boost,
				s_actions.pace});
			if (actionLocked && !actionCoasts) command = LivingMount::Input();
			if (actionCoasts) command = {0, 0, 0, command.steer, false, true};
			MountTemperament::PollHealth(s_cur->mountTemperament, mount, nullptr,
				{s_driving, s_cfg.livingMount != 0, s_heading, !s_cfg.mountGhoul}, dt);
			aiPanicRear = MountTemperament::TakeRear(s_cur->mountTemperament,
							  actionLocked, onGround, false, s_cur->planarMotion.speed)
				&& MountAbility::Rear(s_cfg);
			MountTemperament::ApplyBolt(s_cur->mountTemperament, command, s_heading, s_actions.steer,
				!(actionLocked && !actionCoasts) && !aiPanicRear, dt);
			if (aiPanicRear) command = LivingMount::Input();
			Racing::MountFenceControls(s_vehRefID, {mount->position.x, mount->position.y, mount->position.z},
				onGround && !s_mountPhase, inAir && !s_mountPhase, s_cfg.mountRunAnimSpeed, dt, state, command);
			UpdateHorseStamina(command, onGround, false,
				actionLocked || aiPanicRear, s_cur->mountTemperament.seconds > 0, dt, false, 1.0f);
			motion = MountMotion::Advance(s_cur->mountMotion, plan, command,
				{s_cur->planarMotion.speed, s_heading, s_moveWX, s_moveWY}, mount, s_cfg, false, dt);
			MountAnimation::Frame animation = MountAnimation::Ai(s_cur->mountAnimation,
				mount, s_curAnimGroup, {motion.animationGroup, motion.animationFrequency}, dt);
			presentedGroup = animation.group;
			presentedFrequency = animation.frequency;
			jumpFrame = MountJump::Ai(s_cur->mountJump,
				{s_hopperLaunchMS, s_jumpGrace},
				{true, s_cur->rideSource == kRide_Race && s_actions.jump, actionLocked, onGround, inAir,
					s_cur->mountMotion.cantering || s_cur->mountMotion.galloping || s_cur->mountMotion.sprinting,
					s_cfg.jumpVelocity, s_cur->livingMountFallCooldown},
				index, s_vehRefID,
				controller ? (UInt32)controller->chrContext.hkState : 99u, dt);
		}
		bool pairedTakeoff = jumpFrame.pairedTakeoff;
		bool jumpActive = s_livingMountJumping;
		float jumpElapsed = s_livingMountJumpTime;
		if (npc && index < kMaxAiSessions && HorseMount::AiActive(index)) {
			HorseMount::Signals horseSignals = {
				s_curAnimGroup == 0xFF ? presentedGroup : s_curAnimGroup, presentedFrequency,
				aiPanicRear,
				presentedGroup == LivingMount::kIdleGroup
					&& std::fabs(s_cur->planarMotion.speed) <= 0.5f
					&& controller != nullptr && onGround,
				onGround, inAir, controller != nullptr, pairedTakeoff,
				motion.pivot, 0, false, s_cur->mountMotion.yawRate, motion.turnCapacity,
				native && NativeTravellerFollow::Moving(mount->refID), motion.turnDeadZone};
			auto mountContinuation = RideContinuation::Capture(mount);
			auto riderContinuation = RideContinuation::Capture(npc);
			HorseMount::AiUpdateGroundContact(index, onGround, inAir,
				s_hopperLaunchMS > 0
					|| (controller && controller->chrContext.hkState == hkpCharacterState::kState_Jumping),
				dt);
			if (!RideContinuation::Current(mountContinuation)
				|| !RideContinuation::Current(riderContinuation)
				|| GetCharCtrl(mount) != (UInt8*)controller) return;
			HorseMount::AiUpdate(index, npc, mount, horseSignals, dt);
			if (!RideContinuation::Current(mountContinuation)
				|| !RideContinuation::Current(riderContinuation)
				|| GetCharCtrl(mount) != (UInt8*)controller) return;
		}
		bool hoofBlocked = index >= kMaxAiSessions || HorseMount::AiActionActive(index) || !MountAbility::HorseBody(s_cfg);
		unsigned hoofContacts = LivingMount::StepFastHooves(s_cur->livingMountFastHooves,
			s_curAnimGroup, presentedFrequency, onGround && !hoofBlocked, dt, HorseAnimClock::SourcePhaseOffset(mount));
		HorseHoofTrace::Playback hoofPlayback;
		if (hoofContacts) PlayHorseHoofSound(mount, hoofPlayback);
		HorseHoofTrace::Frame(index + 1, mount->refID, s_curAnimGroup, presentedFrequency,
			onGround, hoofBlocked, hoofContacts, hoofPlayback, dt);
		MountJump::AiLaunch({s_hopperLaunchMS, s_jumpGrace}, pairedTakeoff, s_cfg.jumpVelocity, index);
		if (actionLocked && !actionCoasts) {
			s_cur->planarMotion.speed = 0;
			s_moveWX = 0;
			s_moveWY = 0;
		}
		s_fAlpha = s_heading;
		s_cur->planarMotion.prevSpeedCmd = s_cur->planarMotion.speed;
		s_prevPos = mount->position;
		auto seatMountContinuation = RideContinuation::Capture(mount);
		auto seatRiderContinuation = RideContinuation::Capture(npc);
		AiNpcSeatFrame(mount, dt);
		if (!RideContinuation::Current(seatMountContinuation)
			|| !RideContinuation::Current(seatRiderContinuation)
			|| GetCharCtrl(mount) != (UInt8*)controller) return;
		Trailer::Tow(mount, dt, s_actions.brake > s_actions.handbrake ? s_actions.brake : s_actions.handbrake);
		//the rider actor floats above the saddle like a car driver, the horse itself
		//is the ground-level actor its enemies should be fighting
		if (npc && index < kMaxAiSessions && s_cfgGlobal.combatTarget && s_cfgGlobal.aiCombatTarget)
			UpdateAiCombatSurrogate(index, mount, npc, dt, false);
		s_cur->audio.bankGain = SoundPlayback::ListenerGainTo(mount->position);
		PlaceBankLoops(mount->position);
		static float s_aiMountLog[kMaxAiSessions] = {};
		if (index < kMaxAiSessions) {
			s_aiMountLog[index] -= dt;
			if (s_aiMountLog[index] <= 0) {
				s_aiMountLog[index] = 2.0f;
				Log("ai: mount %08X speed %.1f true %.1f heading %.2f gait %u active %u native %u throttle %.2f steer %.2f rider %08X saddle %d state %u support %u locked %u jump %u/%.2f stamina %.2f rest %.2f",
					mount->refID, s_cur->planarMotion.speed, s_trueHorizMS * 70.0f, s_heading,
					motion.animationGroup, s_curAnimGroup, native ? 1u : 0u, s_actions.throttle,
					s_actions.steer, npc ? npc->refID : 0,
					npc && HorseMount::AiActive(index) ? 1 : 0,
					controller ? (UInt32)controller->chrContext.hkState : 99u,
					controller ? controller->chrListener.flags : 0u, actionLocked,
					jumpActive, jumpElapsed, s_livingMountStamina.current, s_livingMountStamina.restSeconds);
			}
		}
	}

	//the driver's package steers a brain-owned ride, re-read every couple of seconds
	//the horse stands while its rider climbs on or steps off. a step off pulls the
	//horse up first, plays the clip, then hands the ride back to the package
	static void AiHorseSeatHold(UInt32 index, Actor* mount, float dt)
	{
		RideStopRuntime::Frame(index, dt);
		if (s_cur->aiDismountStage == kAiDismountComplete && !s_aiEndReason) {
			if (s_cur->rideSource != kRide_Companion)
				if (Actor* npc = s_aiNpc.Resolve()) RiderBrain::NoteParked(npc->refID, mount->refID);
			s_cur->rideEndReason = kEnd_Stopped;
			s_aiEndReason = "rider steps off for its package";
		}
		bool held = HorseMount::AiMountClipActive(index) || HorseMount::AiDismountClipActive(index);
		if (!held || s_cur->aiDismountStage == RideStop::kPullingUp || s_cur->aiDismountStage == RideStop::kClip) return;
		s_actions = DriveActions();
		s_actions.analogueSteer = true;
	}

	static void AiBrainFrame(TESObjectREFR* veh, float dt)
	{
		if (!IsAiBank(s_cur)) return;
		auto result = RideIntent::Update(s_cur->intent, s_cur->navigation, veh, s_cfg, s_cfgGlobal.chaseLeash,
			{s_aiNpc.RefID(), s_cur->aiDismountStage, (UInt32)(s_cur - s_aiSessions),
				[]() { return s_aiNpc.Resolve(); }, s_cur->rideSource == kRide_Traffic},
			dt);
		if (result.disposition == RideIntent::PullUp && RideStopRuntime::Begin(RideStop::Reason::Calm)) {
			s_cur->aiStop.parks = true;
			if (result.arrived) RideStopRuntime::Arrived();
			Log("brain: rider %08X pulls %08X up to step off", result.driverID, veh->refID);
		} else if (result.disposition != RideIntent::Unchanged) {
			//a ride that cannot pull up parks where it is
			if (result.disposition == RideIntent::PullUp) RiderBrain::NoteParked(result.driverID, veh->refID);
			s_cur->rideEndReason = kEnd_Stopped;
			s_aiEndReason = "rider steps off for its package";
		}
	}

	//a 3d loop parked at a world position, moved by the caller

	static bool RidePresentationAllowed()
	{
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		return ui && ui->currentMode == 1 && !ConfigMenu::IsOpen()
			&& s_playerSession.driving
			&& !s_playerSession.transition.phase && !s_cameraTransition.active
			&& !DrivingCameraMotion::Read().director.active && DrivingCameraMotion::Read().director.weight < 0.001f && !ConsoleIsOpen();
	}

	static bool MissileCameraAllowed()
	{
		return IsVtolAircraft(s_playerSession.cfg) && RidePresentationAllowed();
	}

	namespace MissileRideAccess {
		Token Capture(TESObjectREFR* vehicle)
		{
			return {s_cycleAPGeneration, s_cur, vehicle->refID, (UInt32)vehicle};
		}

		TESObjectREFR* Resolve(const Token& token)
		{
			if (token.generation != s_cycleAPGeneration || s_cur != token.bank
				|| !s_playerSession.driveActive || s_playerSession.vehRefID != token.vehicleID) return nullptr;
			TESForm* current = LookupForm(token.vehicleID);
			return (UInt32)current == token.identity ? (TESObjectREFR*)current : nullptr;
		}

		ShipWeapons::Shot FireAimed(TESObjectREFR* vehicle, TESForm* weapon, const float* direction,
			bool valid, UInt32 targetID, const ShipWeapons::LaunchOptions& options)
		{
			return FireAimedVehicleWeapon(vehicle, weapon, direction, valid, true, targetID, options);
		}

		void ApplyRecoil(bool bomb)
		{
			s_bounceVel -= bomb ? 2.0f : 4.0f;
			DrivingCameraMotion::WeaponImpulse();
			DrivingFov::WeaponImpulse();
		}

		void OnGuidedLaunch(UInt32 sourceID, ShipWeapons::Shot shot)
		{
			if (!s_aiDriving
				&& sourceID == s_playerSession.vehRefID && MissileCameraAllowed())
				MissileCamera::OnLaunch(sourceID, shot, s_cfgGlobal.missileCameraChance);
		}
	}

	static void StopMissileFlights()
	{
		TankFlamer::Stop();
		MissileCamera::Reset("ride end or world reset");
		s_landingGearKeyPrev = false;
		MissileFlightRuntime::Stop();
	}

	namespace HorseGateTransitAccess {
		void SyncHome(Actor* horse)
		{
			MountSeat::SyncHome(s_playerSession.mountSeat, horse);
		}

		bool RiderGrounded()
		{
			BankScope player(&s_playerSession);
			if (!s_driving || !s_driveActive || !s_cfg.livingMount || s_mountPhase
				|| s_livingMountJumping || s_livingMountSolo != 0xFF || s_livingMountAirSeconds > 0)
				return false;
			TESForm* form = LookupForm(s_vehRefID);
			Actor* horse = form && form->IsActor() ? (Actor*)form : nullptr;
			bhkCharacterController* controller = horse ? (bhkCharacterController*)GetCharCtrl(horse) : nullptr;
			return controller && controller->chrContext.hkState == hkpCharacterState::kState_OnGround;
		}

		void Strand()
		{
			BankScope player(&s_playerSession);
			if (s_driving && s_cfg.livingMount) StopDriving(false);
		}

		//the save-resume start re-seats the rider and rebinds every scene pointer to the
		//horse's reloaded 3d; the pre-ride camera and control state carry over unchanged
		bool Reseat(Actor* horse)
		{
			BankScope player(&s_playerSession);
			if (!horse || !s_driving || !s_cfg.livingMount || s_vehRefID != horse->refID) return false;
			const UInt32 horseID = horse->refID;
			const UInt8 controlFlags = s_savedControlFlags;
			const bool was3rd = s_was3rd;
			const NiVector3 rotation = s_savedPlayerRotation;
			const bool rotationValid = s_savedPlayerRotationValid;
			const UInt8 lifeState = s_livingMountSavedLifeState;
			const bool lifeStateSaved = s_livingMountLifeStateSaved;
			StopLivingMount(false, false, nullptr, VehicleCamera::kWorldReset);
			CompanionMounts::GatherBeforeBegin();
			TESForm* form = LookupForm(horseID);
			if (!form || !form->IsActor()) return false;
			StartDriving((TESObjectREFR*)form, true);
			if (!s_driving || s_vehRefID != horseID) return false;
			s_savedControlFlags = controlFlags;
			s_was3rd = was3rd;
			s_savedPlayerRotation = rotation;
			s_savedPlayerRotationValid = rotationValid;
			if (lifeStateSaved) {
				s_livingMountSavedLifeState = lifeState;
				s_livingMountLifeStateSaved = true;
			}
			Log("gate: reseated on %08X", horseID);
			return true;
		}
	}

	namespace HopperGateTransitAccess {
		UInt32 CurrentRide() { return s_playerSession.driving ? s_playerSession.vehRefID : 0; }

		Rider Capture()
		{
			BankScope player(&s_playerSession);
			return {ExternalControlFlags(), s_was3rd, s_savedPlayerRotationValid, s_savedPlayerRotation};
		}

		bool Suspend(UInt32 vehicleID)
		{
			BankScope player(&s_playerSession);
			if (!s_driving || !s_driveActive || !s_cfg.hopper || s_cfg.livingMount
				|| s_vehRefID != vehicleID || s_mountPhase) return false;
			StopDriving(false);
			return !s_driving;
		}

		bool Resume(UInt32 vehicleID, const Rider& rider)
		{
			BankScope player(&s_playerSession);
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			if (s_driving || !pc || pc->GetDead()) return false;
			TESObjectREFR* vehicle = ResolveVehicleRef(vehicleID);
			Config* profile = vehicle ? ProfileForVehicle(vehicle) : nullptr;
			if (!profile || !profile->hopper || profile->livingMount
				|| !OneBody::ReadyForDrive(vehicleID)) return false;
			const unsigned generation = HopperGateTransit::Generation();
			StartDriving(vehicle, true);
			if (generation != HopperGateTransit::Generation() || !s_driving || s_vehRefID != vehicleID) return false;
			s_savedControlFlags = rider.controlFlags;
			s_was3rd = rider.wasThirdPerson;
			s_savedPlayerRotation = rider.rotation;
			s_savedPlayerRotationValid = rider.rotationValid;
			//the held exit button must be released before another transfer or dismount
			s_prevExitKey = true;
			return true;
		}
	}

	namespace DrivingPauseAccess {
		//the pip-boy raise and lower run with the world live while the ride sim is held,
		//the hull is velocity-driven back to where the hold began so it neither coasts
		//on its last command nor sinks, and its spin is removed
		void HoldStill(bool begin, float dt)
		{
			static hkVector4 s_held;
			static hkpRigidBody* s_heldBody = nullptr;
			static bool s_captured = false;
			if (!HkActive()) {
				s_captured = false;
				s_heldBody = nullptr;
				return;
			}
			hkpRigidBody* body = (hkpRigidBody*)s_hkBody;
			const hkVector4& now = body->motion.motionState.transform.translation;
			if (begin || !s_captured || s_heldBody != body) {
				s_held = now;
				s_heldBody = body;
				s_captured = true;
			}
			if (!(dt > 0.0001f)) return;
			//havok steps in fixed 1/60 quanta, a shorter frame delta overshoots
			constexpr float kMinStep = 1.0f / 60.0f;
			constexpr float kMaxSpeed = 4.0f;
			float step = dt < kMinStep ? kMinStep : dt;
			hkVector4 velocity = s_held;
			velocity.x = (s_held.x - now.x) / step;
			velocity.y = (s_held.y - now.y) / step;
			velocity.z = (s_held.z - now.z) / step;
			velocity.w = 0;
			float speedSq = velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z;
			if (!std::isfinite(speedSq)) {
				velocity.x = velocity.y = velocity.z = 0;
			} else if (speedSq > kMaxSpeed * kMaxSpeed) {
				float scale = kMaxSpeed / std::sqrt(speedSq);
				velocity.x *= scale;
				velocity.y *= scale;
				velocity.z *= scale;
			}
			hkVector4 still = velocity;
			still.x = still.y = still.z = still.w = 0;
			body->motion.SetLinearVelocity(&velocity);
			body->motion.SetAngularVelocity(&still);
		}

		void Becalm(TESObjectREFR* vehicle)
		{
			if (vehicle) {
				s_prevPos = vehicle->position;
				s_prevVehZ = vehicle->position.z;
			}
			s_crashFrames = 0;
			s_prevTrueVel = s_crashSpeed = 0;
			s_leanPrevSpeed = s_cur->planarMotion.speed;
		}

		void TrackTravel(TESObjectREFR* vehicle)
		{
			s_prevPos = vehicle->position;
			s_prevVehZ = vehicle->position.z;
			s_crashFrames = 0;
		}

		void BeginTravel()
		{
			s_cur->recovery = RecoveryPolicy::State();
			s_cur->recoveryNearGround = s_cur->recoveryNoFloor = false;
		}

		void VehicleMissing() { StopDriving(false); }
	}

	struct DrivingFrame {
		float dt;
		PlayerCharacter* player = nullptr;
		TESObjectREFR* vehicle = nullptr;
		Actor* actor = nullptr;
	};

	static bool PrepareDrivingFrame(DrivingFrame& frame)
	{
		float dt = frame.dt;
		PlayerCharacter*& pc = frame.player;
		pc = PlayerCharacter::GetSingleton();
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		//a gate transit owns the ride from the queued teleport until the horse is re-seated
		if (!s_aiDriving && s_cfg.livingMount && HorseGateTransit::Hold(pc, dt)) return false;
		if (!s_aiDriving && s_cfg.hopper && HopperGateTransit::Active()) return false;
		if (!DrivingPause::Prepare(dt, pc, ui, {s_aiDriving, s_cfg.livingMount != 0, s_vehRefID}, s_loadAudioFade)) {
			if (!s_aiDriving) {
				TankFlamer::Stop();
				IndustrialControls::Pause();
			}
			return false;
		}
		if (s_recoveryCooldown > 0) {
			s_recoveryCooldown -= dt;
			if (s_recoveryCooldown <= 0) {
				s_recoveryCooldown = 0;
				s_recoveryCooldownNotice = false;
			}
		}
		if (!s_aiDriving && pc->GetDead() && s_cfg.livingMount) {
			Log("player died while riding living mount");
			StopLivingMount(false, false, nullptr, VehicleCamera::kDeath);
			return false;
		}
		if (!s_aiDriving && pc->GetDead()) {
			//death transition owns controls and ragdoll; unwind only state the drive owned
			Log("player died while driving");
			IndustrialControls::Stop(s_vehRefID);
			MountInput::Reset();
			MountDialogue::SetRideLoop(0);
			MountProxyPair::Unbind(pc->refID);
			s_playerCabSeat = false;
			SealedCab::UnsealTarget(pc->refID, "death");
			MountedPlayerController::Restore(pc, "death");
			VehicleRadio::EndDrive();
			CamTrim::EndDrive();
			RestoreCameraState(pc, VehicleCamera::kDeath);
			StopEngineLoop(s_cur == &s_playerSession
					? PlayerPresentation::Owner::Player
					: PlayerPresentation::Owner::Other);
			StopSeatedRider(pc, false);
			StopBicycleRider(pc);
			SetPlayerGhost(pc, false);
			EndCompanionRide(true);
			SetPlayerCulled(pc, false);
			if (TESObjectREFR* deadVeh = ResolveVehicleRef()) {
				if (deadVeh->IsActor())
					SetVehicleLifeState((Actor*)deadVeh, Actor::kLifeState_Restrained);
				if (s_cfg.bicycle || s_cfg.riderProxy)
					if (UInt8* root = GetVehicleNode(deadVeh)) SetNodeScale(root, "RiderProxy", 0);
			}
			HideDashboard();
			s_cameraTransition = CameraTransitionState();
			s_mountPhase = 0;
			s_mountTimer = 0;
			TileFloat(HudTileChild(HudRootTile(), "vehMountSCR"), "alpha", 0);
			s_driving = false;
			s_driveActive = false;
			DrivingCameraMotion::ResetDirector();
			ReleaseSlowmo();
			HkDespawnProxy(s_cur == &s_playerSession && s_cfg.hopper && s_hkLive);
			s_bailoutCoastPending = BailoutCoastPending();
			s_combatProxyCount = 0;
			s_combatProxyDropped = 0;
			s_combatProxyFirstScan = false;
			s_vehRefID = 0;
			s_cur->planarMotion.speed = 0;
			return false;
		}
		TESObjectREFR*& veh = frame.vehicle;
		veh = ResolveVehicleRef();
		Actor*& actor = frame.actor;
		actor = veh && veh->IsActor() ? (Actor*)veh : nullptr;
		bool directHull = veh && OneBody::IsHull(veh->refID);
		const bool cellAttached = veh && veh->parentCell && veh->parentCell->IsAttached();
		if (!AiVehiclePolicy::LiveSessionValid(veh != nullptr, veh && veh->parentCell, cellAttached,
				s_aiDriving, s_cfg.livingMount != 0, s_cur->rideSource == kRide_Companion, actor != nullptr)) {
			if (actor) Log("vehicle invalid, force exit: %08X cell %08X attached %u at %.0f/%.0f/%.0f home %.0f/%.0f/%.0f in %08X",
				actor->refID, actor->parentCell ? actor->parentCell->refID : 0, cellAttached ? 1u : 0u,
				actor->position.x, actor->position.y, actor->position.z,
				actor->startingPos.x, actor->startingPos.y, actor->startingPos.z,
				actor->startingWorldOrCell ? actor->startingWorldOrCell->refID : 0);
			else if (veh) Log("vehicle invalid, force exit: %08X cell %08X attached %u at %.0f/%.0f/%.0f",
				veh->refID, veh->parentCell ? veh->parentCell->refID : 0, cellAttached ? 1u : 0u,
				veh->position.x, veh->position.y, veh->position.z);
			else Log("vehicle invalid, force exit");
			StopDriving(false);
			return false;
		}
		if (s_cfg.livingMount) {
			if (!actor) {
				Log("living mount lost, ending ride");
				StopDriving(false);
				return false;
			}
			if (!s_aiDriving && ProcessHorseFall(actor, pc, dt)) return false;
			if (actor->GetDead()) {
				if (s_aiDriving) {
					Log("ai living mount died, ending ride");
					StopDriving(false);
					return false;
				}
				if (!HorseMount::DeathActive()) {
					float lethalSpeed = fabsf(s_cur->planarMotion.speed);
					float moveThreshold = s_cfg.mountCanterThreshold > 1.0f
						? s_cfg.mountCanterThreshold
						: 200.0f;
					bool moving = s_cur->mountMotion.cantering || s_cur->mountMotion.galloping
						|| s_cur->mountMotion.sprinting
						|| lethalSpeed >= moveThreshold;
					s_moveWX = s_moveWY = 0;
					s_cur->planarMotion.speed = 0;
					ResetDriveByFire();
					auto mountContinuation = RideContinuation::Capture(actor);
					auto riderContinuation = RideContinuation::Capture(pc);
					bool began = HorseMount::BeginDeath(pc, actor, moving);
					if (!RideContinuation::Current(mountContinuation)
						|| !RideContinuation::Current(riderContinuation)) return false;
					if (!began) {
						Log("living mount death pair unavailable, using native ragdoll");
						StopLivingMount(true, false, nullptr, VehicleCamera::kNormalExit);
						return false;
					}
					Log("living mount death pair started at %.0f u/s", lethalSpeed);
				}
				if (HorseMount::UpdateDeath(pc, actor, dt)) return false;
				StopLivingMount(true, false, nullptr, VehicleCamera::kNormalExit);
				return false;
			}
			//hooves are heard as a walker's steps are: none standing, ordinary at a walk or trot, loud from a canter up
			if (!s_aiDriving && !s_mountPhase && fabsf(s_cur->planarMotion.speed) > MountMotion::kHeardSpeed)
				PostRiderDetectionEvent(veh, s_cur->mountMotion.cantering || s_cur->mountMotion.galloping || s_cur->mountMotion.sprinting, dt);
			if (s_aiDriving) UpdateAiLivingMount(actor, dt);
			else UpdateLivingMount(actor, pc, dt);
			return false;
		}
		//a spent craft in the air comes down first, a spent ride lets the player out before its blast
		bool spent = directHull && OneBody::Health(veh->refID) <= 0;
		if ((actor && actor->GetDead()) || (spent && !SpentRide::Holds(veh, dt))) {
			Log("vehicle destroyed, ejecting");
			if (VehicleRemoval::Active(veh->refID)) return false;
			VehicleReference wreck(veh);
			VehicleRemoval removal(wreck.id);
			WreckPhysics::Snapshot motion = WreckPhysics::Capture(veh);
			StopDriving(!s_aiDriving); //placeAtVehicle would drag the player to the ai car
			SwapHulkWithMotion(wreck, motion);
			return false;
		}
		if (actor) SetVehicleLifeState(actor, Actor::kLifeState_Restrained);
		if (actor) PacifyVehicle(actor);
		//a solid own hull is the one thing that can trap the driven car, assert the
		//ghost every frame, it early-outs once the flag is set
		if (actor) ParkedHullGhost(s_vehRefID);
		//a driven car in the frozen set has its movement zeroed by the hold, that must
		//be impossible, self-heal and say so if it ever happens
		if (ParkedFrozenContains(s_vehRefID)) {
			ParkedFrozenRemove(s_vehRefID);
			Log("parked: driven %08X was in the frozen set, removed", s_vehRefID);
		}
		//a walker stuck unsupported mid-drive gets the same in-place re-seat, paced
		static float s_supportHealTimer = 0;
		s_supportHealTimer += dt;
		if (s_supportHealTimer >= 1.0f) {
			s_supportHealTimer = 0;
			bhkCharacterController* hcc = actor
				? (bhkCharacterController*)GetCharCtrl(actor)
				: nullptr;
			//the body owns motion under hk authority and an unsupported walker is the
			//normal reading there, so this heal only re-seats the capsule for nothing
			if (!HkActive() && !s_cfg.hoverBike
				&& hcc && hcc->surfaceInfo.supportedState != 2 && !s_airborne
				&& !s_rollover && !s_hkRollover.active && s_jumpGrace <= 0
				&& s_cur->springs.fWheelGnd[0] && s_cur->springs.fWheelGnd[2]) {
				//wheels see ground but the walker does not: pull the capsule down into
				//the support search's reach, the warp re-seats from there
				NiVector3 wp = veh->position;
				wp.z = s_cur->springs.fGndZ[0] + 4.0f;
				if (wp.z < veh->position.z - 60.0f) wp.z = veh->position.z - 60.0f;
				float wasZ = veh->position.z;
				TeleportActor(actor, wp);
				Log("sim: unsupported walker snapped to ground while driving (%.1f -> %.1f)",
					wasZ, wp.z);
			}
		}
		if (!s_aiDriving && !s_mountPhase)
			PostRiderDetectionEvent(veh, s_engineOn || fabsf(s_dynamics.forward) > 1.0f, dt);
		if (!s_aiDriving) UpdateRiderProvocations(dt);
		if (!s_aiDriving) MountCombat::TrackRide(0, veh, dt, s_cfgGlobal.combatLeadScale);
		else if (IsAiBank(s_cur)) MountCombat::TrackRide(1 + (UInt32)(s_cur - s_aiSessions), veh, dt, s_cfgGlobal.combatLeadScale);
		if (!s_aiDriving && !HasExposedRider(s_cfg)) {
			if (actor) UpdateCombatProxy(actor, dt);
			else UpdateCombatSurrogate(veh, dt, OpenCabSeatsDriver(veh) || (s_playerCabSeat && s_seatedRiderActive));
		} else if (IsAiBank(s_cur) && !HasExposedRider(s_cfg)
			&& s_cfgGlobal.combatTarget && s_cfgGlobal.aiCombatTarget)
			UpdateAiCombatSurrogate((UInt32)(s_cur - s_aiSessions), veh, s_aiNpc.Resolve(), dt,
				CabSealsDriver(veh) || OpenCabSeatsDriver(veh));
		HkFramePrep(veh, dt);
		HkStabilizeRiddenHopper(dt);
		HkAirGravity(dt);
		if (actor && ProcessPendingBailout(actor, dt)) return false;
		UpdateHkRollover(dt);

		if (!s_aiDriving) {
			bool gearKey = RideControls::Held(RideControls::Action::LandingGear);
			if (!s_mountPhase && IsVtolAircraft(s_cfg) && !IsHangGlider(s_cfg)) {
				if (gearKey && !s_landingGearKeyPrev) {
					OneBody::GearStatus gear;
					if (OneBody::ReadGearStatus(s_vehRefID, gear) && gear.available) {
						VertibirdGear::Mode mode = OneBody::CycleGearOverride(s_vehRefID);
						CornerMessage(mode == VertibirdGear::kAuto ? "Landing gear: automatic."
								: mode == VertibirdGear::kDown     ? "Landing gear: hold down."
																   : "Landing gear: up when clear.");
					} else CornerMessage("Landing gear unavailable.");
				}
			}
			s_landingGearKeyPrev = gearKey;
			bool exitKey = RideControls::Held(RideControls::Action::Exit);
			if (exitKey && !s_prevExitKey && !s_mountPhase && !Racing::Hold(veh->refID)) {
				s_prevExitKey = exitKey;
				if (s_cfg.hopper) {
					TESObjectREFR* door = GetCrosshairRef();
					bool settled = HkActive() && HopperRuntime::SettledForGate(s_cur->hopper, s_cur->controllerSupport, s_dynamics.forward, s_dynamics.left, s_fVertVel, s_airborne, s_rollover || s_hkRollover.active);
					if (HopperGateTransit::TryActivate(veh->refID, door ? door->refID : 0, settled)) return false;
				}
				if (s_cfg.boat) {
					RideTransition::BeginExit(s_cur->transition);
					return false;
				}
				BailoutSnapshot bailout = CaptureBailout(veh);
				if (bailout.outcome.kind == VehicleBailout::kSafe)
					RideTransition::BeginExit(s_cur->transition);
				else
					ApplyMovingBailout(bailout);
				return false;
			}
			s_prevExitKey = exitKey;
		} else {
			if (s_aiHandoverMountID) {
				if (ClaimAiHandover()) StopAiRide(AiRideEnd::Careens(s_cur->rideEndReason));
				return false;
			}
		}

		if (UsesHullWaterDamage(s_cfg)) {
			VehicleWater::Result water = VehicleWaterRuntime::ObserveDriven(
				veh, s_cfg, dt);
			if (water.floodStarted || water.destroy) {
				Log("water: %08X force exit with motion retained", veh->refID);
				if (water.floodStarted) {
					PlayVehicleSound("Data\\Sound\\fx\\phy\\water\\splash_h\\", 0.9f);
					if (IsMotorized(s_cfg))
						PlayAttachedVehicleSound("Data\\Sound\\fx\\obj\\obj_turretgenerator_disable.wav", 0.8f);
				}
				if (!s_aiDriving) CornerMessage(IsMotorized(s_cfg)
						? "The engine is flooded."
						: "You cannot ride while submerged.");
				StopDriving(!s_aiDriving, true, false, true);
				return false;
			}
		} else if ((actor && ActorInWater(actor))
			|| (!s_aiDriving && ActorInWater(pc))) {
			Log("vehicle in water, force exit");
			if (!s_aiDriving)
				CornerMessage(IsPedalBike(s_cfg)
						? "You cannot ride while submerged."
						: "The engine is flooded.");
			StopDriving(!s_aiDriving);
			return false;
		}
		return true;
	}

	static bool ProduceDrivingControls(DrivingFrame& frame, VehicleStepControls& controls)
	{
		float dt = frame.dt;
		PlayerCharacter*& pc = frame.player;
		TESObjectREFR*& veh = frame.vehicle;

		if (!s_aiDriving) {
			if (const char* message = VehicleRadio::UpdateInput(dt,
					RideControls::Held(RideControls::Action::RadioPower), RideControls::Held(RideControls::Action::RadioNext), s_mountPhase == 0)) {
				NotifySeatedRiderRadio();
				CornerMessage(message);
			}
			if (const char* message = CamTrim::UpdateInput(dt, s_mountPhase == 0))
				CornerMessage(message);
		}
		const auto navigationRide = RideContinuation::Capture(frame.actor);
		auto actions = (s_mountPhase == 1 || s_mountPhase == 3 || s_mountPhase == 7
						   || s_mountPhase == kCarDismountAudioPhase)
			? DriveActions()
			: s_aiDriving ? AiDriveActions(veh, dt)
						  : SampleDriveActions();
		if (!RideContinuation::Current(navigationRide)) return false;
		s_actions = actions;
		if (!s_aiDriving && s_cfg.industrialMachine) {
			const auto machineryRide = RideContinuation::Capture(pc);
			const auto machineryProfiles = VehicleProfiles::LifetimeGeneration();
			TESForm* machineryBase = veh->baseForm;
			UInt8* machineryRoot = GetVehicleNode(veh);
			auto machineryCurrent = [&]() {
				return RideContinuation::Current(machineryRide)
					&& machineryProfiles == VehicleProfiles::LifetimeGeneration()
					&& !veh->IsDeleted() && !veh->GetDisabled() && veh->baseForm == machineryBase
					&& GetVehicleNode(veh) == machineryRoot;
			};
			IndustrialControls::Input(veh, dt, s_actions, s_engineOn,
				!s_mountPhase && !ConfigMenu::IsOpen() && !s_rollover && !s_hkRollover.active, s_dynamics.forward);
			if (!machineryCurrent()) return false;
			BucketLoader::Update(TimeGlobal::Get()->secondsPassed);
			if (!machineryCurrent()) return false;
		}
		if (s_aiDriving && IsVtolAircraft(s_cfg)) AirCombat::Update(veh, s_actions, dt);
		else if (s_aiDriving) GroundGunnery::Update(veh, dt);
		if (Racing::Hold(veh->refID)) {
			bool engine = IsMotorized(s_cfg) && UsesTyreContact(s_cfg) && !s_cfg.deckPropulsion;
			float rev = engine ? Racing::GridRev(veh->refID, s_actions.throttle) : 0;
			s_actions = DriveActions();
			s_actions.brake = 1;
			s_actions.handbrake = 1;
			s_actions.throttle = rev;
			s_actions.neutral = engine;
		}
		//a passenger's order to stand: a wheeled ride pulls up, a craft in the air holds where it is
		if (s_aiDriving && (PlayerSeat::Pace(veh->refID) <= 0 || s_cur->spentFuse > 0)) {
			s_actions = DriveActions();
			s_actions.brake = 1;
			//standing to order is no stall
			s_cur->navigation.route.stuckTime = s_cur->navigation.pursuit.stuckTime = s_cur->navigation.wander.stuckTime = 0;
		}
		Racing::RiderControls(veh->refID, s_actions, RaceAttackHeld());
		if (s_cur == &s_playerSession && CycleAnim::DismountBraking()) {
			s_actions = DriveActions();
			s_actions.brake = 1;
		}
		RockBack::Update(dt);
		if (s_cfg.fixedWing && !s_aiDriving && !s_mountPhase)
			Plane::Controls(dt, s_actions,
				DrivingCameraMotion::Read().initialized ? pc->rotation.z - DrivingCameraMotion::Read().lookApplied - DrivingCameraMotion::Read().lastYaw : 0,
				DrivingCameraMotion::Read().initialized ? DrivingCameraMotion::Read().lastPitch - pc->rotation.x : 0);
		if (UsesHoverBikeThrusters(s_cfg)) {
			const auto& flight = s_cur->flight;
			bool supported = flight.supportEverSeen && flight.supportContactValid
				&& flight.supportAge <= FlightPlanner::kSupportGraceSeconds;
			bool settled = HoverBikeHop::Settled(supported, flight.supportGap,
				s_cfg.hoverHeight, flight.snap.velocity.z);
			bool enabled = !s_aiDriving && !s_mountPhase && s_engineOn
				&& !s_rollover && !s_hkRollover.active && !s_cur->passiveMotion
				&& !Racing::Hold(veh->refID);
			s_hoverAscend = HoverBikeHop::Update(s_cur->hoverHop,
				!s_aiDriving && RideControls::Held(RideControls::Action::Jump), enabled, settled, dt, s_cfg.hoverHopHangTime,
				HoverBikeHop::NearLanding(supported && s_cur->flightAuthority
						&& flight.supportAge <= 1.0f / 30.0f + HoverDynamics::Clamp(dt, 0, .05f),
					flight.supportGap, s_cfg.hoverHeight, flight.snap.velocity.z));
			s_hoverVertCmd = 0;
			s_cur->hoverClimbRequested = HoverBikeHop::Thrusting(s_cur->hoverHop);
			HoverBikeDodge::Input(s_cur->hoverDodge, RideControls::Held(RideControls::Action::MoveLeft),
				RideControls::Held(RideControls::Action::MoveRight), enabled && s_cfg.hoverRigidFlight, dt);
			if (HoverBikeDodge::Busy(s_cur->hoverDodge)) {
				s_actions.steer = 0;
				s_hoverMotion.yawRate = 0;
			}
		} else if (s_cfg.hoverBike) {
			//space (and the pad handbrake button) becomes ascend, capped thruster
			//climb that settles back on release. the mover stays on its ground
			//path, the lift rides the glide channel with the rider and camera
			//an ai pilot's altitude command stands in for the keys
			bool aiPilot = s_aiDriving && IsVtolAircraft(s_cfg) && s_cfgGlobal.aiAirCombat;
			bool ascending = aiPilot ? AiAltitude::Climbs(s_hoverVertCmd)
									 : !s_aiDriving && s_mountPhase == 0 && RideControls::Held(RideControls::Action::Jump);
			bool descending = !ascending && (aiPilot ? AiAltitude::Sinks(s_hoverVertCmd) : !s_aiDriving && s_mountPhase == 0 && RideControls::Held(RideControls::Action::Crouch));
			s_cur->hoverClimbRequested = ascending;
			s_actions.handbrake = 0;
			//the descend floor brings the flight gap down to landing height, the
			//dismount happens at the skids instead of a fall from cruise
			float floor = s_cfg.ascendHold && s_cfg.hoverHeight > 40.0f
				? 32.0f - s_cfg.hoverHeight
				: 0;
			//the rate scales with the ceiling so tall craft climb in about 8 seconds
			float ascendRate = s_cfg.ascendMax > 1600.0f ? s_cfg.ascendMax * 0.125f : 200.0f;
			//the planner servos vz straight onto this command, so the curve lives
			//here: a low craft climbs and sinks slowly, the command spools over
			//seconds and bleeds out on release instead of stepping
			float gapAbove = s_cur->flight.supportEverSeen
				? s_cur->flight.supportGap - s_cfg.hoverHeight
				: 0;
			float heightFrac = gapAbove > 0 ? gapAbove / 1400.0f : 0;
			if (heightFrac > 1.0f) heightFrac = 1.0f;
			heightFrac = heightFrac * heightFrac * (3.0f - 2.0f * heightFrac);
			float vertTarget = 0;
			if (descending) vertTarget = -(9.0f + 9.0f * heightFrac);
			else if (ascending && s_cfg.ascendHold) vertTarget = 7.0f + 9.0f * heightFrac;
			//a go-around cancels the settle before the old descent command can spool out
			if (ascending && !aiPilot && s_cur->flight.landing != FlightPlanner::kLandingNone) {
				s_cur->flight.landing = FlightPlanner::kLandingNone;
				s_cur->flight.landingRestTime = 0;
				s_cur->flight.holdValid = false;
				s_hoverVertCmd = 0;
			}
			float vertTau = vertTarget != 0 ? 1.4f : 0.7f;
			float vertK = dt > 0 && dt < 0.2f ? 1.0f - expf(-dt / vertTau) : 1.0f;
			if (!aiPilot) {
				s_hoverVertCmd += (vertTarget - s_hoverVertCmd) * vertK;
				if (vertTarget == 0 && fabsf(s_hoverVertCmd) < 0.25f) s_hoverVertCmd = 0;
			}
			//the havok broadphase border freezes any body that crosses it (border
			//callback 0xD0B5F0 sets motion type 5), so the climb stops 400 under
			//the live world's own ceiling, read from its aabb at world+0x320
			if (s_hoverVertCmd > 0 && HkActive() && s_hkBody) {
				void* bw = *(void**)(s_hkBody + 0x08);
				float topGu = bw ? *(float*)((UInt8*)bw + 0x328) * 7.0f : 0;
				static unsigned warnedRide = 0;
				static bool warned = false;
				constexpr float kCeilingMargin = 400.0f, kWarningReset = 70.0f;
				float altitude = veh->position.z;
				if (bw && altitude > topGu - kCeilingMargin) {
					s_hoverVertCmd = 0;
					if (!s_aiDriving && (!warned || warnedRide != s_playerRideGeneration)) {
						warnedRide = s_playerRideGeneration;
						warned = true;
						CornerMessage("The airframe strains at its ceiling.");
						Log("bbox: broadphase ceiling %.0f, climb capped at z %.0f",
							topGu, altitude);
					}
				} else if (bw && !s_aiDriving && altitude < topGu - kCeilingMargin - kWarningReset) warned = false;
			}
			if (ascending) {
				s_hoverAscend += ascendRate * dt;
				if (s_hoverAscend > s_cfg.ascendMax) s_hoverAscend = s_cfg.ascendMax;
			} else if (descending) {
				s_hoverAscend -= ascendRate * dt;
				if (s_hoverAscend < floor) s_hoverAscend = floor;
				//the craft dives on direct velocity authority, the target follows
				//the measured height so releasing the key holds right here
				if (s_cur->flight.supportEverSeen) {
					float measured = s_cur->flight.supportGap - s_cfg.hoverHeight;
					if (measured < s_hoverAscend) s_hoverAscend =
													  measured < floor ? floor : measured;
				}
			} else if (!s_cfg.ascendHold) {
				s_hoverAscend -= 120.0f * dt;
				if (s_hoverAscend < 0) s_hoverAscend = 0;
			}
			//dev diagnostic: prove the input lands and name
			//the pose path that must consume the lift
			s_cur->hoverAscendDiag -= dt;
			if ((ascending || descending || s_hoverAscend > 0) && s_cur->hoverAscendDiag <= 0) {
				s_cur->hoverAscendDiag = 1.0f;
				Log("ascend: veh %08X ai %u up %u down %u lift %.0f cmd %.1f z %.0f support %u gap %.0f age %.2f hk %u mount %u",
					s_vehRefID, s_aiDriving, ascending, descending,
					s_hoverAscend, s_hoverVertCmd, veh->position.z,
					s_cur->flight.supportEverSeen, s_cur->flight.supportGap,
					s_cur->flight.supportAge, HkActive(), s_mountPhase);
			}
		}
		if (s_aiDriving && ConsumeAiEndReason(AiRideCanStepOff(s_cur, s_cur->aiDismountStage != 0))) return false;
		if (s_aiDriving && s_cur->aiDismountStage && EndAiVehicleStop(dt)) return false;
		EngineDemand::ApplyDamage(s_cur->engineDemand, veh, s_cfg, dt,
			s_actions.throttle, s_cur->audio, CurrentSoundSource());
		float throttle = s_actions.throttle - s_actions.reverse;
		float serviceBrake = s_actions.brake;
		float handbrake = s_actions.handbrake;
		float steer = s_actions.steer;
		if (s_cfg.motorcycle && !s_cfg.hoverBike && s_cfg.actionWheelie && HkActive()
			&& !s_aiDriving && !s_cur->passiveMotion && !s_mountPhase
			&& !s_airborne && !s_rollover && !s_hkRollover.active && !s_cur->flightAuthority
			&& s_cur->springs.fWheelSupport[2] > .5f && !s_dbDrawn) {
			steer = DrivingDynamics::Clamp(steer + MotorcyclePitch::SteeringBias(s_cur->motorcyclePitch), -1, 1);
		}
		if (s_cfg.motorcycle && !s_cfg.hoverBike && !s_aiDriving && handbrake < 0.1f
			&& (s_cur->motorcyclePitch.stoppie || s_cur->motorcyclePitch.gestureArmed)) {
			steer *= 1 - 0.5f * MotorcyclePitch::StoppieAmount(s_cur->motorcyclePitch);
			//back remains a brake until the raised rear has settled
			if (s_actions.reverse > 0.1f) {
				throttle = 0;
				serviceBrake = (std::max)(serviceBrake, s_actions.reverse);
			}
		}
		bool pickupBoost = !s_aiDriving && HordePickups::BoostFor(s_vehRefID);
		bool boostKey = s_actions.boost || pickupBoost;
		s_handbrake = handbrake > 0.001f;
		bool kickstart = Kickstart::Owns(s_cfg, s_aiDriving);
		EngineDemand::UpdateIgnition(s_cur->engineDemand, s_cur->audio, s_cfg,
			{s_cur->drivetrain.rpm, s_dynamics.engineOmega, s_boostActive}, CurrentSoundSource(), throttle, RideControls::Held,
			Kickstart::Kicks(s_cfg, s_aiDriving, s_vehRefID));
		if (kickstart) {
			EngineDemand::Crank(s_cur->engineDemand, s_cur->audio, s_cfg, CurrentSoundSource(), dt);
			Kickstart::Update(s_vehRefID, s_cfg, s_cur->engineDemand, dt);
			if (Kickstart::Stalled(s_cfg, s_engineOn, throttle, serviceBrake, s_cur->planarMotion.speed / 70.0f, s_dynamics.clutch, dt)) {
				EngineCut("stall");
				throttle = 0;
			}
		}
		if (s_rollover) {
			if (!(UsesTyreContact(s_cfg) && s_cfg.nodeWheels && IsMotorized(s_cfg)))
				throttle = 0;
			serviceBrake = 0;
			handbrake = 0;
			steer = 0;
			s_handbrake = false;
		}
		bool boost = false;
		bool cycle = s_cfg.bicycle && !s_cfg.motorcycle;
		bool boostPermitted = (s_cfg.boostOn || pickupBoost) && s_engineOn && throttle > 0
			&& ((!cycle && !UsesHoverBikeThrusters(s_cfg)) || (serviceBrake == 0 && handbrake == 0))
			&& (IsVtolAircraft(s_cfg) ? s_cur->flightAuthority
									  : !s_airborne || (UsesHoverBikeThrusters(s_cfg) && s_cur->flightAuthority))
			&& !s_rollover && !s_hkRollover.active;
		bool cycleBudget = cycle && s_aiDriving
			&& Racing::StepCycleSprint(s_vehRefID, dt, boostPermitted, boostKey, boost);
		if (cycle && !s_aiDriving) {
			if (!boostKey) s_boostBlocked = false;
			if (boostPermitted && boostKey && !s_boostBlocked && std::isfinite(dt) && dt > 0) {
				unsigned generation = s_cycleAPGeneration;
				VehicleSessionState* bank = s_cur;
				UInt32 vehicle = s_vehRefID;
				boost = SpendCycleActionPoints(RaceCycle::kSprintDrain * DrivingDynamics::Clamp(dt, 0, .1f));
				//native av callbacks can end or replace the driving session
				if (generation != s_cycleAPGeneration || s_cur != bank || !s_driving || s_vehRefID != vehicle) return false;
				if (!boost) s_boostBlocked = true;
				pc = PlayerCharacter::GetSingleton();
				veh = ResolveVehicleRef();
				if (!pc || pc->GetDead() || !veh) return false;
			}
			s_boostCharge = DrivingDynamics::Clamp(CycleActionPoints(), 0, 100);
		} else if (pickupBoost && boostPermitted) boost = true;
		else if (!cycleBudget && boostPermitted && boostKey && s_boostCharge > 0 && !s_boostBlocked) {
			boost = true;
			s_boostCharge -= s_cfg.boostDrain * dt;
			if (s_boostCharge <= 0) {
				s_boostCharge = 0;
				s_boostBlocked = true;
			}
		} else if (!cycleBudget) {
			s_boostCharge += s_cfg.boostRecharge * dt;
			if (s_boostCharge > 100.0f) s_boostCharge = 100.0f;
			if (s_boostBlocked && s_boostCharge >= s_cfg.boostResume) s_boostBlocked = false;
		}
		s_boostActive = boost;
		controls = {throttle, serviceBrake, handbrake, steer, boost};
		return true;
	}

	struct DrivingBailoutFrame {
		BailoutSnapshot snapshot;
		bool armed = false;
		bool hopperCrash = false;
	};

	static bool s_prevSirenKey = false;
	static bool s_prevRepulsorKey = false;

	static bool AdvanceDrivingPhysics(const DrivingFrame& frame, const VehicleStepControls& controls, DrivingBailoutFrame& bailout)
	{
		float dt = frame.dt;
		PlayerCharacter* pc = frame.player;
		TESObjectREFR* veh = frame.vehicle;
		float throttle = controls.throttle;
		float serviceBrake = controls.serviceBrake;
		float handbrake = controls.handbrake;
		float steer = controls.steerInput;
		bool boost = controls.boost;

		BailoutSnapshot& impactBailout = bailout.snapshot;
		bool& impactBailoutArmed = bailout.armed;
		impactBailoutArmed = !s_aiDriving && HasExposedRider(s_cfg);
		if (impactBailoutArmed) impactBailout = CaptureBailout(veh);
		bool hopperRolloverBefore = s_cfg.hopper
			&& (s_rollover || s_hkRollover.active);
		bool& hopperCrashBailout = bailout.hopperCrash;
		hopperCrashBailout = false;
		VehicleImpact::FrameBegin(dt);
		if (!UpdateRotorcraftContact(veh, dt)) {
			VehicleImpact::FramePresent();
			return false;
		}
		if (!VehicleStep(veh, pc, dt, throttle, serviceBrake, handbrake, boost, steer)) return false;
		ObserveManualRecovery(veh, dt);
		UpdateRearLamps(veh, RearLampPolicy::Select(serviceBrake, throttle, s_dynamics.direction, s_engineOn));
		if (impactBailoutArmed && s_cfg.hopper && !hopperRolloverBefore
			&& (s_rollover || s_hkRollover.active)) {
			s_hopperLaunchMS = 0;
			HopperDynamics::Land(s_hopperBounce);
			s_impactBailoutPending = true;
			hopperCrashBailout = true;
			Log("bailout: hopper crash armed");
		}
		if (!s_aiDriving && s_cfg.riderBalanceLimitG > 0) {
			float balanceSpeed = sqrtf(s_dynamics.forward * s_dynamics.forward
				+ s_dynamics.left * s_dynamics.left);
			float balanceLateral = s_cfg.hopper
				? s_dynamics.forward * s_dynamics.yawRate
				: s_dynamics.contactAccelerationLat;
			bool balanceGrounded = !s_rollover && !s_hkRollover.active
				&& (s_cfg.hopper || (s_cur->springs.fWheelGnd[0] && s_cur->springs.fWheelGnd[2] && !s_airborne))
				&& !DeckGrindRuntime::Active();
			if (s_riderBalance.Advance(balanceLateral, steer,
					balanceSpeed, balanceGrounded, s_cfg.riderBalanceLimitG,
					s_cfg.riderBalanceHoldTime, s_cfg.riderBalanceMinSpeed, dt)) {
				s_balanceBailoutPending = true;
				Log("bailout: rider balance lost at %.2f m/s, %.2f g",
					balanceSpeed, fabsf(balanceLateral) / 9.81f);
			}
		}
		if (!s_aiDriving && IsMotorized(s_cfg)) {
			DashboardRuntime::Frame dashboard = {s_cfg, s_cur->flight, s_vehRefID,
				s_cur->planarMotion.speed, s_cur->drivetrain.rpm, s_heading, throttle, s_cur->drivetrain.gear, s_mountPhase == 0,
				s_engineOn, s_engStartTimer > 0, DrivingWeapons::Stowed(), boost, s_boostBlocked,
				s_cur->flightAuthority, s_cur->flightCmdValid,
				UsesTankTurret(s_cfg) ? TankTurret::MissileCooldown() : DrivingWeapons::MissileCooldown(),
				UsesTankTurret(s_cfg) ? TankTurret::Yaw() : 0,
				UsesTankTurret(s_cfg) ? TankTurret::ReloadFraction(s_cfg) : 1.0f};
			DashboardRuntime::Update(veh, dt, dashboard);
		} else HideDashboard();
		if (s_cfg.fuelOn && s_engineOn) {
			VehPersist& vp = Persist(s_vehRefID, s_cfg);
			float burn = s_cfg.fuelBase * s_cfgGlobal.fuelUse * 0.01f;
			vp.fuel -= s_cfg.reactorCoolant
				? VehicleFuelPolicy::CoolantConsumption(s_cfg.fuelCap, dt, VehicleHealthPct(veh))
				: s_cfg.flamerFuel ? VehicleFuelPolicy::PilotConsumption(burn, dt)
								   : VehicleFuelPolicy::Consumption(s_cur->drivetrain.rpm, burn,
										 boost, dt, VehicleHealthPct(veh) < 10.0f, s_cfg.fuelCells != 0, s_cfg.fuelCap);
			if (vp.fuel <= 0) {
				vp.fuel = 0;
				EngineCut(s_cfg.reactorCoolant ? "coolant" : "fuel");
				if (!s_aiDriving)
					CornerMessage(s_cfg.reactorCoolant ? "Coolant depleted. Reactor shut down."
							: s_cfg.fuelCells          ? "The cells are depleted."
							: s_cfg.flamerFuel         ? "The burner tanks are empty. The pilot light goes out."
													   : "The engine sputters dry.");
			} else if (vp.fuel < s_cfg.fuelCap * 0.15f) {
				if (!s_fuelWarned && !s_aiDriving) {
					s_fuelWarned = true;
					CornerMessage(s_cfg.reactorCoolant ? "Reactor coolant is running low."
							: s_cfg.fuelCells          ? "Cell charge is running low."
							: s_cfg.flamerFuel         ? "The burner tanks are running low."
													   : "Fuel is running low.");
				}
			} else s_fuelWarned = false;
		}
		if (IsMotorized(s_cfg)) UpdateVehicleAudio(dt, s_cfg.paddleReverse && throttle < 0 ? 0 : throttle,
			serviceBrake > handbrake ? serviceBrake : handbrake, boost);
		else UpdateBicycleAudio(dt, throttle, serviceBrake > handbrake ? serviceBrake : handbrake);
		UpdateBicycleLife(dt, throttle);
		UpdateGearAudio(dt);
		bool sirenKey = !s_aiDriving && s_cfg.siren && !s_mountPhase && !s_cur->audio.frame.dismountAudioStarted
			&& !ConfigMenu::IsOpen() && RideControls::Held(RideControls::Action::Horn);
		if (sirenKey && !s_prevSirenKey) {
			NotifySeatedRiderHorn();
			if (Siren::Toggle(veh, SoundDisabled(s_cfg.sndSirenLoop) ? nullptr : s_cfg.sndSirenLoop, s_cfg.sirenLoopDb)) {
				HornReactions::OnHorn(veh, pc, s_cfg);
				RideMischief::OnHornBlast(veh->position, veh->parentCell, s_cfg.hornNpcReactionRadius);
			}
		}
		if (!s_aiDriving) s_prevSirenKey = sirenKey;
		if (!s_aiDriving && s_cfg.siren) Siren::Update(veh, dt);
		bool repulsorKey = !s_aiDriving && s_cfg.repulsor && !s_mountPhase && !s_cur->audio.frame.dismountAudioStarted
			&& !ConfigMenu::IsOpen() && RideControls::Held(RideControls::Action::Horn);
		if (repulsorKey && !s_prevRepulsorKey && Repulsor::Fire(veh, pc, s_cfg)) {
			Hints::Used("hover.repulsor");
			if (!SoundDisabled(s_cfg.sndRepulsor)) PlayAttachedVehicleSound(s_cfg.sndRepulsor, 0.9f);
			TriggerCameraShake(.35f, .3f, -.6f, 0);
		}
		if (!s_aiDriving) s_prevRepulsorKey = repulsorKey;
		bool hornKey = !s_aiDriving && !s_cfg.siren && !s_cfg.repulsor && !s_mountPhase && !s_cur->audio.frame.dismountAudioStarted
			&& !ConfigMenu::IsOpen() && !SoundDisabled(s_cfg.sndHorn) && RideControls::Held(RideControls::Action::Horn);
		if (hornKey && VehicleHorn::Press(veh->refID, KitHorn::Loop(veh->refID, SoundDisabled(s_cfg.sndHornLoop) ? nullptr : s_cfg.sndHornLoop), KitHorn::Blast(veh->refID, s_cfg.sndHorn), s_cfg.hornDb)) {
			NotifySeatedRiderHorn();
			HornReactions::OnHorn(veh, pc, s_cfg);
			RideMischief::OnHornBlast(veh->position, veh->parentCell, s_cfg.hornNpcReactionRadius);
		}
		if (!s_aiDriving && !hornKey) VehicleHorn::Release();
		return true;
	}

	//the same ground height each aircraft hud shows
	static float AircraftGroundHeight()
	{
		if (s_cfg.fixedWing) return Plane::HeightAboveGround(s_vehRefID);
		const auto& flight = s_cur->flight;
		if (flight.supportEverSeen && flight.supportAge < 1 && std::isfinite(flight.supportGap))
			return (std::max)(0.0f, flight.supportGap / 70);
		return -1;
	}

	static bool UpdateDrivingWeapons(DrivingFrame& frame)
	{
		float dt = frame.dt;
		PlayerCharacter*& pc = frame.player;
		TESObjectREFR*& veh = frame.vehicle;

		DrivingWeapons::Input weapons = {dt, s_vehRefID, s_heading, s_mountPhase, s_aiDriving, AircraftGroundHeight()};
		if (UsesTankTurret(s_cfg)) {
			if (!TankTurret::Update(veh, pc, s_cfg, weapons, s_bounceVel)) return false;
		} else if (!DrivingWeapons::Update(veh, pc, s_cfg, weapons,
					   s_cur->audio.sndGunFire, s_bounceVel)) return false;
		if (!s_aiDriving && !s_mountPhase && s_cfg.thermalSight
			&& (s_cfg.tractorBeam || UsesTankTurret(s_cfg))) ThermalView::UpdateSensor(veh, dt);
		if (!s_aiDriving && IsVtolAircraft(s_cfg) && !IsHangGlider(s_cfg)) MissileWarning::Update(veh, dt);
		if (!s_aiDriving) {
			BombSight::Update(veh, s_cfg, dt, s_mountPhase == 0, weapons.groundHeight,
				CurrentSceneQueryContext());
			UpdateDriveByFire(pc, dt, false);
			if (!MissileFlightRuntime::Update(veh, pc, dt,
					DrivingWeapons::Payload(s_cfg), DrivingWeapons::Stowed(), s_mountPhase != 0)) return false;
			Trailer::UpdateDriving(veh, dt);
			DrivenBodyMonitor::Update(veh, pc, dt,
				{s_vehRefID, s_hkBody, VehicleWarpGuards::MissedPackageSlots()},
				{s_cur->flight.supportGap, s_cur->flight.holdZ, s_cur->flightCmd.mode,
					s_cur->flightCmdValid, s_cfg.hoverRigidFlight},
				{s_lastCameraValid, s_lastCameraWorld});
		} else Trailer::Tow(veh, dt, fmaxf(s_actions.brake, s_actions.handbrake));
		s_glassAssert -= dt;
		if (s_glassAssert <= 0) VehicleHooks::Observe("drive");
		if (s_cfgGlobal.glassShatter && s_glassAssert <= 0) {
			s_glassAssert = 0.5f;
			ApplyGlassState(veh, VehicleGlassState(s_vehRefID));
			ApplyLampState(veh, LampMaskFor(s_vehRefID));
			RearLights::Apply(veh);
		}
		HoodDamage::Update(s_cur->hoodDamage,
			{veh, s_vehRefID, dt, s_trueHorizMS, s_cur->planarMotion.fvWX, s_cur->planarMotion.fvWY});
		return true;
	}

	static float UpdateDrivingCamera(const DrivingFrame& frame)
	{
		if (s_aiDriving) return 0;
		LoopCamera::Update(ResolveVehicleRef(), frame.dt);
		float cameraPitch = s_fPitchApply;
		bool roadPitch = SupportRide::OffLevel() && SupportRide::RoadPitch(cameraPitch);
		DrivingCameraMotion::Frame camera = {
			frame.player, s_vehRefID, frame.dt, s_aiDriving, DrivingWeapons::Stowed(), s_hkBody,
			RideControls::Held(RideControls::Action::LookBack), ResolveVehicleRef,
			{s_heading, s_cur->planarMotion.speed, s_actions.steer, s_fAlpha, cameraPitch,
				s_fRollApply, s_cur->chassisPresentation.fCarPitch, s_fSpeedAlpha, s_cur->planarMotion.fvWX, s_cur->planarMotion.fvWY,
				s_fVertVel, s_trueVzMS, s_dynamics.contactAccelerationLong,
				s_dynamics.contactAccelerationLat, s_rollover, s_airborne, s_landingGate.flight,
				HkActive() && s_hkRoot ? &s_hkRoot->m_transformWorld.rotate.cr[0][0] : nullptr,
				frame.vehicle ? frame.vehicle->position.z : 0},
			{s_cur->riderSeat.lift, s_airPresentation.cameraLag,
				HoverGlide::CameraLift(s_cfg.hoverBike != 0, s_hoverGlide)
					+ (s_cfg.hoverBike && !s_cur->flightAuthority ? s_hoverAscend : 0),
				HkActive(), SupportRide::Up(s_hkFrame.upDot), s_hkRollover.active, DrivingDynamics::InClearAir(s_landingGate),
				s_cameraTransition.active,
				s_lastCameraValid, s_lastCameraPosition, roadPitch}};
		NiTransform cabin;
		if (BucketLoader::SeatPose(frame.vehicle, cabin, true)) {
			camera.motion.body = &cabin.rotate.cr[0][0];
			CameraHeading::Follow(camera.motion.body, 0, false, camera.motion.heading);
		}
		//the steadied view takes a slope at its own pace, a loop's fast follow is the road camera's
		if (SteadyFrame::CameraMotion(camera.motion)) {
			camera.presentation.roadPitch = false;
			camera.presentation.steadyHeading = true;
		}
		return DrivingCameraMotion::Update(s_cfg, camera);
	}

	static bool UpdateDrivingActions(DrivingFrame& frame, const VehicleStepControls& controls)
	{
		float dt = frame.dt;
		TESObjectREFR*& veh = frame.vehicle;
		Actor*& actor = frame.actor;
		float throttle = controls.throttle;

		HopperRuntime::Advance(s_cur->hopper, s_cur->controllerSupport, s_cfg,
			{veh, s_cur->springs.fGndZ, dt, throttle, s_fVertVel, s_airDur,
				s_airborne, s_rollover, s_hkRollover.active, s_landingGate.flight,
				s_fFrontGnd, s_fRearGnd,
				s_aiDriving && IsAiBank(s_cur) ? (int)(s_cur - s_aiSessions) : -1,
				s_dynamics.forward, s_dynamics.left, s_hkWorldObj});
		if (s_cfg.hopper && HkActive()) HopperContactSound::Lease(s_hkWorldObj, s_cfg.hopVelocity);
		if (!s_aiDriving) {
			bool actionJump = !s_aiDriving && !s_mountPhase && s_cfg.actionJump && !s_cfg.hopper
				&& RideControls::Held(RideControls::Action::Jump);
			//bmx controls share the action key: space wheelies, shift+space at
			//speed bunny-hops
			if (actionJump && !s_cfg.deckPropulsion && CycleAnim::Active()
				&& (!RideControls::Held(RideControls::Action::Boost) || fabsf(s_dynamics.forward) < 3.0f))
				actionJump = false;
			//hoppers charge the action key, a deeper squat launches higher on release
			HopperRuntime::Charge(s_cur->hopper, s_cur->controllerSupport, s_cfg,
				s_aiDriving, s_mountPhase != 0, s_airborne, dt);
			bool jumpKey = actionJump;
			bool grounded = !s_airborne && !s_rollover && !s_hkRollover.active;
			bool pop = jumpKey && !s_prevJumpKey;
			DeckOllie::Pop ollie;
			//a board winds its ollie up on the held key and pops on the release
			if (s_cfg.deckPropulsion) {
				ollie = DeckOllie::Step(s_cur->deckRide.ollie, jumpKey, grounded,
					RideControls::Held(RideControls::Action::MoveForward), dt);
				pop = ollie.fire;
				DeckTricksRuntime::Frame(dt, grounded, s_cur->deckRide.manualTime > 0,
					s_impactBailoutPending || s_balanceBailoutPending);
			}
			if (pop && grounded) {
				{
					//raw velocity writes are re-derived by the walking state machine,
					//queue the native launch so the controller enters its jump state
					s_hopperLaunchMS = s_cfg.jumpVelocity;
					if (s_cfg.deckPropulsion) {
						DeckGrindRuntime::Popped();
						//an ollie pops harder with speed, full height needs a full sprint
						float top = s_cfg.kickTopSpeed > 1.0f ? s_cfg.kickTopSpeed : 1.0f;
						float pace = fabsf(s_cur->deckRide.motion.velocity) / top;
						if (pace > 1.0f) pace = 1.0f;
						s_hopperLaunchMS *= (0.5f + 0.5f * pace) * ollie.scale;
						//forward held at the pop flips the board under the tuck
						if (ollie.flip) s_cur->deckRide.flipTime = 0.45f;
						float flight = 2.0f * s_hopperLaunchMS / HkFallGravity();
						DeckAnim::NotifyJump(s_cur->deckRide.flipTime > 0, flight);
						DeckTricksRuntime::Popped(ollie.scale, ollie.flip, flight);
					}
				}
				s_jumpGrace = 0.6f;
				s_fPitchVel += 3.2f;
				if (!s_cfg.deckPropulsion && CycleAnim::Active()) CycleRiderPresentation::NotifyJump();
				NotifyDeckJump();
				//a configured deck takeoff cue owns the pop; otherwise preserve the
				//dual-purpose hard-bump fallback used by bicycles and older profiles
				if (!s_cfg.deckPropulsion || SoundDisabled(s_cfg.sndJump))
					PlaySuspensionThud(0.8f, kSuspension_HardBump);
				//the ramp black flash lives somewhere in these frames, record the camera
				if (s_cfg.deckPropulsion) ArmCameraTrace(kCameraTraceJump);
				if (s_cfg.deckPropulsion) Log("deck: pop scale %.2f flip %d", ollie.scale, ollie.flip ? 1 : 0);
				Log("sim: jump (native)");
				if (s_cfg.deckPropulsion) {
					Hints::Used("deck.ollie");
					if (s_cur->deckRide.flipTime > 0) {
						Hints::Used("deck.kickflip");
						Records::Kickflip();
					}
				} else if (s_cfg.bicycle && !s_cfg.motorcycle) Hints::Used("bike.hop");
			}
			if (!s_aiDriving) s_prevJumpKey = jumpKey;
			bool resetKey = !s_aiDriving && RideControls::Held(RideControls::Action::Recover);
			if (resetKey && !s_prevResetKey) RequestManualRecovery();
			if (!s_aiDriving) s_prevResetKey = resetKey;
			bool searchlight = !s_aiDriving && UsesRotorcraftPresentation(s_cfg);
			bool lightKey = !s_aiDriving && (searchlight || HasHeadlights(s_cfg)) && RideControls::Held(RideControls::Action::Lights);
			if (lightKey && !s_prevLightKey && searchlight && !MissileCamera::Active()) Searchlight::Cycle(veh);
			if (lightKey && !s_prevLightKey && !searchlight) {
				s_headlightManualOverride = true;
				bool turnOn = !s_lightsOn;
				if (SetHeadlights(veh, turnOn)) {
					PlayAttachedVehicleSound(turnOn ? s_cfg.sndLightsOn : s_cfg.sndLightsOff);
					CornerMessage(turnOn ? "Headlights on." : "Headlights off.");
				} else if (turnOn && veh && HeadlightPolicy::AllBroken(LampMaskFor(veh->refID), Headlamps(s_cfg) == 1))
					CornerMessage(Headlamps(s_cfg) == 1 ? "The headlamp is shattered." : "The headlamps are shattered.");
			}
			if (!s_aiDriving) s_prevLightKey = lightKey;
			if (searchlight) Searchlight::Update(veh, DrivingWeapons::AimPoint(), dt, MissileCamera::Active());
			if (HasHeadlights(s_cfg) && s_cfg.autoHeadlights && !s_headlightManualOverride) {
				s_headlightAutoTimer -= dt;
				if (s_headlightAutoTimer <= 0) {
					s_headlightAutoTimer = 0.5f;
					bool wanted = AutomaticHeadlightsWanted(veh);
					if (wanted != s_lightsOn && SetHeadlights(veh, wanted))
						PlayAttachedVehicleSound(wanted ? s_cfg.sndLightsOn : s_cfg.sndLightsOff);
				}
			}
		} else if (HasHeadlights(s_cfg) && s_cfg.autoHeadlights && IsAiBank(s_cur)) {
			s_headlightAutoTimer -= dt;
			if (s_headlightAutoTimer <= 0) {
				s_headlightAutoTimer = 0.5f;
				bool wanted = veh && AutomaticHeadlightsWanted(veh);
				bool cast = wanted && NpcHeadlightsCast(veh);
				if (wanted != s_lightsOn || cast != s_cur->headlights.casting)
					SetHeadlights(s_cur->headlights, s_cfg, s_vehRefID, veh, wanted, cast);
			}
		}
		if (!s_aiDriving) {
			float hp = VehicleHealthPct(veh);
			UInt32 q = hp > 75.0f ? 4 : hp > 50.0f ? 3
				: hp > 25.0f                       ? 2
												   : 1;
			if (q < s_lastHealthQ) {
				char msg[64];
				sprintf_s(msg, "Vehicle condition %.0f%%", hp);
				((bool(__cdecl*)(const char*, UInt32, const char*, const char*, float, UInt8))kAddr_QueueUIMessage)(msg, 0, nullptr, nullptr, 2.0f, 0);
			}
			s_lastHealthQ = q;
		}

		//CreatureMoveHook builds the actual displacement from s_cur->planarMotion.speed/s_heading with the engine's dt
		s_cur->planarMotion.prevSpeedCmd = s_cur->planarMotion.speed;

		//one movement sequence stays active the whole drive, rate driven purely by speed:
		//forward 3 / backward 4, wheels coast down with the car and freeze at standstill
		UInt8 animGroup = (s_cur->planarMotion.speed < -1.0f) ? 4 : 3;
		if (s_cfg.creatureAnims)
			if (actor && animGroup != s_curAnimGroup) {
				s_curAnimGroup = animGroup;
				auto continuation = RideContinuation::Capture(actor);
				PlayVehicleAnim(actor, animGroup);
				if (!RideContinuation::Current(continuation)) return false;
				veh = ResolveVehicleRef(continuation.vehicleID);
				actor = veh && veh->IsActor() ? (Actor*)veh : nullptr;
			}
		if (UInt8* ad = s_cfg.creatureAnims && actor ? GetVehicleAnimData(actor) : nullptr) {
			UInt8* seq = *(UInt8**)(ad + 0xE4);
			if (seq) {
				float rate = fabsf(s_cur->planarMotion.speed) / s_cfg.animSpeedBase + s_wheelspin * 1.4f;
				if (rate < 0.001f) rate = 0.001f;
				if (rate > 3.0f) rate = 3.0f;
				*(float*)(seq + 0x28) = rate; //NiControllerSequence::m_fFrequency
				s_simDbgTimer += dt;
				if (s_simDbgTimer >= 1.0f) {
					s_simDbgTimer = 0;
					float motion = sqrtf(s_cur->planarMotion.fvWX * s_cur->planarMotion.fvWX + s_cur->planarMotion.fvWY * s_cur->planarMotion.fvWY);
					float slipNow = motion > 0.1f ? atan2f(s_cur->planarMotion.fvWX, s_cur->planarMotion.fvWY) - s_heading : 0;
					while (slipNow > 3.14159265f) slipNow -= 6.2831853f;
					while (slipNow < -3.14159265f) slipNow += 6.2831853f;
					float zm = (s_dbgZ[0] + s_dbgZ[1] + s_dbgZ[2] + s_dbgZ[3]) * 0.25f;
					Log("sim: spd %.0f gear %u surf %u slip %.2f spin %.2f hb %d air %d vz %.0f freq %.2f trav [%.0f %.0f %.0f %.0f] tilt (%.2f %.2f) bounce %.1f head %.2f corners [FL %.0f FR %.0f RL %.0f RR %.0f]",
						s_cur->planarMotion.speed, s_cur->drivetrain.gear, s_cur->wheelSurfaceRuntime.surface, slipNow, s_wheelspin, s_handbrake ? 1 : 0,
						s_airborne ? 1 : 0, s_vz, *(float*)(seq + 0x28),
						s_wheelTravel[0], s_wheelTravel[1], s_wheelTravel[2], s_wheelTravel[3],
						s_appliedPitch, s_appliedRoll, s_bounceOff, s_heading,
						s_dbgZ[0] - zm, s_dbgZ[1] - zm, s_dbgZ[2] - zm, s_dbgZ[3] - zm);
				}
			}
		}

		//under havok the engine's actor position can disagree with the warped ref (capsule
		//interactions), the node sync pins the rendered mesh to the body regardless
		if (actor && (!s_cfg.creatureAnims || HkActive()))
			SyncVehicleNode(actor);
		if (s_seatedRiderActive)
			SyncSeatedRiderNode(veh);
		RefreshHeadlightRenderData(veh);
		{
			//end of frame pose in BOTH modes: the legacy run is the reference for what a
			//correctly rendered mounted vehicle's fields look like
			static float postTimer = 0;
			postTimer -= dt;
			if (postTimer <= 0) {
				postTimer = 2.0f;
				HkLogPose(HkActive() ? "post" : "postL", veh);
			}
		}

		return true;
	}

	static bool PresentDrivingRider(DrivingFrame& frame, float relAccel)
	{
		float dt = frame.dt;
		PlayerCharacter*& pc = frame.player;
		TESObjectREFR*& veh = frame.vehicle;
		unsigned generation = s_cycleAPGeneration;
		auto* bank = s_cur;
		UInt32 vehicleID = s_vehRefID;
		TESObjectREFR* vehicleIdentity = veh;
		auto resumeRide = [&]() {
			if (generation != s_cycleAPGeneration || s_cur != bank
				|| !s_driving || !s_driveActive || s_vehRefID != vehicleID) return false;
			TESObjectREFR* current = ResolveVehicleRef(vehicleID);
			if (!current || current != vehicleIdentity) return false;
			PlayerCharacter* player = PlayerCharacter::GetSingleton();
			if (!player) return false;
			veh = current;
			pc = player;
			frame.actor = veh->IsActor() ? (Actor*)veh : nullptr;
			return true;
		};
		if (!resumeRide()) return false;

		if (!s_aiDriving) {
			SteadyFrame::Update(s_cfg, veh, dt, s_heading, s_cur->planarMotion.fvWX, s_cur->planarMotion.fvWY, s_airborne);
			DrivingSeat::Placement placement = DrivingSeat::Place(s_cur->riderSeat, pc, veh, s_cfg,
				{s_heading, DrivingCameraMotion::Read().lookBack, s_hkProxyID, HkActive, s_playerCabSeat});
			DrivingCameraMotion::SeatPlaced(s_cur->riderSeat.lift);
			if (s_playerCabSeat && s_cur->riderSeat.bodySeat) SealedCab::SealTarget(pc, veh);
			else if (s_playerCabSeat) SealedCab::UnsealTarget(pc->refID, "seat lost");
			if (placement.riderMoved) {
				DrivingPause::FollowRider(pc, placement.position);
				return false;
			}
			bool firstPerson = placement.firstPerson;
			bool holdCarTransitionStart = s_seatedRiderActive
				&& s_cur->transition.enteringCar
				&& s_mountPhase == 1
				&& (!SeatedRiderPoseReady() || !SeatedRiderVisualReady());
			if (!holdCarTransitionStart) {
				TeleportActor(pc, placement.position);
				MountedPlayerController::Hold(pc);
			}
			if (s_cfg.bicycle) {
				if (!s_dbDrawn) {
					HolsterBicycleWeapon(pc, false);
					if (!resumeRide()) return false;
				}
				if (s_cfg.riderViewModel) {
					SyncBicycleRiderNode(pc, veh);
					if (s_cfg.deckPropulsion && DeckAnim::Active()) {
						CycleRiderPresentation::UpdateDeck(pc, s_cfg,
							{s_cur->deckRide.motion.velocity, s_cur->deckRide.motion.kickPhase, s_jumpGrace,
								s_cur->deckRide.flipTime, s_riderBalance.overloadTime, s_airborne,
								DeckOllie::Winding(s_cur->deckRide.ollie), s_cur->deckRide.motion.reversing,
								DeckGrindRuntime::Active(), (signed char)DeckGrindRuntime::Across(), DeckSpinRuntime::Switch()},
							dt, RideControls::Held);
						if (!resumeRide()) return false;
					}
					if (!s_cfg.deckPropulsion && !s_cfg.motorcycle && CycleAnim::Active()) {
						bool wheelie = CycleRiderPresentation::UpdateCycle(pc, s_cfg,
							{s_dynamics.forward, s_airborne, s_boostActive, s_cur->drivetrain.rpm,
								s_actions.throttle > .1f},
							dt, RideControls::Held);
						if (!resumeRide()) return false;
						CycleRiderPresentation::AdvanceWheelie(s_cur->cyclePresentation, wheelie, s_airborne, dt);
					} else CycleRiderPresentation::UpdateUnpacked(s_cur->cyclePresentation, s_cfg,
						s_dynamics.forward, s_aiDriving, s_airborne, dt, RideControls::Held);
					if (s_cfg.deckPropulsion)
						DeckCameraDiagnostics::Update(pc, veh,
							{s_landingGate.flight, s_cur->springs.fGndZ, s_lastCameraValid,
								s_lastCameraWorld, s_lastCameraRotation, CurrentSceneQueryContext});
					MaintainBicycleBodyIdle(pc, dt);
					if (!resumeRide()) return false;
					if (firstPerson) {
						ResumeBicycleRiderIdle();
						MaintainBicycleRider(pc, dt);
						if (!resumeRide()) return false;
					} else {
						SuspendBicycleRiderIdle(pc);
						if (!resumeRide()) return false;
					}
				}
			}
			MaintainSeatedRider(pc, dt);
			if (!resumeRide()) return false;
			UpdateCompanionRide(dt);
			if (!resumeRide()) return false;
			if (!(s_seatedRiderActive && CarTransitionProfile::Supported(s_seatedRiderBaseLow))
				|| (s_mountPhase == 1 && !s_cur->transition.enteringCar && !SeatedRiderPoseReady()))
				SetPlayerCulled(pc, true);
			if (s_cfg.bicycle && !s_cfg.riderViewModel)
				CullBicycleViewModel(pc);
			//per-frame assert, jdc only rewrites its tile on its own state changes
			SetCrosshairVisible(s_dbCrosshair);
			DrivingFov::Update(pc, s_cfg, {dt, s_cur->planarMotion.speed, relAccel, DrivingCameraMotion::Read().swingScale, s_aiDriving, DrivingWeapons::Stowed(), s_boostActive});
		} else {
			AiNpcSeatFrame(veh, dt);
			if (!resumeRide()) return false;
			SeatOccupancy::UpdateVehicle(s_vehRefID, dt);
			if (!resumeRide()) return false;
			AiBrainFrame(veh, dt);
			//the bank's loops ride on the vehicle, their volume follows the listener
			s_cur->audio.bankGain = SoundPlayback::ListenerGainTo(veh->position);
			PlaceBankLoops(veh->position);
		}

		return true;
	}

	static void QueueAiRiderThrow(TESObjectREFR* veh)
	{
		if (!veh || !AiThrowsRider(s_cfg)) return;
		AiRiderThrow::Queue(s_vehRefID, s_aiNpc.RefID(), veh->position.x, veh->position.y, veh->position.z,
			s_cur->planarMotion.fvWX, s_cur->planarMotion.fvWY, s_hkRollover.active ? "a rollover" : "an impact");
	}

	static void FinishDrivingFrame(const DrivingFrame& frame, DrivingBailoutFrame& bailout)
	{
		float dt = frame.dt;
		TESObjectREFR* veh = frame.vehicle;
		BailoutSnapshot& impactBailout = bailout.snapshot;
		bool impactBailoutArmed = bailout.armed;
		bool hopperCrashBailout = bailout.hopperCrash;

		if (!s_aiDriving) MountDialogue::SetRideLoop(PlayerRideLoop());

		if (IsMotorized(s_cfg) || s_cfg.hopper)
			UpdateRunOver(veh, dt, s_cfg.hopper ? kRunOver_RagdollOnly : kRunOver_Damage);
		VehicleImpact::FramePresent();
		if (!s_aiDriving) {
			RideTheft::NoteDriving(s_vehRefID);
			RiddenHull::Update(veh, dt);
			ShoveOffBike::Update(veh, dt);
		}
		//the player's bailout throws the player's body, an ai bike's rider is thrown once every ai bank has run
		if (s_aiDriving) {
			if (s_impactBailoutPending) QueueAiRiderThrow(veh);
			s_impactBailoutPending = s_balanceBailoutPending = false;
		}
		if (s_impactBailoutPending && HoverBikeAbsorbsImpact()) {
			s_impactBailoutPending = false;
			Log("hoverbike: absorbed pending impact, rider retained");
		}
		if (s_impactBailoutPending || s_balanceBailoutPending) {
			bool balanceLoss = s_balanceBailoutPending && !s_impactBailoutPending;
			s_impactBailoutPending = false;
			s_balanceBailoutPending = false;
			if (impactBailoutArmed) {
				impactBailout.bicycleFall = s_cfg.bicycle && !s_cfg.motorcycle && !s_cfg.deckPropulsion;
				PlayVehicleSound(s_cfg.sndCrash);
				if (impactBailout.outcome.kind == VehicleBailout::kSafe) {
					impactBailout.outcome.kind = VehicleBailout::kRagdoll;
					impactBailout.retainVehicleMotion = HkActive() && s_hkProxyID != 0;
				}
				Log("bailout: exposed rider thrown by %s",
					balanceLoss ? "balance loss"
								: (hopperCrashBailout ? "hopper crash" : "impact"));
				if (s_cfg.deckPropulsion) DeckTricksRuntime::Bailed(balanceLoss ? "balance loss" : "impact");
				ApplyMovingBailout(impactBailout);
			}
		}
	}

	static void UpdateDriving(float dt)
	{
		DrivingFrame frame = {dt};
		if (!PrepareDrivingFrame(frame)) return;
		VehicleStepControls controls;
		if (!ProduceDrivingControls(frame, controls)) return;
		DrivingBailoutFrame bailout;
		if (!AdvanceDrivingPhysics(frame, controls, bailout)) return;
		if (!UpdateDrivingWeapons(frame)) return;
		float relAccel = UpdateDrivingCamera(frame);
		if (!UpdateDrivingActions(frame, controls)) return;
		if (!PresentDrivingRider(frame, relAccel)) return;
		FinishDrivingFrame(frame, bailout);
		if (!s_aiDriving && s_playerSession.driving && HkActive()) {
			if (TESObjectREFR* vehicle = ResolveVehicleRef())
				if (HordeBoundary::Apply(s_vehRefID, (hkpRigidBody*)s_hkBody, vehicle->position, s_hkImpScale, dt)) {
					s_hkImpulsedThisFrame = true;
					s_hkPrevCmdValid = false;
				}
		}
	}

	static void LoadConfig()
	{
		HorseAppearance::ClearBases();
		VehicleProfiles::Load(s_cfg, s_cfgGlobal, s_aiSessionCap, BindHorseHoofSound);
		TyreDeformation::shape = {s_cfgGlobal.tyreCollapse, s_cfgGlobal.tyreSag, s_cfgGlobal.tyreBulge,
			s_cfgGlobal.tyrePinch, s_cfgGlobal.tyreFlop};
		RideControls::LoadPadOverrides();
		HorseCoatCache::Configure();
		DeckTricksRuntime::Configure(s_cfgGlobal.deckTrickBanners);
		VehicleGarage::Configure(s_cfgGlobal.autoStoreParked);
		GarageManage::Configure(s_cfgGlobal.deliveryFeeMultiplier, s_cfgGlobal.freeDelivery);
		KitShop::ApplyConfig(s_cfgGlobal.kitPriceMultiplier, s_cfgGlobal.freeCustomisation);
	}

	//the engine's collision matrix clears layer 35 against itself, so two driven hulls
	//pass through each other. 0xC827F0 = bhkCollisionFilter::SetLayerCollision, cdecl,
	//symmetric write into the layerBitfields table at 0x1267F20
	static void EnableHullPairCollision()
	{
		((void(__cdecl*)(UInt32, UInt32, bool))0xC827F0)(35, 35, true);
		//layer 35 has no clears in the engine's own matrix init, so a driven hull pairs
		//with every biped in reach. parked vehicles are creatures, so a car park puts
		//dozens of biped agents on the body and the solver bleeds it down to a crawl.
		//hkBipedContacts rejects the contacts one by one, this stops the pairs forming
		//at all. parked hulls live on layer 3 and keep blocking actors
		((void(__cdecl*)(UInt32, UInt32, bool))0xC827F0)(35, 8, false);
		//walkers must be BLOCKED by a onebody hull without being able to shove it:
		//charcontroller phantoms collide (their proxy push is zeroed above
		//fMoveLimitMass, a 1600 mass car never feels them), while the biped rigid
		//agents that carry the infinite-authority shove stay unpaired above
		((void(__cdecl*)(UInt32, UInt32, bool))0xC827F0)(35, 30, true);
		//the activation crosshair is a ViewCaster phantom on layer 40 (filter built
		//at 0x631AB0), the pair is dead in the engine matrix so a layer 35 hull
		//never prompts. a car must answer the pick
		((void(__cdecl*)(UInt32, UInt32, bool))0xC827F0)(35, 40, true);
	}

	UInt32 ConfigMenu::GetRiddenProfile()
	{
		Config* profile = ProfileForVehicle(ApiResolveVehicle(GetPlayerVehicle()));
		if (profile)
			for (const auto& entry : VehicleProfiles::Entries())
				if (&entry.cfg == profile) return entry.formID;
		return 0;
	}

	bool ConfigMenu::GetGlobalConfig(Config& config)
	{
		config = s_cfgGlobal;
		return true;
	}

	void ConfigMenu::ReloadGlobalConfig()
	{
		OnReloadConfig();
	}

	void ApplyRiddenProfileOverride(UInt32 ridden, UInt32 formID, const Config& authored)
	{
		if (ridden == formID) {
			s_playerSession.cfg.camDistMin = authored.camDistMin;
			s_playerSession.cfg.camOffsetZ = authored.camOffsetZ;
			s_playerSession.cfg.camPullback = authored.camPullback;
			s_playerSession.cfg.camYawFollowRate = authored.camYawFollowRate;
			s_playerSession.cfg.speedFov = authored.speedFov;
			s_playerSession.cfg.camFrameAimHeight = authored.camFrameAimHeight;
		}
		if (ridden == formID && UsesTankTurret(s_playerSession.cfg)) {
			s_playerSession.cfg.requireCompanionGunner = authored.requireCompanionGunner;
			Log("tank gunner: profile %08X requirement %u applied", formID, authored.requireCompanionGunner ? 1u : 0u);
		}
		if (ridden == formID && UsesHoverBikeThrusters(s_playerSession.cfg)) {
			s_playerSession.cfg.hoverHopHangTime = authored.hoverHopHangTime;
			s_playerSession.cfg.hoverObstacleSpeed = authored.hoverObstacleSpeed;
			s_playerSession.cfg.hoverDodgeDistance = authored.hoverDodgeDistance;
			s_playerSession.cfg.hoverDodgeCooldown = authored.hoverDodgeCooldown;
			Log("hoverbike tuning: profile %08X hang %.2fs crossing %.0f%% dodge %.2fm cooldown %.2fs applied",
				formID, authored.hoverHopHangTime, authored.hoverObstacleSpeed * 100,
				authored.hoverDodgeDistance, authored.hoverDodgeCooldown);
		}
		if (ridden == formID && UsesRotorcraftPresentation(s_playerSession.cfg)) {
			if (s_playerSession.cfg.vertibirdPayload != authored.vertibirdPayload)
				MissileFlightRuntime::CancelRipple();
			s_playerSession.cfg.vertibirdGun = authored.vertibirdGun;
			s_playerSession.cfg.vertibirdPayload = authored.vertibirdPayload;
			Log("vertibird hardpoints: profile %08X gun %u payload %u applied to current bird",
				formID, authored.vertibirdGun, authored.vertibirdPayload);
		}
	}

	namespace RideSave {
		using SaveFn = void(__thiscall*)(BGSSaveLoadGame*, void*);
		static SaveFn s_original = nullptr;
		static bool s_saving = false;

		static void __fastcall SaveHook(BGSSaveLoadGame* game, void*, void* file)
		{
			if (s_saving) {
				s_original(game, file);
				return;
			}
			s_saving = true;
			OnSaveGame();
			Log("rider save: transient state cleared before actor serialization");
			s_original(game, file);
			s_saving = false;
		}

		static void InitHooks()
		{
			static CallDetour save;
			if (s_original) return;
			if (save.ReplaceCall(0x8505BB, (UInt32)SaveHook)) {
				s_original = (SaveFn)save.GetOverwrittenAddr();
				Log("rider pre-save hook installed (chained %08X)", (UInt32)s_original);
			} else Log("rider pre-save hook unavailable: actor protection cannot be released before saving");
		}
	}

	//aboard a ride, at its controls or in a seat of it
	bool ChutePlayerDriving() { return s_playerSession.driving || PlayerSeat::Vehicle() != 0; }
	bool ChutePlayerMounting() { return s_mountPhase != 0; }
	bool ChuteSupplyEnabled()
	{
		if (s_playerSession.driving) return s_playerSession.cfg.parachuteSupply;
		const VehicleSessionState* ride = SessionForVehicle(PlayerSeat::Vehicle());
		return ride && ride->cfg.parachuteSupply;
	}
	bool ChuteDriveCameraPinned() { return s_camPinned; }
	bool ChuteSaveReady() { return RideSave::s_original != nullptr; }
	bool ChuteAiDriver(UInt32 refID) { return IsAiSessionDriver(refID); }
	void ReturnChuteCamera(float chase, float vanity, float shoulder)
	{
		if (s_camPinned) {
			s_savedChaseMax = chase;
			s_savedVanityMin = vanity;
			s_savedShoulderX = shoulder;
		} else {
			*(float*)(kSetting_ChaseCameraMax + 4) = chase;
			*(float*)(kSetting_VanityWheelMin + 4) = vanity;
			*(float*)(kSetting_OverShoulderPosX + 4) = shoulder;
		}
	}

	void Init()
	{
		s_mainThreadId = GetCurrentThreadId();
		Log("build " __DATE__ " " __TIME__); //log-vs-binary mismatch detector
		RideSave::InitHooks();
		RoadsideSigns::SetSaveCleanupReady(RideSave::s_original != nullptr);
		HorseCrap::SetSaveCleanupReady(RideSave::s_original != nullptr);
		LoadConfig();
		SupportMeshWelding::InitHooks();
		SupportImpulseDiagnostics::InitHooks();
		SupportHullFriction::InitHooks();
		VehicleProfiles::CaptureWorkerBases();
		VehiclePathing::InitHooks();
		ConfigMenu::Init(s_cfgGlobal.keyConfigMenu, s_cfgGlobal.menuStickDeadzone);
		MountedMovement::InitHooks();
		MountedPhysics::InitHooks();
		MotorcycleFootIK::InitHooks();
		HorseAnimClock::InitHooks();
		HorseHoofTrace::InitHooks();
		VehicleCargo::InitHooks();
		DrivingCompass::InitHooks();
		DrivingJVO::InitHooks();
		DrivingMap::InitHooks();
		BicycleHUD::InitHooks();
		GrassShield::Init();
		CreosoteCrush::Init();
		CarCrush::Init();
		HornReactions::Init();
		ResolveSkidTextureSet();
		EnableHullPairCollision();
		Traffic::Init();
		MountedTravellers::Init();
		Encounters::Init();
		DriveState::Init();
		RiderBrain::Init();
		DriveBy::Init();
		SeatFire::Init();
		PlayerSeat::InitHooks();
		RaceWeapons::InitHooks();
		RaceConditions::InitHooks();
		RoadWetness::LoadTuning();
		RaceFloodlights::LoadTuning();
		GlassRain::LoadTuning();
		WorldSupplies::Init(s_cfgGlobal);
		CoolantLoot::Init(s_cfgGlobal);
		Log("parked hull rebuild quarantine 1 installed");
		Log("parked collision envelope fix 1 installed");
		Log("dedicated parked proxies and saved-motion restore fix 1 installed");
		Log("worker-safe root motion and hoverbike hull fix 1 installed");
		Log("companion passengers installed: %u authored slots, creature poses enabled", kPassengerCapacity);
		Log("ramp passenger stability 1 installed");
		Log("passenger transfer state machine 1 installed");
		Log("passenger isolated visual 1 installed");
		Log("passenger visual publication diagnostic 1 installed");
		Log("passenger snapshot cull reset 1 installed");
		Log("passenger snapshot pose gate 1 installed");
		Log("passenger animated clone 1 installed");
		Log("passenger clone controller update 1 installed");
		Log("passenger clone target controllers 1 installed");
		Log("passenger clone local controller clock 1 installed");
		Log("passenger controlled block layout 1 installed");
		Log("passenger clone binding diagnostic 1 installed");
		Log("passenger clone selective refresh 1 installed");
		Log("passenger pillion profile 1 installed");
		Log("hoverglide runway ledge hardening 1 installed");
		Log("hoverglide controller authority 1 installed");
		Log("hoverglide spatial corridor 1 installed");
		Log("hoverglide generous height 1 installed");
		Log("hoverglide 160 clearance and hoverbike radio 1 installed");
		Log("hoverglide traversal wall ownership 1 installed");
		Log("hoverboard flight corridor 2 installed");
		Log("hoverboard sustained flight and camera 1 installed");
		Log("hoverboard mounted authority 1 installed");
		Log("hoverglide obstacle-top ceiling exclusion 1 installed");
		Log("hoverbike contact model 1 installed");
		Log("hoverbike coast stabilizer 1 installed");
		Log("unoccupied physical rest delivery 1 installed");
		Log("mounted automatic headlights 1 installed");
		FlightQuery::Init(s_mainThreadId);
		Log("flight shell shadow 1 installed, yaw envelope route approval pending containment derivation");
		if (LoadedAreaFlightFix::InitHooks()) RaceRoad::InitHooks();
		bool knockAnim = *(UInt8*)0x88AEF6 == 0xE8
			&& s_knockAnimDetour.ReplaceCall(0x88AEF6, (UInt32)PlayKnockAnimHook);
		if (knockAnim)
			s_originalPlayKnockAnim =
				(PlayKnockAnimFn)s_knockAnimDetour.GetOverwrittenAddr();
		Log("vehicle knock anim gate %u installed", knockAnim ? 1u : 0u);
		HorseFalls::InitHooks(knockAnim);
		VehicleWarpGuards::InitHooks();
		TravellerCrowd::InitHooks();
		CamTrim::InstallHook();
		PadOwnership::Install();
		PipBoyRide::InstallHooks();
#if DRIVABLES_BUILD_MODE == 0
		//0x976696 = the ref dtor purge's only call to the guarded unlink 0x992920
		bool refUnlink = *(UInt8*)0x976696 == 0xE8
			&& s_refUnlinkDetour.ReplaceCall(0x976696, (UInt32)RefUnlinkLogHook);
		if (refUnlink)
			s_originalRefUnlink = (RefUnlinkFn)s_refUnlinkDetour.GetOverwrittenAddr();
		Log("load-window dtor diagnostic %u installed", refUnlink ? 1u : 0u);
#endif
		bool parkedStartThreads = *(UInt8*)0x86EC87 == 0xE8 && *(UInt8*)0x86EC93 == 0xE8
			&& s_parkedStartThreadsDetour.ReplaceCall(0x86EC87,
				(UInt32)ParkedStartThreadsHook);
		if (parkedStartThreads)
			s_originalStartThreads =
				(StartThreadsFn)s_parkedStartThreadsDetour.GetOverwrittenAddr();
		bool parkedRunTasks = parkedStartThreads
			&& s_parkedRunTasksDetour.ReplaceCall(0x86EC93,
				(UInt32)ParkedRunTasksHook);
		if (parkedRunTasks)
			s_originalRunTasks =
				(RunTasksFn)s_parkedRunTasksDetour.GetOverwrittenAddr();
		else if (parkedStartThreads) {
			//the two sites are one feature, a lone first hook is taken back out
			WriteRelCall(0x86EC87, (UInt32)s_originalStartThreads);
			parkedStartThreads = false;
		}
		if (parkedStartThreads && parkedRunTasks) {
			Log("parked pre-publish root sync installed (chained %08X/%08X)",
				(UInt32)s_originalStartThreads, (UInt32)s_originalRunTasks);
			Log("companion passenger isolated controller 1 installed");
		} else Log("parked pre-publish root sync not installed (%u/%u)",
			parkedStartThreads ? 1u : 0u, parkedRunTasks ? 1u : 0u);
		Log("parked release cleanup 1 installed");
		if (s_cameraRiderPrepareDetour.ReplaceCall(0x94AE94, (UInt32)CameraRiderPrepareHook)) {
			s_originalCameraRiderPrepare = (CameraRiderPrepareFn)s_cameraRiderPrepareDetour.GetOverwrittenAddr();
			Log("camera rider prepare hook installed (chained %08X)", (UInt32)s_originalCameraRiderPrepare);
		} else Log("camera rider prepare site not a call, bicycle visual sync disabled");
		if (s_cameraUpdateDetour.ReplaceCall(0x94BE00, (UInt32)CameraUpdateHook)) {
			s_originalCameraUpdate = (CameraUpdateFn)s_cameraUpdateDetour.GetOverwrittenAddr();
			Log("camera final hook installed (chained %08X)", (UInt32)s_originalCameraUpdate);
		} else Log("camera final site not a call, skipped");
		Log("camera final clearance %s", DrivingCameraClearance::InitHooks() ? "installed" : "unavailable");
		VatsRiderAnchor::InitHooks();
		InitCameraTransitionDiagnostics();
		if (s_rootMotionDetour.ReplaceCall(0x886E06, (UInt32)RootMotionHook)) {
			s_originalRootMotion = (RootMotionFn)s_rootMotionDetour.GetOverwrittenAddr();
			Log("parked root motion hook installed (chained %08X)", (UInt32)s_originalRootMotion);
		} else Log("parked root motion site not a call, skipped");
		if (*(UInt8*)0x9E9F16 == 0xE8 && *(UInt8*)0x9E9F2F == 0xE8) {
			bool rotated = s_playerRootMotionRotatedDetour.ReplaceCall(
				0x9E9F16, (UInt32)PlayerRootMotionRotatedHook);
			bool zeroZ = s_playerRootMotionZeroZDetour.ReplaceCall(
				0x9E9F2F, (UInt32)PlayerRootMotionZeroZHook);
			if (rotated && zeroZ) {
				s_originalPlayerRootMotionRotated =
					(RootMotionFn)s_playerRootMotionRotatedDetour.GetOverwrittenAddr();
				s_originalPlayerRootMotionZeroZ =
					(RootMotionFn)s_playerRootMotionZeroZDetour.GetOverwrittenAddr();
				Log("player rider root motion hooks installed (chained %08X/%08X)",
					(UInt32)s_originalPlayerRootMotionRotated,
					(UInt32)s_originalPlayerRootMotionZeroZ);
			} else {
				if (rotated) WriteRelCall(0x9E9F16,
					s_playerRootMotionRotatedDetour.GetOverwrittenAddr());
				if (zeroZ) WriteRelCall(0x9E9F2F,
					s_playerRootMotionZeroZDetour.GetOverwrittenAddr());
				Log("player rider root motion hook install failed, rolled back");
			}
		} else Log("player rider root motion sites not calls, skipped");
		VehicleHooks::InstallActivation({CreatureActivateHook, ContainerActivateHook, NpcActivateHook});
		HorseTethers::Init();
		VehicleHooks::InstallRuntime({ActivatorActivateHook, CreatureMoveHook, CreatureLoad3DHook});
		ProjectileImpactHooks::InitHooks(s_mainThreadId);
		FlameProjectileHooks::InitHooks(s_mainThreadId);
		ShipWeapons::InitHooks();
		TankFlameStream::InitHooks();
		ExplosionDamage::InitHooks(s_mainThreadId);
		SealedCab::InitHooks(s_mainThreadId);
		HullShots::InitHooks(s_mainThreadId);
		TravellingShots::InitHooks(s_mainThreadId);
		MountShots::InitHooks();
		RiderMelee::Install();
		BumperContacts::InitHooks();
		HopperContactSound::InitHooks();
		InstallCombatSurrogateHooks();
		ThermalView::Init();
		VehicleHooks::FinishInstall(VehicleProfiles::BaseForms().size());
	}

	static void ProcessPendingDetonate()
	{
		if (!s_pendingDetonateRefID) return;
		UInt32 refID = s_pendingDetonateRefID;
		s_pendingDetonateRefID = 0;
		if (!LookupForm(refID)) return;
		if (s_playerSession.driving && s_playerSession.vehRefID == refID) {
			BankScope player(&s_playerSession);
			Actor* veh = ResolveVehicle();
			BailoutSnapshot bailout = CaptureBailout(veh);
			//the blast throws the pilot clear into a real fall, the chute is the out
			bailout.outcome.kind = VehicleBailout::kFreefall;
			bailout.outcome.damage = 0;
			ApplyMovingBailout(bailout);
			TumbleChuteFall(); //blown out spinning, a pulled chute recovers it
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			if (pc && !pc->GetDead()) pc->DamageHealthAndFatigue(75.0f, 0, nullptr);
		}
		OneBody::Damage(refID, 1000000.0f, false);
		Log("detonate: vehicle %08X, hull condemned", refID);
	}

	//HandlePipboyMode 0x70EE80 holds a request in state 1 while the current action is busy,
	//and the seat pose is a special idle (13). the engine stops that idle itself once past
	//the gate, so the seat only has to release the action. SetCurrentActionAndSequence is
	//HighProcess vtbl +0x3EC (0x8DA270), writes +0x2EC/+0x2F0 only
	static void ReleaseSeatForPipBoy()
	{
		constexpr UInt32 kPipBoyRequested = 1;
		constexpr SInt16 kActionSpecialIdle = 13, kActionNone = -1;
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		PipBoyPoseTrace::Frame(s_playerSession.driving && ui ? ui->pipBoyMode : 0, s_playerSession.vehRefID);
		if (!s_playerSession.driving || s_aiDriving || !ui || ui->pipBoyMode != kPipBoyRequested
			|| !pc || !pc->baseProcess || pc->baseProcess->GetCurrentAction() != kActionSpecialIdle) return;
		pc->baseProcess->SetCurrentActionAndSequence(kActionNone, nullptr);
		Log("pipboy: seat idle action released for the raise, vehicle %08X", s_playerSession.vehRefID);
	}

	void Update()
	{
#if DRIVABLES_BUILD_MODE == 0
		HorseAnimTrace::UpdateScope rideTiming;
#endif
		TrackedRollTrace::Frame rollTrace;
		HullStrikes::Frame hullStrikes;
		TrackedRollTrace::AfterHullLimit();
		WorldClock::Begin();
		TravellingShots::Refresh();
		MountShots::Refresh();
		HordePerformance::UpdateTrace performance;
		SeatNodeEpoch::Begin();
		HorseInertia::BeginFrame();
		HorseExitAnchor::Check();
		if (HopperGateTransit::Active()) {
			BankScope player(&s_playerSession);
			HopperGateTransit::Finish();
			InterfaceManager* ui = InterfaceManager::GetSingleton();
			HopperGateTransit::Update(TimeGlobal::Get()->secondsPassed,
				ui && ui->currentMode == 1 && !ui->pipBoyMode && !ConsoleIsOpen() && !ConfigMenu::IsOpen());
		}
		if (RideTravelWatch::Observe(PlayerCharacter::GetSingleton(), s_playerSession.driving && s_playerSession.driveActive && !s_playerSession.transition.phase ? s_playerSession.vehRefID : 0,
				s_playerSession.cfg.livingMount != 0)) {
			BankScope player(&s_playerSession);
			StopDriving(false);
		}
		WorldDistribution::Update(s_cfgGlobal);
		ArenaLights::Update(TimeGlobal::Get()->secondsPassed);
		IndustrialDiscovery::Update(s_cfgGlobal);
		WorldSupplies::Update(s_cfgGlobal, TimeGlobal::Get()->secondsPassed);
		WorldSites::Update(s_cfgGlobal, TimeGlobal::Get()->secondsPassed);
		CoolantLoot::Update(s_cfgGlobal);

		performance.Next(HordePerformance::UpdatePhase::Controls);
		RideControls::SetContext(s_playerSession.driving ? RideControls::RideFor(s_playerSession.cfg)
				: ChuteFallActive()                      ? RideControls::Ride::Parachute
														 : RideControls::Ride::OnFoot,
			s_dbDrawn ? RideControls::Mode::WeaponDrawn : RideControls::Mode::Riding,
			s_playerSession.driving ? s_playerSession.cfg : s_cfgGlobal, s_cfgGlobal);
		UpdateRideCameraInput();
		RestoreDriverSway();
		RestoreCompanionSway();
		Boarding::Restore();
		//release still runs when menus freeze the simulation delta or the drive exits early.
		InterfaceManager* audioUI = InterfaceManager::GetSingleton();
		PlayerCharacter* audioPlayer = PlayerCharacter::GetSingleton();
		bool hornAllowed = s_playerSession.driving && !s_playerSession.cfg.livingMount
			&& !s_playerSession.transition.phase && !s_playerSession.audio.frame.dismountAudioStarted
			&& audioPlayer && !audioPlayer->GetDead() && audioUI
			&& audioUI->currentMode == 1 && !audioUI->pipBoyMode
			&& !ConfigMenu::IsOpen() && !ConsoleIsOpen()
			&& !SoundDisabled(s_playerSession.cfg.sndHorn);
		if (!hornAllowed) VehicleHorn::Reset();
		else if (!RideControls::Held(RideControls::Action::Horn)) VehicleHorn::Release();
		if (!s_playerSession.driving || !s_playerSession.cfg.siren || s_playerSession.transition.phase
			|| s_playerSession.audio.frame.dismountAudioStarted || !audioPlayer || audioPlayer->GetDead())
			Siren::Release();
		StartupTrace::Tick(s_playerSession.driving, audioUI ? audioUI->currentMode : 0,
			audioUI && audioUI->pipBoyMode, s_playerSession.transition.phase,
			s_playerSession.engineDemand.running, s_playerSession.engineDemand.startTimer);
		performance.Next(HordePerformance::UpdatePhase::Interaction);
		DrivingMap::Update();
		BoardPickup::Update();
		if (RideControls::TakeSkateboardPress()) CarriedBoard::Use();
		VehicleIntroduction::Update();
		UpdateVehicleServiceMenu();
		TimeGlobal* campTime = TimeGlobal::Get();
		HorseStandingGround::Update(campTime ? campTime->secondsPassed : 0, audioUI && audioUI->currentMode == 1 && !audioUI->pipBoyMode && !HorseCommandMenu::IsOpen() && !ConfigMenu::IsOpen() && !ConsoleIsOpen());
		HorseCamp::Update(campTime ? campTime->secondsPassed : 0, audioUI && audioUI->currentMode == 1 && !audioUI->pipBoyMode && !HorseCommandMenu::IsOpen() && !ConfigMenu::IsOpen() && !ConsoleIsOpen());
		HorseAppearance::Update();
		HorseLantern::Update(campTime ? campTime->secondsPassed : 0, audioUI && audioUI->currentMode == 1);
		HungParts::Update(campTime ? campTime->secondsPassed : 0, audioUI && audioUI->currentMode == 1);
		ReleaseSeatForPipBoy();
		HorseOwnership::Update();
		VehicleAccess::Update();
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		WildHorses::Update(campTime ? campTime->secondsPassed : 0, ui && ui->currentMode == 1 && !ui->pipBoyMode && !ConfigMenu::IsOpen() && !ConsoleIsOpen(), s_cfgGlobal.wildHorses);
		ProcessHorseCommandAction(ui);
		BicycleHUD::Update();
		UpdatePendingHorseActivation(ui);
		if (UInt32 approved = HorseOwnership::TakeApprovedMount()) {
			TESForm* form = LookupForm(approved);
			Actor* mount = form && form->IsActor() ? (Actor*)form : nullptr;
			bool tethered = mount && HorseIsTethered(mount);
			PlayerCharacter* player = PlayerCharacter::GetSingleton();
			if (s_driving || s_mountPhase || !mount || !player || !IsLivingMountActor(mount)
				|| (AnySessionDriving(mount->refID) && !VehicleInteractionAccess::AiRideHandsOver(mount->refID))
				|| mount->IsDeleted() || mount->GetDead()
				|| (!LivingMountTakeable(mount) && !tethered))
				Log("horse owner: approved mount %08X no longer available", approved);
			else if (LivingMountHostile(mount))
				CornerMessage("It shies away.");
			else if (ActorInWater(mount) || ActorInWater(player))
				CornerMessage("You cannot ride while submerged.");
			else {
				if (tethered) HorseTethers::Release(mount);
				if (LivingMountTakeable(mount)) BeginMount(mount);
				else Log("horse owner: approved mount %08X failed after untether", approved);
			}
		}
		HorseTakeover::Update();
		float dt = TimeGlobal::Get()->secondsPassed;
		const float projectileDt = dt;
		//the f10 and horse command menus leave the world running, so the ride stays bound under them
		bool horsePlaying = s_playerSession.driving && s_playerSession.cfg.livingMount
			&& ui && ui->currentMode == 1 && !ui->pipBoyMode
			&& !ConsoleIsOpen() && std::isfinite(dt) && dt > 0 && dt <= 0.1f;
		HorseTravel::Bind(horsePlaying ? s_playerSession.vehRefID : 0);
		if (horsePlaying) HorseTravel::Tick(dt);
		else {
			HorseObstacleRuntime::Reset();
			HorseImpactAudio::Reset();
			MountSwimming::Stop(s_playerSession.mountSwimming, s_playerSession.audio.sndSwim, true);
			if (MountedMelee::Active()) MountedMelee::Reset(HorseMount::SwingAdapter());
		}
		HorseCoat::Update(dt, ui && ui->currentMode == 1 && !ui->pipBoyMode && !HorseCommandMenu::IsOpen() && !ConfigMenu::IsOpen() && !ConsoleIsOpen(), s_cfgGlobal.horseCoats);
		VehicleDirt::Update(dt, s_cfgGlobal.vehicleDust != 0);
		LiveryParts::Update(dt);
		HorseHoofContact::BeginFrame(dt, s_cfgGlobal.horseHoofDust && ui && ui->currentMode == 1 && !ui->pipBoyMode && !ConfigMenu::IsOpen() && !ConsoleIsOpen());
		HorseAnimTrace::Tick(s_playerSession.driving && s_playerSession.cfg.livingMount,
			ui && ui->currentMode == 1 && !ui->pipBoyMode && !ConfigMenu::IsOpen()
				&& !ConsoleIsOpen() && std::isfinite(dt) && dt > 0.0001f,
			s_playerSession.vehRefID, dt);
		if (dt > 0.1f) dt = 0.1f;
		UpdateMountedHorseCareHold(ui);
		UpdateHorseWhistle(dt > 0 ? dt : 0, ui);
		Boarding::Update(ui && ui->currentMode == 1 && !ConsoleIsOpen() && !ConfigMenu::IsOpen() ? dt : 0);
		if (ui && ui->currentMode == 1) UpdateHorseGunfire();
		UpdateHorsePetting(dt > 0 ? dt : 0, ui);
		HorseLead::Update(dt > 0 ? dt : 0, ui);
		CowboyLasso::Update(dt > 0 ? dt : 0, ui);
		UpdateHorseCommands(dt > 0 ? dt : 0, ui);
		HorsePresence::Update(dt, ui && ui->currentMode == 1 && !ui->pipBoyMode && !HorseCommandMenu::IsOpen() && !ConfigMenu::IsOpen() && !ConsoleIsOpen());
		HitchingRails::Update(dt, ui && ui->currentMode == 1 && !ui->pipBoyMode && !HorseCommandMenu::IsOpen() && !ConfigMenu::IsOpen() && !ConsoleIsOpen());
		HorseReactions::Update(dt, ui && ui->currentMode == 1 && !ui->pipBoyMode && !ConfigMenu::IsOpen() && !ConsoleIsOpen());
		HorseDroppings::Update(dt, ui && ui->currentMode == 1 && !ui->pipBoyMode && !ConfigMenu::IsOpen() && !ConsoleIsOpen());
		CrashMarker::Update(dt);
		HorseStaminaRuntime::UpdateResting(dt, ui && ui->currentMode == 1 && !ConfigMenu::IsOpen() && !ConsoleIsOpen(), s_cfg, s_cfgGlobal.horseRecoverySounds);
		if (std::isfinite(projectileDt) && projectileDt > 0.0001f && ui && ui->currentMode == 1)
			ShipWeapons::Update(projectileDt);
		bool flightPresentationAllowed = MissileCameraAllowed();
		//a pilot's lamp, or the lamp of the craft the player rides in
		bool seatLight = PlayerSeat::Searchlit();
		Searchlight::Gate((flightPresentationAllowed || seatLight) && std::isfinite(dt) && dt > 0.0001f);
		if (!flightPresentationAllowed && UsesRotorcraftPresentation(s_playerSession.cfg))
			s_prevLightKey = RideControls::Held(RideControls::Action::Lights);
		if (!seatLight && (!s_playerSession.driving || !UsesRotorcraftPresentation(s_playerSession.cfg))) Searchlight::Reset();
		MissileCamera::Update(s_playerSession.vehRefID, projectileDt, flightPresentationAllowed);
		ThermalView::UpdateAudio(((RidePresentationAllowed() && s_playerSession.cfg.thermalSight) || PlayerSeat::ThermalFitted())
				&& std::isfinite(dt) && dt > 0.0001f,
			TimeGlobal::Get()->lastSecondsPassed);
		if (!std::isfinite(dt) || dt <= 0.0001f) {
			s_loadAudioFade.Pause();
			ParachuteHUD::Hide();
			WingsuitRuntime::HideHUD();
			//the pip-boy is drawn inside the frame the rain is painted over
			GlassRain::Hide();
			return;
		}
		performance.Next(HordePerformance::UpdatePhase::Impacts);
		PedestrianImpact::Update(dt);
		{
			BankScope player(&s_playerSession);
			TractorBeam::Update(dt);
			SaucerFx::Update(dt);
			Balloon::Update(dt);
			HangGlider::Update(dt);
			BoostFx::Update(dt);
		}
		PedestrianAvoidance::Update(dt);
		HorseMount::UpdateDeaths(dt);
		if (ui && ui->currentMode == 1 && !ConfigMenu::IsOpen() && !ConsoleIsOpen())
			HorseFalls::Update(dt);
		HorseMount::UpdateHits(dt);
		s_updateFrame++;
		performance.Next(HordePerformance::UpdatePhase::SupportDiagnostics);
		if (!s_playerSession.driving) SupportMeshWelding::Reset();
		if (!s_playerSession.driving || !s_playerSession.cfg.supportRide) {
			SupportContactDiagnostics::Reset();
			SupportHullFriction::Bind(0);
			SupportEnergyDiagnostics::Reset();
		}
		SupportContactDiagnostics::Update(s_updateFrame);
		SupportMeshWelding::Update();
		HkBisectSample("loop", ResolveVehicleRef());
		VehicleHooks::DrainAnimationGuard(DrivablesFrame());
		//audio-only tail for a post-drive fade, no physics runs outside UpdateDriving
		performance.Next(HordePerformance::UpdatePhase::Retirement);
		VehicleAudio::UpdateInactive(dt);
		VehicleRadio::UpdateInactive(dt);
		ProcessDeferredDisables(dt);
		ParkedHullDrainQueue();
		ParkedHullArmPending();
		ParkedPoseUpdate(dt);
		RideRequests::Update(dt);
		SpawnRetirement::Update(dt);
		HeapWatch::Update();
		//the slow clock is owned by the missile warning while a rotorcraft is flown, any other
		//frame drives it here so a window can always end, on foot, in a car or after a bail out
		if (!s_playerSession.driving || !IsVtolAircraft(s_playerSession.cfg) || IsHangGlider(s_playerSession.cfg))
			InboundSlow::Update(ShipWeapons::Inbound(0x14, nullptr, nullptr), false);
		WingsuitRuntime::Update(dt);
		UpdateParachute(dt);
		CompanionParachutes::Update(dt);
		if (WingsuitRuntime::Active()) WingsuitRuntime::UpdateHUD(dt);
		else UpdateParachuteHUD(dt);
		ProcessPendingDetonate();
		performance.Next(HordePerformance::UpdatePhase::Race);
		Racing::Update(dt);
		CarriedBoard::Update();
		BoardPlacement::Update();
		VehicleGarage::Update(dt);
		ScrapyardCrusher::Update(dt);
		VehicleAwards::Update(dt);
		AwardNotification::Update(dt, ui && ui->currentMode == 1 && !ui->pipBoyMode && !ConfigMenu::IsOpen() && !ConsoleIsOpen());
		RaceTravel::Update(dt);
		RaceConditions::Update();
		RaceFloodlights::Update(dt);
		RoadWetness::Update(dt);
		GlassRain::Update(s_cfgGlobal.glassRain && RidePresentationAllowed() && !MissileCamera::Active() && IsMotorized(s_playerSession.cfg)
				&& !HasExposedOccupants(s_playerSession.cfg),
			s_playerSession.dynamics.forward, dt);
		WheelSpray::Tick(dt);
		WetRoads::Update(dt);
		CompanionHold::Update(dt);
		if (ui && ui->currentMode == 1) ArenaVehicleAccess::Update();
		performance.Next(HordePerformance::UpdatePhase::Horde);
		HordeChallenge::Update(dt);
		//a race is timed by the same trace a horde run is
		HordePerformance::Watch(Racing::Active());
		Horde::Update(dt);
		performance.Next(HordePerformance::UpdatePhase::Crowd);
		RaceCrowd::Update(dt);
		PresentationFeed::Update(dt, ui);
		performance.Next(HordePerformance::UpdatePhase::Population);
		MountedTravellers::Update(dt);
		if (ui && ui->currentMode == 1 && !ConfigMenu::IsOpen() && !ConsoleIsOpen()) RiderJourneys::Update(dt);
		{
			//the state quest is written before the director reads it, so a condition never sees a ride already left
			DriveState::Sample state;
			if (s_playerSession.driving && s_playerSession.vehRefID) {
				const Config& cfg = s_playerSession.cfg;
				state.kind = IsVtolAircraft(cfg) || cfg.fixedWing ? DriveState::kAir
					: cfg.boat                                    ? DriveState::kWater
					: cfg.livingMount                             ? DriveState::kMount
																  : DriveState::kGround;
				state.rideID = s_playerSession.vehRefID;
				state.airborne = s_airborne;
				state.altitude = s_playerSession.flight.supportContactValid && std::isfinite(s_playerSession.flight.supportGap)
					? s_playerSession.flight.supportGap
					: 0;
				state.speed = s_playerSession.planarMotion.speed;
			}
			DriveState::Update(state, dt);
		}
		if (!Racing::Active()) {
			Traffic::Update(dt);
			Encounters::Update(dt);
			InsaneMode::Update(dt);
		}
		RideAssault::Drain();
		RiderBrain::Update(dt);
		RideCrews::Update(dt);
		CompanionMounts::Update(dt);
		if (s_mountSettle > 0) s_mountSettle -= dt;
		if (s_impactShakeTime > 0) {
			s_impactShakeTime -= dt;
			if (s_impactShakeTime < 0) s_impactShakeTime = 0;
		}
		performance.Next(HordePerformance::UpdatePhase::Transitions);
		RideTransition::PollReadiness(s_cur->transition);
		RideTransition::Update(s_cur->transition, dt);
		HorseTethers::Update(dt, CurrentSceneQueryContext());
		HorseTetherRest::Update(dt > 0 ? dt : 0);
		//the ai bank's rollover recovery pumps here without the screen fade, the player
		//pump above only ever advances the player bank's machine
		for (UInt32 ai = 0; ai < kMaxAiSessions; ai++) {
			if (s_aiSessions[ai].transition.phase != 3) continue;
			BankScope scope(&s_aiSessions[ai]);
			RideTransition::UpdateAiRecovery(s_cur->transition, dt);
		}
		UpdateUnoccupiedCoast(dt);
		VehicleWaterRuntime::UpdateTracked(dt, {AnySessionDriving, ProfileForVehicle, VehicleCurrentHealth, [](TESObjectREFR* veh, float damage, bool fire) {
													DamageVehicle(veh, damage, fire);
												},
												   HulkSwap});
		performance.Next(HordePerformance::UpdatePhase::Damage);
		//discovery for the scan: the crosshair only sees what the player inspects on
		//foot, the live ring holds every registered vehicle the engine actually moves
		for (int i = 0; i < 16; i++) NoteSeenVehicle(s_liveVehicles[i]);
		ParkedDiscovery::Update(dt);
		DamageVisuals::UpdatePendingFlames();
		WreckPhysics::Update(dt);
		BonnetDebris::Update(dt);
		RoadsideSigns::Update(dt);
		Bumpers::Update();
		BumperContacts::Update();
		PlaneDamage::Update();
		Boots::Update(dt);
		BootAccess::Update(dt);
		RearLights::Update();
		UpdateDetachedDoorProps(dt);
		ProcessDeflateJobs(dt);
		PuncturedTyre::UpdateParked(dt);
		ExitClearance::Update(dt, s_playerSession.driving);
		VehicleHooks::CheckIntegrity();

		static float s_reconcileTimer = 10.0f; //first pass soon after load
		s_reconcileTimer += dt;
		if (s_reconcileTimer >= 12.0f) {
			s_reconcileTimer = 0;
			ParkedHullReconcile();
		}

		performance.Next(HordePerformance::UpdatePhase::Attachments);
		Rotorcraft::Update(dt);
		HoverBikeFx::Update(dt);
		HotPipe::Update(dt);
		FlightShadow::UpdateAll(dt);
		Trailer::Update(dt);
#if DRIVABLES_RAIL
		TrainRuntime::Update(dt);
#endif
		CargoPiles::Update(dt);
		performance.Next(HordePerformance::UpdatePhase::Hull);
		OneBody::Update(dt);
		APCRearRamp::Update(dt);
		WorldDistribution::UpdateRecovery(dt);
		if (!s_playerSession.driving || !s_playerSession.cfg.industrialMachine) BucketLoader::Update(TimeGlobal::Get()->secondsPassed);
		performance.Next(HordePerformance::UpdatePhase::Combat);
		CombatSurrogateSweep(dt);
		performance.Next(HordePerformance::UpdatePhase::Destruction);
		constexpr UInt32 kDestroyedHullBatch = 64;
		UInt32 destroyedHulls[kDestroyedHullBatch];
		UInt32 destroyedCount = OneBody::TakeDestroyedHulls(
			destroyedHulls, kDestroyedHullBatch);
		for (UInt32 i = 0; i < destroyedCount; i++) {
			TESForm* form = LookupForm(destroyedHulls[i]);
			if (form && form->typeID == kFormType_TESObjectREFR)
				HulkSwap((TESObjectREFR*)form);
		}
		VehicleFlames::Update(dt);
		ParkedKickFx::Update(dt);

		performance.Next(HordePerformance::UpdatePhase::AiDriving);
		LaneRuntime::BeginFrame(dt);
		TrafficYield::Tick(dt);
		//ai session passes run first and headless, the player pass follows and owns
		//presentation, so any shared write an ai pass makes is overwritten by the player
		for (UInt32 ai = 0; ai < kMaxAiSessions; ai++) {
			if (!s_aiSessions[ai].driving) continue;
			BankScope scope(&s_aiSessions[ai]);
			UpdateDriving(dt);
			//the pass may have ended the ride, only a live chase fires
			if (s_aiDriving && s_cur->navigation.chaseTargetID) {
				TESForm* tf = LookupForm(s_cur->navigation.chaseTargetID);
				TESObjectREFR* target = tf && (tf->IsActor() || tf->typeID == kFormType_TESObjectREFR)
					? (TESObjectREFR*)tf
					: nullptr;
				DriveBy::UpdateForSession(ResolveVehicleRef(),
					s_aiNpc.RefID() ? s_aiNpc.Resolve() : nullptr, target, dt);
			}
			//the pass may have ended the ride, its seated passengers fire only from a live one
			if (s_cur->driving && s_aiDriving)
				SeatFire::UpdateForSession(ResolveVehicleRef(), s_aiNpc.RefID() ? s_aiNpc.Resolve() : nullptr, dt);
		}
		AiRiderThrow::Flush();
		RideMischief::Update(dt);
		SeatBodyRelease::Update(dt);
		PlayerSeat::Update(dt);
		RouteRecorder::Update();

		performance.Next(HordePerformance::UpdatePhase::PlayerDriving);
		if (!s_driving) {
			DrivingFov::EndRide(PlayerCharacter::GetSingleton());
			HideDashboard();
			if (s_cameraTransition.controlsHeld) {
				PlayerCharacter* transitionPC = PlayerCharacter::GetSingleton();
				if (transitionPC) SetPlayerTransitionCulled(transitionPC, true);
			}
			if (s_uncullFrames) {
				s_uncullFrames--;
				PlayerCharacter* upc = PlayerCharacter::GetSingleton();
				if (*((UInt8*)upc + 0x64C))
					SetPlayerCulled(upc, false);
			}
			if (s_povRestoreFrames) {
				s_povRestoreFrames--;
				if (!s_povRestoreFrames) {
					PlayerCharacter* rpc = PlayerCharacter::GetSingleton();
					rpc->ToggleFirstPerson(true);
					*(float*)0x11E0768 = 0; //camera distance, stays at chase value otherwise
					*(float*)0x11E07DC = 0;
					//0x951a10 skips the handover if only the first-person node is visible
					if (s_cameraTransition.controlsHeld) SetPlayerTransitionCulled(rpc, true);
					Log("sim: pov restored to 1st, fov %.1f", *(float*)((UInt8*)rpc + 0x670));
				}
			}
			TESObjectREFR* xref = GetCrosshairRef();
			bool livingMount = xref && IsLivingMountActor(xref);
			if (livingMount && (LivingMountStartStateSupported((Actor*)xref) || HorseIsTethered((Actor*)xref))) {
				Config* profile = ProfileForVehicle(xref);
				if (LivingMountHostile((Actor*)xref)) ClearActivatePrompt(xref);
				else if (profile) EnsureActivatePromptFor(xref, *profile);
			}
			bool parkedVehicle = xref && !livingMount && IsRegisteredVehicleActor(xref);
			if (parkedVehicle) {
				NoteSeenVehicle(xref->refID);
				if (((Actor*)xref)->GetDead()) HulkSwap((Actor*)xref);
				else {
					SetVehicleLifeState((Actor*)xref, Actor::kLifeState_Restrained);
					PacifyVehicle((Actor*)xref);
					EnsureActivatePrompt(xref);
					xref->flags |= 0x400; //persistent, cell resets leave it alone
					FreezeAllSequences((Actor*)xref);
				}
			}
#if DRIVABLES_BUILD_MODE != 2
			bool spawnKey = KeyHeld(s_cfg.keySpawn);
			if (spawnKey && !s_prevSpawnKey && s_cfg.debugSpawnRefID) {
				TESForm* form = LookupForm(s_cfg.debugSpawnRefID);
				TESObjectREFR* refr = (form && form->IsActor()) ? (TESObjectREFR*)form : nullptr;
				if (refr) {
					MoveToRef(refr, PlayerCharacter::GetSingleton(), 150.0f, 150.0f, 20.0f);
					Log("debug spawned vehicle at player");
				}
			}
			s_prevSpawnKey = spawnKey;
#endif
			UpdateOneBodyPrompt(xref);
			if (xref && HorseTethers::IsPost(xref)) {
				Actor* hitchHorse = nullptr;
				if (HorseLead::Active()) hitchHorse = ResolveWhistleHorse(HorseLead::HorseRefID());
				else {
					UInt32 ids[2] = {HorseFollowRefID(), HorseOwnership::ActiveHorseRefID()};
					for (UInt32 id : ids) {
						Actor* h = id ? ResolveWhistleHorse(id) : nullptr;
						if (!h || h->IsDeleted() || h->GetDead() || LivingMountHostile(h)
							|| AnySessionDriving(id) || HorseIsTethered(h)
							|| !xref->parentCell || !h->parentCell
							|| xref->parentCell->IsInterior() || h->parentCell->IsInterior()
							|| h->parentCell->worldSpace != xref->parentCell->worldSpace)
							continue;
						float dx = h->position.x - xref->position.x;
						float dy = h->position.y - xref->position.y;
						float dz = h->position.z - xref->position.z;
						if (dx * dx + dy * dy + dz * dz <= 384.0f * 384.0f) {
							hitchHorse = h;
							break;
						}
					}
				}
				if (hitchHorse) UpdateHitchingPostPrompt(xref, HorseOwnership::DisplayName(hitchHorse));
			}
			CowboyLasso::UpdateCrosshairPrompt(xref);
			BootAccess::Prompt(xref);
			UpdateRobProximity(xref);
			ShoveOffBike::AfterRide(dt);
			RideTheft::Update(dt);
			//parked presentation runs after the transition and can restore the exit door pose
			if (s_mountPhase == 2 && s_cameraTransition.active && !RideTransition::OwnsDoors(s_cur->transition))
				RideTransition::ApplyDoorPose(s_cur->transition, DoorAnimation::OpenFraction(s_mountTimer, s_cameraTransition.duration));
			DamageVisuals::UpdateEngines(dt, s_updateFrame);
			return;
		}
		UpdateDriving(dt);
		//the player's ride carries its seated companions' fire, the player's own guns are untouched
		if (s_driving) SeatFire::UpdateForSession(ResolveVehicleRef(), PlayerCharacter::GetSingleton(), dt);
		performance.Next(HordePerformance::UpdatePhase::Finish);
		HorseGateTransit::Finish();
		HopperGateTransit::Finish();
		if (RideTransition::CompleteCarExit(s_cur->transition)) return;
		DamageVisuals::UpdateEngines(dt, s_updateFrame);
		HkBisectSample("loop-end", ResolveVehicleRef());
	}

	void OnHitEvent(void* parameters)
	{
		if (!parameters) return;
		void** args = (void**)parameters;
		TESObjectREFR* victim = EventReference(args[0]);
		TESObjectREFR* attacker = EventReference(args[1]);
		static UInt32 s_strayAttackers = 0;
		if (!attacker && args[1] && s_strayAttackers < 20) {
			s_strayAttackers++;
			Log("onhit: attacker %p is no reference, first word %08X, victim %08X", args[1], *(UInt32*)args[1],
				victim ? victim->refID : 0);
		}
		UInt32 attackerID = attacker ? attacker->refID : 0;
		//a hit nobody dealt, a fall or a hard landing, puts no ride under fire
		if (victim && victim->IsActor() && attackerID && attackerID != victim->refID) TrafficEvents::QueueHit(victim->refID);
		if (victim && victim->IsActor() && IsRegisteredVehicleActor(victim)) RideAssault::Queue(victim->refID, attackerID);
		if (!victim || !victim->IsActor() || victim->IsDeleted() || !victim->baseForm
			|| victim->baseForm->typeID != kFormType_TESCreature
			|| !IsLivingMountActor(victim)
			|| ((Actor*)victim)->GetDead())
			return;
		InterruptHorsePetting(victim->refID);
		HorseLead::Interrupt(victim->refID, "hit");
		if (!HorseFriendlyFire::PreserveWait((Actor*)victim, attacker))
			ReleaseHorseWaitForThreat(victim->refID);
		if (!AdmitHorsePain(victim->refID, GetTickCount())) return;
		Config* profile = ProfileForVehicle(victim);
		if (!profile || !profile->mountGhoul) HorseReactions::Frighten(victim->refID, .7f);
		HorseVoice::Reserve(victim->refID, HorseVoice::Pain, 1.2f);
		HorseMount::QueueHit(victim->refID, attackerID);
		PlayCreatureSound(victim, kCreatureSound_Hit, true, true);
	}

	void OnDeathEvent(void* parameters)
	{
		if (!parameters) return;
		void** args = (void**)parameters;
		TESObjectREFR* victim = EventReference(args[0]);
		if (!victim || !victim->IsActor() || victim->IsDeleted() || !victim->baseForm
			|| victim->baseForm->typeID != kFormType_TESCreature
			|| !IsLivingMountActor(victim))
			return;
		UInt32 refID = victim->refID;
		WildHorses::Died(refID);
		if (HorseWhistleRefID() == refID)
			ClearHorseWhistle(false, "death");
		if (HorseFollowRefID() == refID)
			ClearHorseFollowPackage(false, "death");
		EraseHorseWait(refID, false);
		ForgetPendingHorseActivation(refID);
		InterruptHorsePetting(refID);
		HorseLead::Interrupt(refID, "death");
		HorseOwnership::OnHorseDeath(refID);
		HorseStaminaRuntime::Forget(refID);
		HorseMount::QueueDeath(refID);
	}

	void OnStartCombatEvent(void* parameters)
	{
		if (!parameters) return;
		void** args = (void**)parameters;
		TESObjectREFR* source = EventReference(args[0]);
		if (source && IsLivingMountActor(source))
			ReleaseHorseWaitForThreat(source->refID);
		BankScope player(&s_playerSession);
		if (!s_driving || s_combatProxyReleasing || (HasExposedRider(s_cfg) && !s_cfg.livingMount)) return;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || !source || args[1] != pc) return;
		QueueCombatProxy(source->refID, kCombatProxy_Event);
	}

	void OnWorldReset(bool loadingSave)
	{
		if (loadingSave) {
			OneBody::BeginLoad();
			KitFits::BeginLoad();
			BootAccess::BeginLoad();
			WorldSupplies::BeginLoad();
			HorseLead::BeginLoad();
			CowboyLasso::BeginLoad();
		} else {
			OneBody::OnPostLoad(true);
			KitFits::OnPostLoad(true);
			BootAccess::OnPostLoad(true);
			WorldSupplies::OnPostLoad(true);
			HorseLead::OnPostLoad(true);
			CowboyLasso::OnPostLoad(true);
		}
		HorseExitAnchor::Cancel();
		DrivingFov::EndRide(PlayerCharacter::GetSingleton());
		++s_playerRideGeneration;
		HorseTravel::Reset();
		HorseObstacleRuntime::Reset();
		HorseImpactAudio::Reset();
		RiderJourneys::Reset();
		PatrolRoads::Reset();
		JourneyPackages::Reset(JourneyPackages::Pool::Walk);
		LaneRuntime::Reset();
		RoadObstacles::Reset();
		TrafficDraw::Reset();
		Tracks::Reset();
		TrackBeltSupport::Reset();
		TrafficYield::Reset();
		SupportContactDiagnostics::Reset();
		SupportMeshWelding::Reset();
		SupportHullFriction::Bind(0);
		SupportEnergyDiagnostics::Reset();
		TrackedRollTrace::Reset();
		HorseGateTransit::Reset("world reset");
		HopperGateTransit::Reset("world reset");
		RideControls::CancelCameraInput();
		++s_cycleAPGeneration;
		HorseInertia::ClearAll();
		HorseHoofContact::Reset("world reset");
		RestoreDriverSway();
		RestoreCompanionSway();
		Boarding::Reset();
		MountInput::Reset();
		MountDialogue::SetRideLoop(0);
		HorseAnimTrace::Reset(loadingSave ? "load reset" : "world reset");
		VehicleHorn::Silence();
		Siren::Reset();
		Repulsor::Reset();
		StartupTrace::End(loadingSave ? "load reset" : "world reset");
		StartupTrace::ClearBackfires();
		s_loadAudioFade.Begin(false);
		DrivingMap::Reset();
		PedestrianImpact::Reset();
		TractorBeam::Reset();
		SaucerFx::Reset();
		Balloon::Reset();
		HangGlider::Reset();
		BoostFx::Reset();
		FlatTyreFeel::Release();
		ExitClearance::Reset();
		PedestrianAvoidance::Reset();
		RoadsideMailbox::Reset();
		RoadsideSigns::Reset();
		ResetRoadsideDisables();
		LooseBodies::Reset();
		s_playerSession.recovery = RecoveryPolicy::State();
		s_playerSession.contacts.recoveryGroundFrame = 0;
		s_playerSession.recoveryNearGround = s_playerSession.recoveryNoFloor = false;
		s_playerSession.recoveryProbeTimer = 0;
		VehicleDirt::Reset();
		HungParts::Reset();
		ProjectileImpactHooks::InvalidateWorld();
		HoodDamage::ResetLatches();
		Searchlight::Reset();
		Racing::OnWorldReset(loadingSave);
		RaceTravel::Reset();
		RaceConditions::Reset();
		RoadWetness::Reset();
		WheelSpray::Reset();
		WetRoads::Reset();
		RaceFloodlights::Reset();
		GlassRain::Reset();
		CompanionHold::Reset();
		HordeChallenge::Reset();
		Horde::Reset();
		RaceCrowd::Clear();
		OrganicHits::Reset();
		CompanionMounts::OnWorldReset();
		PrepareCombatSurrogateReset(loadingSave);
		StopMissileFlights();
		ShipWeapons::Reset("world-reset");
		TankFlameStream::Reset();
		ResetHorseWhistle();
		ResetHorseCommandRuntime();
		ClearSavedHorsePetting();
		HorseGunfire::Reset();
		StopHorsePetting(false, "world-reset");
		HorseLead::OnWorldReset();
		CowboyLasso::OnWorldReset();
		ResetHorsePetIdleStop();
		HorseAppearance::OnWorldReset(loadingSave);
		HorseOwnership::OnWorldReset(loadingSave);
		WildHorses::OnWorldReset(loadingSave);
		VehicleAccess::OnWorldReset(loadingSave);
		VehicleGarage::OnWorldReset(loadingSave);
		ScrapyardCrusher::Reset();
		if (!loadingSave) ScrapyardCrusherTally::Clear();
		CarriedBoard::OnWorldReset(loadingSave);
		VehicleAwards::OnWorldReset(loadingSave);
		WorldDistribution::OnWorldReset(loadingSave);
		IndustrialDiscovery::OnWorldReset(loadingSave);
		BucketLoader::OnWorldReset(loadingSave);
		IndustrialControls::Reset();
		RaceRewards::OnWorldReset(loadingSave);
		TrafficGates::OnWorldReset(loadingSave);
		HuntSquads::OnWorldReset(loadingSave);
		WorldSites::OnWorldReset(loadingSave);
		ArenaVehicleAccess::OnWorldReset(loadingSave);
		HorseMount::ResetDeaths();
		HorseFalls::OnWorldReset(loadingSave);
		HorseStaminaRuntime::Reset();
		HorseStaminaRuntime::HideHUD();
		HorseTethers::OnWorldReset(loadingSave);
		HorseTetherRest::Reset();
		s_mountedCareHoldPending = false;
		s_mountedCareKeyPrev = false;
		BoardPickup::Reset();
		RideControls::ResetSkateboardPress();
		BoardPlacement::Reset();
		VehicleIntroduction::Cancel();
		ClearVehicleServiceSession("world-reset");
		DrivingPause::CancelTravel();
		HornReactions::Reset();
		//a load or an exit to the menu ends a drive without a despawn call, and PreLoadGame
		//still has a live world to detach from
		EndCompanionRide(false);
		PlayerSeat::OnWorldReset();
		RouteRecorder::Reset();
		SeatedCorpse::Reset();
		SeatOccupancy::OnWorldReset();
		RideCrews::Reset();
		MountProxyPair::Reset();
		MountShots::Reset();
		SealedCab::Reset();
		SeatBodyRelease::Clear();
		WingsuitRuntime::Reset();
		ResetParachute();
		VehicleRadio::Reset();
		CamTrim::EndDrive();
		FlightShadow::Reset();
		DrivingCameraClearance::HorseExit(0);
		DrivingCameraClearance::Reset();
		Rotorcraft::Reset();
		HoverBikeFx::Reset();
		HotPipe::Reset();
		Kickstart::Reset();
		MotorcycleWhip::Reset();
		DeckGrindRuntime::Reset();
		DeckSpinRuntime::Reset();
		DeckGrabRuntime::Reset();
		Plane::Reset();
		PlaneDamage::Reset();
		APCRearRamp::Reset();
		GrassShield::Reset();
		NativeTravellerFollow::Reset();
		MountedTravellers::Reset();
		Traffic::OnWorldReset();
		InsaneMode::OnWorldReset(loadingSave);
		RideMischief::OnWorldReset();
		RideAssault::Clear();
		Encounters::OnWorldReset();
		DriveState::OnPostLoad();
		RiderBrain::OnWorldReset();
		DriveBy::Reset();
		SeatFire::Reset();
		DamageVisuals::ResetEngines();
		VehicleWaterRuntime::Reset();
		ClearUnoccupiedCoasts();
		ClearDetachedDoorProps();
		{
			BankScope player(&s_playerSession);
			if (HasMountedHeadlights() || s_lightsOn) SetHeadlights(nullptr, false);
			ClearMountedHeadlights();
			s_headlightAutoTimer = 0;
			s_headlightManualOverride = false;
		}
		OneBody::Reset();
		RestingVehicle::Reset();
		ResetDriveByFire();
		Trailer::Reset();
		WorldSupplies::Reset();
		s_tyrePopped = 0;
		s_tyreLeak = 0;
		s_tyreVisualBase.clear();
		PuncturedTyre::ResetParked();
		//tyre state is not serialized, a load resets flats, but the node writes survive in
		//the scene graph, keep the refIDs queued for one restore pass after the load
		UInt32 flatRefs[16];
		UInt32 flatCount = 0;
		for (auto& e : s_tyreStateMap)
			if (e.second && flatCount < 16) flatRefs[flatCount++] = e.first;
		UInt32 glassRefs[16];
		UInt32 glassCount = GlassDamage::Clear(glassRefs, 16);
		ClearLampDamage();
		UInt32 hoodRefs[16];
		UInt32 hoodCount = HoodDamage::Clear(hoodRefs, 16);
		UInt32 doorRefs[16];
		UInt32 doorCount = ClearDoorDamage(doorRefs, 16);
		s_tyreStateMap.clear();
		s_tyreLeakMap.clear();
		for (UInt32 ai = 0; ai < kMaxAiSessions; ai++) {
			if (!s_aiSessions[ai].driving && !s_aiSessions[ai].driveActive) continue;
			//the scene is being rebuilt, drop the ai session without a teardown pass,
			//the listener slot must free while the bank still names its proxy
			BankScope scope(&s_aiSessions[ai]);
			HkDropContactListener();
			StopBankLoops();
			s_aiNpc.ReleaseProtection("world-reset");
			if (HasMountedHeadlights() || s_lightsOn) SetHeadlights(nullptr, false);
			ClearMountedHeadlights();
			s_headlightAutoTimer = 0;
			AiRideEnd::RestoreMountLifeState();
			s_aiDriving = false;
			s_driving = false;
			s_driveActive = false;
			s_vehRefID = 0;
			s_cur->planarMotion.speed = 0;
			if (s_mountPhase == 5) RideTransition::SuspendApproach();
			s_cur->navigation.route = AiSteering::State();
			s_cur->navigation.pursuit = AiSteering::PursuitState();
			s_cur->navigation.chaseTargetID = 0;
			s_aiNpc.Reset();
			s_cur->audio.bankGain = 1.0f;
			s_chaseDriverSpawnedID = 0;
			s_cur->rootMotionDriverRefID = 0;
			s_tyrePopped = 0;
			s_tyreLeak = 0;
			s_hkLive = false;
			s_hkFollowLive = false;
			s_hkProxyID = 0;
			s_hkFollowID = 0;
			s_hkBody = nullptr;
			s_hkWorldObj = nullptr;
			s_hkRoot = nullptr;
			s_hkRef = nullptr;
			Log("ai: session %u dropped on load", ai);
		}
		ClearAiRootMotionDrivers();
		HorseMount::AiEndAll();
		SpawnRetirement::Reset(loadingSave);
		RideRequests::ClearPending();
		RideEvents::ClearEnds();
		RideEvents::ClearVehicles();
		//refIDs survive the reset and the scan revalidates them: a same-area reload
		//keeps existing 3d so Load3D never refires, and an unmoved vehicle would
		//otherwise drop out of discovery forever
		ParkedDiscovery::ResetApplied();
		ProjectileImpactHooks::ResetImpactLogs();
		s_tyreDbgDump = 0;
		GlassDamage::ResetLogs();
		for (UInt32 i = 0; i < flatCount; i++) ParkedDiscovery::MarkFlatsDirty(flatRefs[i]);
		for (UInt32 i = 0; i < glassCount; i++) NoteSeenVehicle(glassRefs[i]);
		for (UInt32 i = 0; i < hoodCount; i++) NoteSeenVehicle(hoodRefs[i]);
		for (UInt32 i = 0; i < doorCount; i++) NoteSeenVehicle(doorRefs[i]);
		SceneQueries::Reset();
		if (s_bailoutCoastPending.active) HkDespawnProxy();
		else HkDropContactListener();
		HkResetBipedContacts();
		s_pendingDetonateRefID = 0;
		s_bailoutCoastPending = BailoutCoastPending();
		StopEngineLoop(s_cur == &s_playerSession
				? PlayerPresentation::Owner::Player
				: PlayerPresentation::Owner::Other);
		s_parkedMotion.clear();
		ResetParkedPoseRecovery();
		ResetParkedHoldFight();
		ParkedPoseReset();
		//the hulls belong to the world being torn down, and the refs must not outlive it
		ParkedHullDropAll();
		RestoreDrivingHUD();
		bool cameraControlsHeld = s_cameraTransition.controlsHeld;
		bool cameraPlayerHidden = s_mountPhase == 1 || cameraControlsHeld;
		PlayerCharacter* cameraPC = PlayerCharacter::GetSingleton();
		if (cameraControlsHeld && cameraPC) {
			SetPlayerControlFlags(cameraPC, cameraPC->pcControlFlags & ~(kDrivingControlMask & ~s_savedControlFlags));
			SetCrosshairVisible(true);
		}
		s_cameraTransition = CameraTransitionState();
		s_lastCameraValid = false;
		s_impactBailoutPending = false;
		s_balanceBailoutPending = false;
		s_riderBalance = VehicleBailout::BalanceLossState();
		DrivingCameraMotion::ResetDirector();
		ReleaseSlowmo();
		DamageVisuals::StopAllSmoke();
		VehicleFlames::Reset();
		ParkedKickFx::Reset();
		ResetRobPrompts();
		ShoveOffBike::Reset();
		RideTransition::ResetRequest();
		RiddenHull::Reset();
		RideTheft::Reset();
		for (UInt32 i = 0; i < kMaxAiSessions; i++) SetAiRiderActive(i, false);
		DamageVisuals::ResetPendingFlames();
		WreckPhysics::Reset();
		BonnetDebris::Reset();
		RunOverPush::Reset();
		Bumpers::Reset();
		Boots::Reset();
		BootAccess::Reset();
		RearLights::Reset();
		MotorcycleParking::Reset();
		ResetCombatSurrogate();
		ThermalView::Off("world reset");
		s_combatProxyCount = 0;
		s_combatProxyDropped = 0;
		s_combatProxyTimer = 0;
		s_combatProxyFirstScan = false;
		s_combatProxyReleasing = false;
		PlayerRidePersistence::Clear();
		RideTransition::ResetForWorld(s_cur->transition);
		TileFloat(HudTileChild(HudRootTile(), "vehMountSCR"), "alpha", 0);
		MountSuspension::InvalidateScene(s_cur->mountSuspension); //3d is torn down here; a recycled root must not match
		HideDashboard(); //hide the cluster before clearing its log state on load
		DashboardRuntime::ResetLog();
		ResetClusterState();
		s_uncullFrames = cameraPlayerHidden ? 5 : 0;
		if (cameraPlayerHidden && cameraPC)
			SetPlayerTransitionCulled(cameraPC, false);
		s_povRestoreFrames = 0;
		ResetSkidMarks();
		if (s_driving) {
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			bool livingMount = s_cfg.livingMount != 0;
			if (livingMount) HorseMount::End(pc);
			if (pc) PlayerPresentation::RestoreRider(PlayerPresentation::Owner::Player, pc, VehicleCamera::kWorldReset);
			if (Actor* veh = ResolveVehicle()) {
				if (livingMount && !veh->GetDead()
					&& s_curAnimGroup != LivingMount::kIdleGroup)
					PresentLivingMountAnim(veh, LivingMount::kIdleGroup);
				if (livingMount) s_curAnimGroup = 0xFF;
				if (livingMount) ClearLivingMountMoveMode(veh);
				if (livingMount && !veh->GetDead() && s_livingMountLifeStateSaved)
					SetVehicleLifeState(veh, s_livingMountSavedLifeState);
				else if (!livingMount)
					SetVehicleLifeState(veh, Actor::kLifeState_Restrained);
			}
			s_pendingStopRefID = livingMount ? 0 : s_vehRefID;
			s_driving = false;
			s_driveActive = false;
			s_vehRefID = 0;
			s_cur->planarMotion.speed = 0;
			s_moveWX = s_moveWY = 0;
			s_livingMountLifeStateSaved = false;
			s_livingMountSavedLifeState = 0;
			//a reloaded onebody hull keeps its 0xFF id, a stale proxy claim would
			//starve it of springs and publish for the whole session
			s_playerSession.hkProxyID = 0;
			s_playerSession.hkFollowID = 0;
			Log("world reset while driving, state cleared");
		} else if (MountedPlayerController::Owned())
			MountedPlayerController::Restore(PlayerCharacter::GetSingleton(), "world-reset-orphan");
		s_playerSession.hkLive = false;
		s_playerSession.hkFollowLive = false;
		s_playerSession.hkProxyID = 0;
		s_playerSession.hkFollowID = 0;
		s_playerSession.hkBody = nullptr;
		s_playerSession.hkWorldObj = nullptr;
		s_playerSession.hkRoot = nullptr;
		s_playerSession.hkRef = nullptr;
		//release cell scenes after the ride banks and contact listeners have let go.
		RaceRoad::End();
	}

	void SerSave(NVSESerializationInterface* ser)
	{
		DrivingFov::Save(ser);
		HorseInertia::RestoreAll();
		RestoreDriverSway();
		RestoreCompanionSway();
		Boarding::Reset();
		CompanionMounts::Save(ser);
		CompanionParachutes::Save(ser);
		SaveCombatSurrogates(ser);
		HorseAppearance::Save(ser);
		HorseOwnership::Save(ser);
		WildHorses::Save(ser);
		HorseFalls::Save(ser);
		SaveHorsePetting(ser);
		HorseDroppings::Save(ser);
		VehicleAccess::Save(ser);
		VehicleGarage::Save(ser);
		CarriedBoard::Save(ser);
		VehicleAwards::Save(ser);
		WorldDistribution::Save(ser);
		IndustrialDiscovery::Save(ser);
		BucketLoader::Save(ser);
		RaceRewards::Save(ser);
		TrafficGates::Save(ser);
		HuntSquads::Save(ser);
		WorldSites::Save(ser);
		Traffic::Save(ser);
		TravellerLedger::Save(ser);
		JourneyLedger::Save(ser);
		ArenaVehicleAccess::Save(ser);
		HorseTethers::Save(ser);
		HitchingRails::Save(ser);
		WorldSupplies::Save(ser);
		Trailer::Save(ser);
#if DRIVABLES_RAIL
		TrainRuntime::Save(ser);
#endif
		//under the canonical lifecycle a driven vehicle's pose is superseded at mount and
		//recommitted only by a verified transition, saving mid-drive writes nothing for it
		if (s_driving && !s_cfg.livingMount)
			if (Actor* veh = ResolveVehicle()) {
				PoseShadowRecord(veh, "save");
				if (!CanonicalParkedEnabled())
					CaptureParkedPose(veh, s_hkProxyID != 0);
			}
		HullPersistence::Save(ser);
		RestingVehicle::Save(ser);
		Bumpers::Save(ser);
		Boots::Save(ser);
		BootAccess::Save(ser);
		KitFits::Save(ser);
		HorseLead::Save(ser);
		CowboyLasso::Save(ser);
		RearLights::Save(ser);
		VehicleDirt::Save(ser);
		SaveTyres(ser);
		MotorcycleParking::Save(ser);
		if (!VehiclePersistence::Save(ser)) return;
		SaveDoorDamage(ser);
		//a pose describing another cell would restore a phantom visual on load, drop those
		//here. a vehicle merely shoved off its pose keeps it: the parked pass owns that
		//case and either restores the vehicle or adopts the displacement out loud
		std::vector<UInt32> staleP;
		for (auto& kv : s_parkedPoses) {
			TESForm* pf = LookupForm(kv.first);
			if (!pf || !pf->IsActor()) continue;
			Actor* pv = (Actor*)pf;
			if (!pv->parentCell) continue;
			if (ParkedPoseBeyondEnvelope(pv->position, kv.second))
				staleP.push_back(kv.first);
		}
		for (UInt32 id : staleP) {
			s_parkedPoses.erase(id);
			Log("parked: pose for %08X dropped at save, beyond the parked envelope", id);
		}
		Showtime::Save(ser);
		RaceLapRecords::Save(ser);
		Records::Save(ser);
		if (ser->OpenRecord('DRVA', kParkedPoseRecordVersion)) {
			ser->WriteRecord32((UInt32)s_parkedPoses.size());
			for (auto& kv : s_parkedPoses) {
				const ParkedPose& pose = kv.second;
				ser->WriteRecord32(kv.first);
				ser->WriteRecordData(&pose.refPosition.x, sizeof(float) * 3);
				ser->WriteRecordData(&pose.refYaw, sizeof(float));
				ser->WriteRecordData(&pose.bodyRotation.x, sizeof(float) * 4);
				ser->WriteRecordData(&pose.leanRotation.cr[0][0], sizeof(float) * 9);
				ser->WriteRecordData(&pose.leanTranslation.x, sizeof(float) * 3);
				ser->WriteRecord8(pose.fromProxy ? 1 : 0);
			}
		}
		RideRequests::Save(ser);
		HopperGateTransit::Save(ser);
		if (s_driving && !s_aiDriving && s_vehRefID)
			PlayerRidePersistence::SaveDriving(ser, {s_vehRefID, CapturesPlayerInput(s_cfg) ? ExternalControlFlags() : s_savedControlFlags, s_was3rd, s_savedPlayerRotation});
		if (s_driving && !s_aiDriving && s_cfg.livingMount && s_vehRefID
			&& s_livingMountLifeStateSaved)
			PlayerRidePersistence::SaveLivingMount(ser,
				{s_vehRefID, s_livingMountSavedLifeState});
		Rotorcraft::Save(ser);
		Plane::Save(ser);
		PlaneDamage::Save(ser);
		APCRearRamp::Save(ser);
		Racing::Save(ser);
		RaceTravel::Save(ser);
		RaceConditions::Save(ser);
		CompanionHold::Save(ser);
		Dynamite::Save(ser);
		ScrapyardCrusherTally::Save(ser);
	}

	void SerLoad(NVSESerializationInterface* ser)
	{
		DrivingFov::ClearLoaded();
		HopperGateTransit::Reset("load begins");
		HorseInertia::ClearAll();
		HorseHoofContact::Reset("world reset");
		RestoreDriverSway();
		RestoreCompanionSway();
		Boarding::Reset();
		Bumpers::Reset();
		Boots::Reset();
		BootAccess::Reset();
		RearLights::Reset();
		VehicleDirt::Reset();
		MotorcycleParking::Reset();
		Rotorcraft::Reset();
		HoverBikeFx::Reset();
		HotPipe::Reset();
		Kickstart::Reset();
		MotorcycleWhip::Reset();
		DeckGrindRuntime::Reset();
		DeckSpinRuntime::Reset();
		DeckGrabRuntime::Reset();
		Plane::Reset();
		PlaneDamage::Reset();
		APCRearRamp::Reset();
		HorseAppearance::PrepareLoad();
		ClearSavedHorsePetting();
		HorseOwnership::PrepareLoad();
		WildHorses::PrepareLoad();
		HorseFalls::PrepareLoad();
		VehicleAccess::PrepareLoad();
		VehicleGarage::PrepareLoad();
		ScrapyardCrusherTally::Clear();
		CarriedBoard::PrepareLoad();
		VehicleAwards::PrepareLoad();
		WorldDistribution::PrepareLoad();
		IndustrialDiscovery::PrepareLoad();
		BucketLoader::PrepareLoad();
		IndustrialControls::Reset();
		RaceRewards::PrepareLoad();
		TrafficGates::PrepareLoad();
		HuntSquads::PrepareLoad();
		WorldSites::PrepareLoad();
		ArenaVehicleAccess::PrepareLoad();
		CompanionMounts::PrepareLoad();
		HorseTethers::PrepareLoad();
		HitchingRails::PrepareLoad();
		Trailer::PrepareLoad();
#if DRIVABLES_RAIL
		TrainRuntime::PrepareLoad();
#endif
		WorldSupplies::Reset();
		VehiclePersistence::Clear();
		s_tyreStateMap.clear();
		s_tyreLeakMap.clear();
		RideEvents::ClearVehicles();
		ClearDoorDamage();
		s_parkedPoses.clear();
		s_parkedMotion.clear();
		ResetParkedPoseRecovery();
		ParkedPoseReset();
		PlayerRidePersistence::Clear();
		RideRequests::ClearResumes();
		Showtime::Clear();
		RaceLapRecords::Clear();
		Records::Clear();
		Showroom::Release();
		bool tetherRecordSeen = false;
		UInt32 type, version, length;
		while (ser->GetNextRecordInfo(&type, &version, &length)) {
			if (type == 'DCMH') CompanionMounts::Load(ser, version, length);
			else if (type == DrivingFov::kRecordType) DrivingFov::Load(ser, version, length);
			else if (type == Showtime::kRecordType) Showtime::Load(ser, version, length);
			else if (type == RaceLapRecords::kRecordType) RaceLapRecords::Load(ser, version, length);
			else if (type == Records::kRecordType) Records::Load(ser, version, length);
			else if (type == Records::kVehicleRecordType) Records::LoadVehicles(ser, version, length);
			else if (type == Records::kLogRecordType) Records::LoadLogs(ser, version, length);
			else if (type == StuntXP::kRecordType) StuntXP::Load(ser, version, length);
			else if (type == 'DCPF') CompanionParachutes::Load(ser, version, length);
			else if (type == 'DRCT') LoadCombatSurrogates(ser, version, length);
			else if (type == VehicleAccessSavePolicy::kRecordType
				|| (type == 'DRVA' && VehicleAccess::IsLegacyRecord(ser, version, length)))
				VehicleAccess::Load(ser, version, length);
			else if (type == 'DWPL') WorldDistribution::Load(ser, version, length);
			else if (type == 'DIND') IndustrialDiscovery::Load(ser, version, length);
			else if (type == 'DBLP') BucketLoader::Load(ser, version, length);
			else if (type == 'WHRD') WildHorses::Load(ser, version, length);
			else if (type == RaceRewards::kRecordType) RaceRewards::Load(ser, version, length);
			else if (type == TrafficGates::kRecordType) TrafficGates::Load(ser, version, length);
			else if (type == HuntSquads::kRecordType) HuntSquads::Load(ser, version, length);
			else if (type == WorldSites::kRecordType) WorldSites::Load(ser, version, length);
			else if (type == TravellerLedger::kRecordType) TravellerLedger::Load(ser, version, length);
			else if (type == JourneyLedger::kRecordType) JourneyLedger::Load(ser, version, length);
			else if (type == TrafficLeftovers::kRecordType) TrafficLeftovers::Load(ser, version, length);
			else if (type == CarriedBoard::kRecordType) CarriedBoard::Load(ser, version, length);
			else if (type == VehicleGarage::kRecordType) VehicleGarage::Load(ser, version, length);
			else if (type == VehicleAwards::kRecordType) VehicleAwards::Load(ser, version, length);
			else if (type == ArenaVehicleAccess::kRecordType) ArenaVehicleAccess::Load(ser, version, length);
			else if (type == 'DROT') Rotorcraft::Load(ser, version, length);
			else if (type == 'DPLN') Plane::Load(ser, version, length);
			else if (type == 'DPDM') PlaneDamage::Load(ser, version, length);
			else if (type == 'DAPR') APCRearRamp::Load(ser, version, length);
			else if (type == 'DRRC') Racing::Load(ser, version, length);
			else if (type == 'DRPV') RaceParkedVehicles::Load(ser, version, length);
			else if (type == 'DRTV') RaceTravel::Load(ser, version, length);
			else if (type == 'DRWX') RaceConditions::Load(ser, version, length);
			else if (type == 'DRCH') CompanionHold::Load(ser, version, length);
			else if (type == 'DRDY') Dynamite::Load(ser, version, length);
			else if (type == 'DRCR') ScrapyardCrusherTally::Load(ser, version, length);
			else if (type == 'DRVO' || type == 'DRVH')
				HullPersistence::Load(ser, type, version, length);
			else if (type == 'DRST') RestingVehicle::Load(ser, version, length);
			else if (type == 'DRVB') Bumpers::Load(ser, version, length);
			else if (type == 'DRVK') Boots::Load(ser, version, length);
			else if (type == 'DRBB') BootAccess::Load(ser, version, length);
			else if (type == 'DRKF') KitFits::Load(ser, version, length);
			else if (type == 'DLOR') CowboyLasso::LoadReleases(ser, version, length);
			else if (type == 'DLHT') CowboyLasso::Load(ser, version, length);
			else if (type == 'DLRC') CowboyLasso::LoadCatch(ser, version, length);
			else if (type == 'DLHD') HorseLead::Load(ser, version, length);
			else if (type == 'DRVE') RearLights::Load(ser, version, length);
			else if (type == 'DRDU') VehicleDirt::Load(ser, version, length);
			else if (type == 'DRTY') LoadTyres(ser, version, length);
			else if (type == 'DMPS') MotorcycleParking::Load(ser, version, length);
			else if (type == 'DRVR') RideRequests::Load(ser, version);
			else if (type == 'DRVL') VehiclePersistence::LoadLocks(ser, length);
			else if (type == 'DRVP') VehiclePersistence::LoadFuel(ser, length, version);
			else if (type == 'DRVD') LoadDoorDamage(ser, version, length);
			else if (type == 'DRVA' && version == kParkedPoseRecordVersion && length >= sizeof(UInt32)) {
				UInt32 count = ser->ReadRecord32();
				UInt32 available = (length - sizeof(UInt32)) / kParkedPoseEntrySize;
				if (count > available || count > 4096) {
					Log("parked: rejected malformed pose record count %u length %u", count, length);
					continue;
				}
				UInt32 loaded = 0;
				for (UInt32 i = 0; i < count; i++) {
					UInt32 refID = ser->ReadRecord32();
					ParkedPose pose;
					ser->ReadRecordData(&pose.refPosition.x, sizeof(float) * 3);
					ser->ReadRecordData(&pose.refYaw, sizeof(float));
					ser->ReadRecordData(&pose.bodyRotation.x, sizeof(float) * 4);
					ser->ReadRecordData(&pose.leanRotation.cr[0][0], sizeof(float) * 9);
					ser->ReadRecordData(&pose.leanTranslation.x, sizeof(float) * 3);
					pose.fromProxy = ser->ReadRecord8() != 0;
					UInt32 resolved;
					if (ParkedPoseFinite(pose) && ser->ResolveRefID(refID, &resolved)) {
						s_parkedPoses[resolved] = pose;
						loaded++;
					}
				}
				Log("parked: loaded %u/%u saved poses", loaded, count);
			} else if (type == 'DRVA')
				Log("parked: ignored pose record version %u, rebuilding parked stances", version);
			else if (type == 'HGTR') HopperGateTransit::Load(ser, version, length);
			else if (type == 'DRVS')
				PlayerRidePersistence::Load(ser, type, version, length);
			else if (type == 'DRVQ') {
				if (tetherRecordSeen) {
					Log("tether: ignored duplicate state record");
					continue;
				}
				tetherRecordSeen = true;
				HorseTethers::LoadRecord(ser, version, length);
			} else if (type == 'DRVT') {
				if (!HorseAppearance::LoadRecord(ser, version, length))
					Log("horse tack: ignored state record version %u length %u", version, length);
			} else if (type == 'HCOA') HorseCoat::LoadRecord(ser, version, length);
			else if (type == 'DHRV') HitchingRails::Load(ser, version, length);
			else if (type == 'DWSP') WorldSupplies::Load(ser, version, length);
			else if (type == 'DTRL') Trailer::Load(ser, version, length);
#if DRIVABLES_RAIL
			else if (type == 'DTRN') TrainRuntime::Load(ser, version, length);
			else if (type == 'DTRX') TrainRuntime::LoadAux(ser, version, length);
#endif
			//saves before 'HDRP' filed droppings under the falls tag, the falls record's fixed size tells them apart
			else if (type == 'HDRP' || (type == 'HCRS' && !HorseFalls::IsCrashRecord(version, length)))
				HorseDroppings::Load(ser, version, length);
			else if (type == 'HCRP') {
				HorseCrap::LoadRecord(ser, version, length);
			} else if (type == 'HCRS') {
				HorseFalls::LoadRecord(ser, version, length);
			} else if (type == 'HPET' && version == 1 && length == 4) {
				LoadHorsePetting(ser);
			} else if (type == 'DRVN') {
				if (!HorseOwnership::LoadRecord(ser, version, length))
					Log("horse owner: ignored state record version %u length %u", version, length);
			} else if (type == 'DRVM')
				PlayerRidePersistence::Load(ser, type, version, length);
		}
	}

	void ClearPersist(bool loadingSave)
	{
		DrivingFov::ClearLoaded();
		ScrapyardCrusherTally::Clear();
		HopperGateTransit::Reset("clear persistence");
		HorseAppearance::ClearPersistent(loadingSave);
		HorseOwnership::ClearPersistent(loadingSave);
		WildHorses::ClearPersistent(loadingSave);
		HorseFalls::ClearPersistent(loadingSave);
		VehicleAccess::ClearPersistent(loadingSave);
		VehicleGarage::ClearPersistent(loadingSave);
		CarriedBoard::ClearPersistent(loadingSave);
		VehicleAwards::ClearPersistent(loadingSave);
		WorldDistribution::ClearPersistent(loadingSave);
		IndustrialDiscovery::ClearPersistent(loadingSave);
		BucketLoader::ClearPersistent(loadingSave);
		IndustrialControls::Reset();
		RaceRewards::ClearPersistent(loadingSave);
		TrafficGates::ClearPersistent(loadingSave);
		HuntSquads::ClearPersistent(loadingSave);
		WorldSites::ClearPersistent(loadingSave);
		ArenaVehicleAccess::ClearPersistent(loadingSave);
		HorseTethers::ClearPersistent(loadingSave);
		VehiclePersistence::Clear();
		s_tyreStateMap.clear();
		s_tyreLeakMap.clear();
		RideEvents::ClearVehicles();
		RideRequests::ClearResumes();
		ClearDoorDamage();
		s_parkedPoses.clear();
		s_parkedMotion.clear();
		ResetParkedPoseRecovery();
		ParkedPoseReset();
		PlayerRidePersistence::Clear();
		Showtime::Clear();
		RaceLapRecords::Clear();
		Records::Clear();
		Showroom::Release();
	}

	void OnReloadConfig()
	{
		Config mounted = s_cfg;
		bool deferMountedProfile = s_driving || AnyUnoccupiedCoast();
		VehicleProfiles::Clear();
		s_cfg = Config();
		LoadConfig();
		TrackBeltSupport::Reset();
		ConfigMenu::Init(s_cfgGlobal.keyConfigMenu, s_cfgGlobal.menuStickDeadzone);
		CamTrim::Reload();
		Racing::ReloadSettings();
#if DRIVABLES_RAIL
		RailNetwork::Reload();
		TrainRuntime::ApplySettings();
#endif
		HungParts::Reload();
		RoadWetness::LoadTuning();
		RaceFloodlights::LoadTuning();
		GlassRain::LoadTuning();
		WorldSupplies::Init(s_cfgGlobal);
		CoolantLoot::Init(s_cfgGlobal);
		Traffic::ReloadSettings();
		MountedTravellers::Reload();
		StuntCourse::Reload();
		CrushArena::Reload();
		DeckGrindRuntime::Reload();
		if (deferMountedProfile) {
			s_cfg = mounted;
			Config* profile = ProfileForVehicle(ApiResolveVehicle(GetPlayerVehicle()));
			const Config& loaded = profile ? *profile : s_cfgGlobal;
			RideKeyBindings::Apply(s_cfg, loaded);
			ApplyLivePresentationConfig(s_cfg, loaded);
			if (profile) ApplyLiveDamageConfig(s_cfg, *profile);
			DrivingHUD::Refresh(s_cfg);
		}
		//LoadRegistry stopped and cleared the player's profile audio, reselect and resume it for a mounted ride
		const Config& ride = s_playerSession.cfg;
		if (s_playerSession.driving && !s_playerSession.passiveMotion
			&& ride.profileAudio && ride.audioProfile[0]
			&& IsMotorized(ride) && !UsesRotorcraftPresentation(ride)) {
			if (VehicleAudio::Select(ride.audioProfile)
				&& s_playerSession.engineDemand.running
				&& !s_playerSession.audio.frame.dismountAudioStarted)
				VehicleAudio::Begin(ride.profileExhaust != 0, false, false);
		}
		Log("config reloaded%s; camera %u dashboard %u units %u horn scan %u",
			deferMountedProfile ? "; mounted handling deferred, keys and presentation applied live" : "",
			s_cfg.cameraMotion, s_cfg.roadDashboardMode, s_cfg.speedUnits, s_cfg.keyHorn);
	}

	void OnSaveGame()
	{
		RiderJourneys::BeforeSave();
		JourneyPackages::End(JourneyPackages::Pool::Walk);
		SeatNodeEpoch::Begin();
		HorseInertia::RestoreAll();
		RestoreDriverSway();
		RestoreCompanionSway();
		Boarding::Reset();
		HorseFalls::SetRidden(s_playerSession.driving && s_playerSession.cfg.livingMount
				? s_playerSession.vehRefID
				: 0);
		HorseCrap::Reset();
		RoadsideSigns::Reset();
		MissileCamera::Reset("save");
		CompanionMounts::BeforeSave();
		for (UInt32 ai = 0; ai < kMaxAiSessions; ai++) {
			BankScope scope(&s_aiSessions[ai]);
			NativeTravellerFollow::BeforeSave(ai);
			s_aiNpc.BeforeSave(s_aiDriving);
			if (s_aiDriving) AiRideEnd::LendMountLifeStateForSave();
		}
		ReleaseCompanionRideForSave();
		CompanionParachutes::Suspend();
		BonnetDebris::Reset();
		RunOverPush::Reset();
		ClearDetachedDoorProps();
	}

	void OnPostLoad(bool succeeded)
	{
		DrivingFov::RestoreLoaded(succeeded);
		if (!succeeded) CompanionParachutes::Reset();
		CompanionMounts::OnPostLoad(succeeded);
		HorseAppearance::OnPostLoad(succeeded);
		HorseOwnership::OnPostLoad(succeeded);
		WildHorses::OnPostLoad(succeeded);
		HorseFalls::OnPostLoad(succeeded);
		Racing::OnPostLoad(succeeded);
		VehicleAccess::OnPostLoad(succeeded);
		VehicleGarage::OnPostLoad(succeeded);
		OneBody::OnPostLoad(succeeded);
		KitFits::OnPostLoad(succeeded);
		BootAccess::OnPostLoad(succeeded);
		WorldSupplies::OnPostLoad(succeeded);
		HorseLead::OnPostLoad(succeeded);
		CowboyLasso::OnPostLoad(succeeded);
#if DRIVABLES_RAIL
		TrainRuntime::OnPostLoad(succeeded);
#endif
		CarriedBoard::OnPostLoad(succeeded);
		VehicleAwards::OnPostLoad(succeeded);
		WorldDistribution::OnPostLoad(succeeded);
		IndustrialDiscovery::OnPostLoad(succeeded);
		BucketLoader::OnPostLoad(succeeded);
		IndustrialControls::Reset();
		RaceRewards::OnPostLoad(succeeded);
		TrafficGates::OnPostLoad(succeeded);
		HuntSquads::OnPostLoad(succeeded);
		WorldSites::OnPostLoad(succeeded);
		ArenaVehicleAccess::OnPostLoad(succeeded);
		HorseTethers::OnPostLoad(succeeded);
		FinishHorsePetLoad(succeeded);
		HorseTethers::Reconcile();
		RebuildHorseCommandRuntime();
		RideRequests::Resume();
		EnableHullPairCollision(); //re-assert in case a load rebuilt the filter table
		//pair edits only affect future evaluations, hulls configured during the
		//load cached their overlaps against the rebuilt table
		OneBody::RefreshFilters();
		//a same-cell load keeps the scene graph, so a vehicle interrupted mid-drive still
		//carries its drive-time wheel travel and lean writes. restore the rig before any
		//claim can read those offsets as parked truth and bake them into a pose, or the
		//wheels ratchet up on every reload
		if (s_pendingStopRefID)
			if (TESForm* pending = LookupForm(s_pendingStopRefID))
				if (pending->IsActor() && IsRegisteredVehicleActor((TESObjectREFR*)pending)) {
					if (UInt8* root = GetVehicleNode((Actor*)pending)) {
						MountSuspension::RestoreAfterLoad(s_cur->mountSuspension, s_pendingStopRefID, root);
					} else Log("nodeRest: post-load restore %08X has no root", s_pendingStopRefID);
					ResetParkedPoseChannels((Actor*)pending);
				}
		//claim every parked vehicle before the first frame renders, or each one drifts
		//visibly until the one-per-frame scan reaches it
		ParkedDiscovery::ClaimAfterLoad();
		VehicleImpact::Teardown();
		const auto resume = PlayerRidePersistence::Take();
		HopperGateTransit::OnPostLoad(succeeded);
		if (s_pendingStopRefID) {
			TESForm* form = LookupForm(s_pendingStopRefID);
			s_pendingStopRefID = 0;
			if (form && form->IsActor() && IsRegisteredVehicleActor((TESObjectREFR*)form)) {
				SetVehicleLifeState((Actor*)form, Actor::kLifeState_Restrained);
				FreezeAllSequences((Actor*)form);
				if (UInt8* cc = GetCharCtrl((Actor*)form)) {
					memset(cc + 0x4F0, 0, 12);
					ResetFallTime((Actor*)form, cc);
				}
				Log("post-load: stopped vehicle %08X", ((TESObjectREFR*)form)->refID);
			}
		}
		ApplyLoadedDoorDamage();
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc) return;
		//a saved driving record proves ownership; old cosaves retain the exact-mask fallback
		bool legacyMask = (pc->pcControlFlags & kLegacyDrivingControlMask) == kLegacyDrivingControlMask;
		if (resume.vehicleID || legacyMask
			|| (pc->pcControlFlags & kDrivingControlMask) == kDrivingControlMask) {
			UInt8 mask = legacyMask ? kLegacyDrivingControlMask : kDrivingControlMask;
			SetPlayerControlFlags(pc, pc->pcControlFlags & ~(resume.vehicleID ? mask & ~resume.controlFlags : mask));
			SetPlayerGhost(pc, false);
			EndCompanionRide(false);
			SetPlayerCulled(pc, false);
			SetCrosshairVisible(true);
			Log("post-load: cleared baked driving control flags");
		}
		if (!resume.vehicleID || HopperGateTransit::Active()) return;
		TESForm* form = LookupForm(resume.vehicleID);
		bool hull = form && OneBody::IsHull(form->refID);
		bool registeredActor = form && form->IsActor()
			&& IsRegisteredVehicleActor((TESObjectREFR*)form)
			&& !((Actor*)form)->GetDead();
		bool livingActor = form && form->IsActor()
			&& IsLivingMountActor((TESObjectREFR*)form)
			&& LivingMountStartStateSupported((Actor*)form);
		bool liveActor = registeredActor || livingActor;
		if (!hull && !liveActor) {
			Log("post-load: driving vehicle %08X unavailable", resume.vehicleID);
			return;
		}
		if (hull) {
			Config* profile = ProfileForForm(OneBody::ProfileFormForHull(resume.vehicleID));
			if (profile && IsVtolAircraft(*profile)) Rotorcraft::PrepareResume(resume.vehicleID);
		}
		StartDriving((TESObjectREFR*)form, true);
		if (s_driving && s_cfg.livingMount) {
			if (resume.lifeStateValid
				&& resume.livingMountID == resume.vehicleID) {
				s_livingMountSavedLifeState = resume.lifeState;
				s_livingMountLifeStateSaved = true;
			} else if (s_livingMountLifeStateSaved
				&& s_livingMountSavedLifeState == Actor::kLifeState_Restrained) {
				s_livingMountSavedLifeState = Actor::kLifeState_Alive;
				Log("post-load: legacy living mount record assumes original alive state");
			}
		}
		{
			//the ride was live when saved, it resumes running: the ignition windup
			//and its fuel gate lose a race with the co-save's persist restore, and
			//an unpowered hover craft neither holds altitude nor thrusts
			BankScope player(&s_playerSession);
			if (s_driving && !s_cfg.livingMount && !IsVtolAircraft(s_cfg) && !s_engineOn) {
				s_engStartTimer = 0;
				StartVehicleLoops();
				Log("post-load: engine restored running");
			}
		}
		s_savedControlFlags = resume.controlFlags;
		s_was3rd = resume.wasThirdPerson;
		if (resume.rotationValid) {
			s_savedPlayerRotation = resume.playerRotation;
			s_savedPlayerRotationValid = true;
		}
		Log("post-load: resumed driving %08X, entry animation skipped", resume.vehicleID);
	}
}
