#include "VehicleProfiles.h"
#include "MountNoun.h"
#include "VehicleSettingsIdentity.h"
#include "UserConfigFile.h"
#include "ConfigMenu.h"
#include "ControlsKeysPage.h"
#include "BoardShortcut.h"
#include "WorldPage.h"
#include "InsaneMode.h"
#include "MountedTravellers.h"
#include "Racing.h"
#include "RaceRewards.h"
#include "VehicleGarage.h"
#include "GarageAccess.h"
#include "VehicleProfiles.h"
#include "AwardNotification.h"
#include "GarageLiveries.h"
#include "ArenaVehicleAccess.h"
#include "AlienRecovery.h"
#include "RaceCardPage.h"
#include "HordeChallengePage.h"
#include "HordeHudTrace.h"
#include "RacePause.h"
#include "RideApi.h"

#include "Config.h"
#include "camera/RideViews.h"
#include "ConfigKeys.h"
#include "ConfigMenuRenderer.h"
#include "RenderDevice.h"
#include "DashboardPolicy.h"
#include "RaceTravel.h"
#include "RaceLapRecords.h"
#include "RaceConditions.h"
#include "RacePodiumDraw.h"
#include "Thunderdome.h"
#include "EngineUI.h"
#include "HorseOwnership.h"
#include "HangGlider.h"
#include "KitPage.h"
#include "VehicleDelivery.h"
#include "VehicleRecovery.h"
#include "Log.h"
#include "RideControls.h"
#include "PadOwnership.h"
#include "Hints.h"
#include "../src/HorseIntroduction.h"
#include "../src/FeatureGuides.h"
#include "Showtime.h"
#include "Records.h"
#include "Showroom.h"
#include "MenuDraw.h"
#include "MenuNavPolicy.h"
#include "Overlays.h"
#include "Balloon.h"
#include "SeatGauge.h"
#if DRIVABLES_RAIL
#include "TrainHud.h"
#include "TrainPage.h"
#endif
#include "TrafficDraw.h"
#include "RecordsView.h"
#include "ShowroomPage.h"
#include "GaragePage.h"
#include "GarageManage.h"
#include "MenuCapture.h"
#include "NativeUI.h"
#include "HudApi.h"
#include "UserSettings.h"
#include "ConfigClosePrompt.h"
#include "ConfigResetPrompt.h"
#include "TravellerSettings.h"
#include "RideShares.h"
#include "JourneyContent.h"
#include "Traffic.h"
#include "../nvse/GameOSDepend.h"
#include "../nvse/GameUI.h"
#include "../nvse/nvse/SafeWrite.h"
#include "../internal/xinput.h"
#include "../third_party/imgui/imgui.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace Drivables { void CornerMessage(const char* msg); }

namespace Drivables::ConfigMenu
{
	namespace
	{
		using namespace MenuDraw;

		constexpr UInt32 kGameXInputState = 0x11F35A8;
		constexpr UInt32 kGameXInputPreviousState = 0x11F35B8;
		constexpr UInt32 kToggleDefault = 0x44;
		constexpr UInt32 kKeyEscape = 0x01;
		constexpr UInt32 kKeyBackspace = 0x0E;
		constexpr UInt32 kKeyEnter = 0x1C;
		//the game's screenshot control is hardwired to this key, GetUserAction 0xA24660 control 30
		constexpr UInt32 kKeyPrintScreen = 0xB7;
		constexpr float kCanvasWidth = 1600.0f;
		constexpr float kCanvasHeight = 900.0f;
		constexpr UInt32 kCategoryCount = 7;
		constexpr UInt32 kGlobalCategoryCount = 13;
		//the SETTINGS tab lists the first of these, the WORLD tab draws the rest
		constexpr UInt32 kGlobalMenuCategories = 8;
		constexpr UInt32 kGlobalRows = 47;
		constexpr UInt32 kKeysCategory = 7;
		enum WorldCategory : UInt32 {
			kWorldSwitches = kGlobalMenuCategories,
			kWorldFinds,
			kWorldCarts,
			kWorldEncounters,
			kWorldSupplies
		};
		constexpr UInt32 kVehicleCategoryCount = kCategoryCount + 1;
		constexpr UInt32 kWeaponsCategory = kCategoryCount;
		//rows a page can hold, kSettingCounts is how many each vehicle page lists
		constexpr UInt32 kSettingCount = 8;
		constexpr UInt32 kSettingCounts[kCategoryCount] = {5, 5, 6, 8, 5, 5, 6};
		constexpr UInt32 kVisibleVehicleRows = 7;
		constexpr UInt32 kVisibleStableRows = 12;
		constexpr UInt32 kHorseNameCapacity = 32;

		enum HorseStableAction : UInt8
		{
			kHorseStableNone,
			kHorseStableAdd,
			kHorseStableActivate,
			kHorseStableRemove,
		};

		enum ClickLayer : UInt8
		{
			kClickBase,
			kClickName,
			kClickStable,
			kClickPad,
		};

		struct VehicleRow
		{
			UInt32 formID = 0, refID = 0;
			GarageAccess::View access;
			bool global = false;
			Config authored;
			Config shipped;
			float draft[kVehicleCategoryCount][kSettingCount] = {};
			char name[64] = {};
			char section[96] = {};
			char family[24] = {};
		};

		struct SettingDef
		{
			const char* label;
			const char* shortLabel;
			const char* unit;
			const char* description;
			float minimum;
			float maximum;
			UInt8 precision;
		};

		enum GlobalSettingKind : UInt8
		{
			kGlobalSlider,
			kGlobalChoice,
			kGlobalToggle,
			kGlobalKey
		};

		struct GlobalSettingDef
		{
			SettingDef setting = {};
			GlobalSettingKind kind = kGlobalSlider;
			float Config::*floatMember = nullptr;
			UInt32 Config::*uintMember = nullptr;
			bool Config::*boolMember = nullptr;
			const char* section = nullptr;
			const char* key = nullptr;
			const char* const* choices = nullptr;
			UInt8 choiceCount = 0;
		};

		GlobalSettingDef FloatSetting(const SettingDef& setting,
			float Config::*member, const char* section, const char* key)
		{
			GlobalSettingDef result;
			result.setting = setting;
			result.floatMember = member;
			result.section = section;
			result.key = key;
			return result;
		}

		GlobalSettingDef UIntSetting(const SettingDef& setting, GlobalSettingKind kind,
			UInt32 Config::*member, const char* section, const char* key,
			const char* const* choices = nullptr, UInt8 choiceCount = 0)
		{
			GlobalSettingDef result;
			result.setting = setting;
			result.kind = kind;
			result.uintMember = member;
			result.section = section;
			result.key = key;
			result.choices = choices;
			result.choiceCount = choiceCount;
			return result;
		}

		GlobalSettingDef BoolSetting(const SettingDef& setting,
			bool Config::*member, const char* section, const char* key)
		{
			GlobalSettingDef result;
			result.setting = setting;
			result.kind = kGlobalToggle;
			result.boolMember = member;
			result.section = section;
			result.key = key;
			return result;
		}

		const SettingDef kSettings[kCategoryCount][kSettingCount] = {
			{{"Engine torque", "TORQUE", "N m", "Peak torque before gearing. The scale follows this vehicle's real drivetrain limits. The output panel shows what reaches the simulation.", 0, 1000, 0},
				{"Aerodynamic drag target", "DRAG TARGET", "SPEED", "Requests the speed used to calibrate aerodynamic drag. It does not change gearing: actual speed cannot exceed the separate geared maximum shown at right.", 70, 9000, 0},
				{"Final drive", "FINAL DRIVE", ":1", "The axle ratio applied after the gearbox. Lower values raise the geared maximum. Higher values multiply wheel torque and acceleration.", 0.5f, 10, 2},
				{"Redline", "REDLINE", "RPM", "The upper operating limit used by the automatic shift schedule. Raising it also raises the geared maximum.", 0, 12000, 0},
				{"Brake torque", "BRAKES", "N m", "Maximum braking authority available at the wheels.", 0, 35000, 0}},
			{{"Vehicle mass", "MASS", "KG", "Physical mass used by acceleration, braking, suspension load and impacts.", 10, 8000, 0},
				{"Centre of gravity", "CG HEIGHT", "UNITS", "Height of the simulated centre of gravity above the contact plane. Higher values transfer weight and roll more readily.", 5, 120, 1},
				{"Front axle distance", "FRONT AXLE", "UNITS", "Distance from the centre of gravity to the front axle.", 5, 250, 1},
				{"Rear axle distance", "REAR AXLE", "UNITS", "Distance from the centre of gravity to the rear axle.", 5, 250, 1},
				{"Half track", "HALF TRACK", "UNITS", "Half the lateral contact width. Single-track vehicles legitimately use zero.", 0, 120, 1}},
			{{"Steering lock", "LOCK", "DEG", "Maximum front-wheel steering angle at low speed.", 5, 50, 1},
				{"Rack response", "INPUT RATE", "DEG/S", "How quickly steering input moves the virtual rack toward full lock.", 5, 140, 1},
				{"Self centring", "RETURN RATE", "DEG/S", "How quickly the steering settles toward centre after input is released.", 5, 180, 1},
				{"Front tyre response", "FRONT RESPONSE", "K", "Front axle cornering stiffness. Its relationship with the rear value shapes understeer and stability.", 3000, 220000, 0},
				{"Rear tyre response", "REAR RESPONSE", "K", "Rear axle cornering stiffness. Above the front value the tail stays planted, below it the tail steps out sooner.", 3000, 220000, 0},
				{"Differential lock", "DIFF LOCK", "%", "How strongly the driven wheels are coupled when one loses grip.", 0, 1, 0}},
			{{"Ride frequency", "SPRING RATE", "HZ", "The natural ride frequency of the sprung body. Zero keeps the profile's direct spring rates.", 0, 4, 2},
				{"Damping ratio", "DAMPING", "%", "How quickly suspension movement settles after a bump.", 0, 1, 0},
				{"Front spring", "FRONT SPRING", "N/M", "Front suspension spring stiffness.", 500, 25000, 0},
				{"Rear spring", "REAR SPRING", "N/M", "Rear suspension spring stiffness.", 500, 25000, 0},
				{"Front damper", "FRONT DAMPER", "N S/M", "Front suspension damping force.", 50, 2500, 0},
				{"Rear damper", "REAR DAMPER", "N S/M", "Rear suspension damping force.", 50, 2500, 0},
				{"Front travel", "FRONT TRAVEL", "UNITS", "Available front suspension stroke around its resting position.", 2, 60, 1},
				{"Rear travel", "REAR TRAVEL", "UNITS", "Available rear suspension stroke around its resting position.", 2, 60, 1}},
			{{"Projectile damage", "WEAPON DAMAGE", "%", "Multiplier applied to projectile damage received by the vehicle body.", 0, 3, 0},
				{"Crash damage", "CRASH DAMAGE", "X", "Vehicle condition lost from sufficiently hard impacts.", 0, 0.15f, 3},
				{"Door durability", "DOOR HEALTH", "HP", "Damage an authored door can absorb before it tears free.", 0, 600, 0},
				{"Run-over damage", "RUN-OVER", "X", "Damage scale applied when the vehicle strikes a vulnerable actor.", 0, 0.5f, 2},
				{"Rollover recovery", "RECOVERY", "%", "Chance that the recovery system can right this vehicle after it settles.", 0, 1, 0}},
			{{"Idle layer", "IDLE LAYER", "DB", "Authored gain for the idle engine layer.", -40, 6, 1},
				{"Low engine layer", "LOW LAYER", "DB", "Authored gain for the low-load engine layer.", -40, 6, 1},
				{"High engine layer", "HIGH LAYER", "DB", "Authored gain for the high-load engine layer.", -40, 6, 1},
				{"Road layer", "ROAD LAYER", "DB", "Authored gain for rolling and road texture.", -40, 6, 1},
				{"Door gain", "DOOR GAIN", "%", "Volume multiplier for the entry door sound.", 0, 1, 0}},
			{{"Chase distance", "CHASE DISTANCE", "UNITS", "Base third-person distance used by this vehicle profile. Applies immediately to the current ride.", 150, 900, 0},
				{"Camera offset", "HEIGHT OFFSET", "UNITS", "Raises or lowers the third-person camera. Applies immediately to the current ride.", -250, 250, 0},
				{"Speed pullback", "PULLBACK", "X", "Additional chase distance introduced as speed rises. Applies immediately to the current ride.", 0, 1, 2},
				{"Yaw follow", "YAW FOLLOW", "HZ", "How quickly the chase camera follows changes in vehicle heading. Applies immediately to the current ride.", 1, 20, 1},
				{"Speed FOV", "FOV RANGE", "DEG", "Maximum field-of-view increase from sustained speed. Applies immediately to the current ride.", 0, 25, 1},
				{"Unarmed aim height", "AIM HEIGHT", "%", "Sets where the chase camera looks with your weapon holstered. 0% is the mount's feet and 100% is the rider's eyes. Applies immediately to the current ride.", 0, 1, 0}}};

		const char* kCategories[kVehicleCategoryCount] = {
			"POWERTRAIN", "CHASSIS", "HANDLING", "SUSPENSION", "DAMAGE", "AUDIO", "CAMERA", "WEAPONS"
		};

		float Config::* const kMembers[kCategoryCount][kSettingCount] = {
			{&Config::engineTorque, &Config::topSpeed, &Config::finalDrive,
				&Config::engineRedlineRPM, &Config::brakeTorque},
			{&Config::mass, &Config::dynamicsCGHeight, &Config::dynamicsFrontDistance,
				&Config::dynamicsRearDistance, &Config::dynamicsHalfTrack},
			{&Config::steerMax, &Config::rackInputRate, &Config::rackCenterRate,
				&Config::tireCornerStiffnessF, &Config::tireCornerStiffnessR, &Config::diffLock},
			{&Config::rideFrequencyHz, &Config::rideDampingRatio, &Config::stiffF, &Config::stiffR,
				&Config::dampF, &Config::dampR, &Config::travelF, &Config::travelR},
			{&Config::combatDamageMult, &Config::crashDamageMult, &Config::doorHealth,
				&Config::runOverDamageMult, &Config::rolloverRecoveryChance},
			{&Config::idleBase, &Config::lowBase, &Config::highBase,
				&Config::roadBase, &Config::sndDoorEnterGain},
			{&Config::camDistMin, &Config::camOffsetZ, &Config::camPullback,
				&Config::camYawFollowRate, &Config::speedFov, &Config::camFrameAimHeight}};

		const char* kOverrideKeys[kCategoryCount][kSettingCount] = {
			{"fEngineTorque", "fTopSpeed", "fFinalDrive", "fEngineRedlineRPM", "fBrakeTorque"},
			{"fMass", "fDynamicsCGHeight", "fDynamicsFrontDistance", "fDynamicsRearDistance", "fDynamicsHalfTrack"},
			{"SteerMax", "fRackInputRate", "fRackCenterRate", "fTireCornerStiffnessF", "fTireCornerStiffnessR", "fDiffLock"},
			{"fRideFrequencyHz", "fRideDampingRatio", "springStiffnessF", "springStiffnessR", "damperStiffnessF",
				"damperStiffnessR", "springTravelF", "springTravelR"},
			{"fCombatDamageMult", "fCrashDamageMult", "fDoorHealth", "fRunOverDamageMult", "fRolloverRecoveryChance"},
			{"fIdleBase", "fLowBase", "fHighBase", "fRoadBase", "fSndDoorEnterGain"},
			{"camDistMin", "camOffsetZ", "fCamPullback", "fCamYawFollowRate", "fSpeedFov", "fCamFrameAimHeight"}};

		constexpr UInt32 kVehicleCameraCategory = 6;

		bool VehicleSettingApplies(UInt32 category, UInt32 setting, const Config& config)
		{
			if (category >= kCategoryCount || setting >= kSettingCounts[category]) return false;
			if (category != kVehicleCameraCategory) return true;
			if (kMembers[category][setting] == &Config::camFrameAimHeight) return config.livingMount;
			if (kMembers[category][setting] == &Config::speedFov) return !config.livingMount;
			if (kMembers[category][setting] == &Config::camDistMin) return !RideViews::FramedChase(config);
			if (kMembers[category][setting] == &Config::camPullback)
				return !config.livingMount && !RideViews::FramedChase(config);
			return true;
		}

		UInt32 VehicleSettingCount(UInt32 category, const Config& config)
		{
			UInt32 count = 0;
			for (UInt32 setting = 0; setting < kSettingCounts[category]; setting++)
				if (VehicleSettingApplies(category, setting, config)) ++count;
			return count;
		}

		UInt32 VehicleSettingSlot(UInt32 category, UInt32 visibleIndex, const Config& config)
		{
			UInt32 seen = 0;
			for (UInt32 setting = 0; setting < kSettingCounts[category]; setting++) {
				if (!VehicleSettingApplies(category, setting, config)) continue;
				if (seen++ == visibleIndex) return setting;
			}
			return kSettingCount;
		}

		const char* const kHandlingChoices[] = { "ARCADE", "BALANCED", "SIM" };
		const char* const kJumpAssistChoices[] = { "REALISTIC", "BALANCED", "FUN" };
		const char* const kMotionChoices[] = {"FULL", "REDUCED", "STEADY"};
		const char* const kUnitChoices[] = { "MPH", "KM/H" };
		const char* const kMenuChordChoices[] = {"L3 + R3", "LB + RB", "BACK + START", "BACK + L3", "BACK + R3", "OFF"};
		const char* const kGunChoices[] = { "GATLING", "PLASMA" };
		const char* const kPayloadChoices[] = { "GUIDED", "ROCKET PODS", "MINI-NUKES" };
		const char* const kDashboardChoices[] = { "FULL", "COMPACT", "OFF" };
		const char* const kAffinityChoices[] = { "OFF", "MILESTONES", "FULL" };

		const char* kGlobalCategories[kGlobalCategoryCount] = {
			"AUDIO", "CAMERA", "DAMAGE", "DISPLAY", "DRIVING", "GARAGE", "MOUNTS", "KEYS", "WORLD", "VEHICLES TO FIND", "HORSE CARTS", "HOSTILE ENCOUNTERS", "SUPPLIES"};

		// clang-format off
		const GlobalSettingDef kGlobalSettings[kGlobalCategoryCount][kGlobalRows] = {
			{
				FloatSetting({ "Affinity sound volume", "SOUND VOLUME", "%", "Volume of the mount bond reward cue. Zero keeps the visual notification and mutes its sound.", 0, 1, 0 },
					&Config::horseAffinityVolume, "Horses", "fHorseAffinityVolume"),
				UIntSetting({ "Engine pitch", "ENGINE PITCH", "", "User-wide pitch gate for vehicles with responsive engine audio.", 0, 1, 0 }, kGlobalToggle, &Config::sndPitch, "Audio", "bSndPitch"),
				UIntSetting({ "Idle loop", "IDLE AUDIO", "", "User-wide idle-loop gate for vehicles that provide an idle layer.", 0, 1, 0 }, kGlobalToggle, &Config::sndIdle, "Audio", "bSndIdle"),
				FloatSetting({ "Stinger volume", "STINGER VOLUME", "%", "How loud the music cues play.", 0, 1, 0 },
					&Config::stingerVolume, "Audio", "fStingerVolume"),
				UIntSetting({ "Stingers", "STINGERS", "", "Short music cues on big moments: a new ride, a big jump, a takeoff, a new record. At most one a minute, never in a fight.", 0, 1, 0 }, kGlobalToggle, &Config::stingers, "Audio", "bStingers"),
				UIntSetting({ "Surface rolling", "ROLLING AUDIO", "", "User-wide gate for road, wind and skid loops on vehicles that support them.", 0, 1, 0 }, kGlobalToggle, &Config::sndRoll, "Audio", "bSndRoll")
			},
			{
				UIntSetting({ "Camera motion", "MOTION", "", "Full keeps the authored chase experience. Reduced softens it. Steady uses a smooth, level third-person chase camera that glides over bumps, suspension bounce and horse strides.", 0, 2, 0 }, kGlobalChoice, &Config::cameraMotion, "Camera", "iCameraMotion", kMotionChoices, 3),
				UIntSetting({ "Camera tilt / roll", "CAMERA TILT", "", "Off removes chase-camera tilt from steering and vehicle lean. Collision effects controls impact shake separately.", 0, 1, 0 }, kGlobalToggle, &Config::cameraRollEnabled, "Camera", "bCameraRoll"),
				FloatSetting({ "Chase pullback", "PULLBACK", "X", "Additional chase distance at speed. Reduced retains it. Steady disables it.", 0, 0.60f, 2 },
					&Config::camPullback, "Camera", "fCamPullback"),
				UIntSetting({ "Collision effects", "COLLISION FX", "", "Allows collision shake and blur. This never changes crash damage or rider ejection.", 0, 1, 0 }, kGlobalToggle, &Config::cameraImpactEffectsEnabled, "Camera", "bCameraImpactEffects"),
				UIntSetting({ "Crash director", "DIRECTOR", "", "Allows cinematic crash framing in Full mode. Aiming and armed built-in weapons always suppress it.", 0, 1, 0 }, kGlobalToggle, &Config::cameraDirectorEnabled, "Camera", "bCameraDirector"),
				UIntSetting({ "Dynamic FOV", "DYNAMIC FOV", "", "Allows speed and acceleration to widen the field of view.", 0, 1, 0 }, kGlobalToggle, &Config::cameraDynamicFovEnabled, "Camera", "bCameraDynamicFov"),
				UIntSetting({ "Exit keeps camera heading", "EXIT HEADING", "", "On: getting off a ride keeps the camera's heading, levelled. Off: you face where you looked when you got on. A ride's own setting wins, the skateboard keeps it on.", 0, 1, 0 }, kGlobalToggle, &Config::camExitKeepsLook, "Camera", "bCamExitKeepsLook"),
				UIntSetting({ "Jump slow motion", "JUMP SLOWMO", "", "Allows cinematic jump slow motion in Full mode.", 0, 1, 0 }, kGlobalToggle, &Config::cameraJumpSlowmoEnabled, "Camera", "bCameraJumpSlowmo"),
				FloatSetting({ "Missile camera chance", "MISSILE CAMERA", "%", "Chance to follow a Vertibird missile automatically when it fires. 0% disables it. 100% follows every eligible launch. Salvo rockets leave an active follow uninterrupted.", 0, 1, 0 },
					&Config::missileCameraChance, "Camera", "fMissileCameraChance"),
				UIntSetting({ "Mount camera behind", "MOUNT BEHIND", "", "On: getting on a ride starts the camera behind it at rest, not where you were looking. A mount always starts facing its heading, this only resets how far the view looks down. A ride's own setting wins, the skateboard keeps it on.", 0, 1, 0 }, kGlobalToggle, &Config::camMountBehind, "Camera", "bCamMountBehind"),
				UIntSetting({ "Race fly-by", "RACE FLY-BY", "", "A camera pass down the grid before the countdown. Jump or Activate skips it.", 0, 1, 0 }, kGlobalToggle, &Config::raceFlyby, "Camera", "bRaceFlyby"),
				UIntSetting({ "Remember vehicle POV", "REMEMBER POV", "", "Carry your last first- or third-person riding view into the next vehicle or mount you use.", 0, 1, 0 }, kGlobalToggle, &Config::rememberVehiclePOV, "Camera", "bRememberVehiclePOV"),
				UIntSetting({ "Road and speed shake", "ROAD SHAKE", "", "Allows restrained terrain and high-speed camera vibration.", 0, 1, 0 }, kGlobalToggle, &Config::cameraRoadShakeEnabled, "Camera", "bCameraRoadShake"),
				FloatSetting({ "Speed FOV", "SPEED FOV", "DEG", "Maximum field-of-view increase at speed.", 0, 30, 0 },
					&Config::speedFov, "Camera", "fSpeedFov")
			},
			{
				FloatSetting({ "Actor damage speed", "DAMAGE SPEED", "U/S", "Minimum contact speed for run-over damage.", 0, 900, 0 },
					&Config::runOverDamageMinSpeed, "Damage", "fRunOverDamageMinSpeed"),
				FloatSetting({ "Actor push speed", "PUSH SPEED", "U/S", "Minimum contact speed for actor knockback.", 0, 900, 0 },
					&Config::runOverMinSpeed, "Damage", "fRunOverMinSpeed"),
				FloatSetting({ "Crash speed", "CRASH SPEED", "U/S", "Minimum blocked speed before the vehicle takes crash damage.", 100, 900, 0 },
					&Config::crashMinSpeed, "Damage", "fCrashMinSpeed"),
				BoolSetting({ "Deformation and destruction", "DEFORMATION", "", "Allows visible vehicle damage: body dents, bumpers, bonnets, boots and doors tearing off, broken lamps, shattered glass and burst tyres. Off keeps crash and combat hull damage. Damage already on a vehicle stays until it is repaired.", 0, 1, 0 },
					&Config::vehicleDeformation, "Damage", "bVehicleDeformation"),
				BoolSetting({ "Rider injuries", "RIDER INJURIES", "", "Crippled legs weaken pedalling and pushing, crippled arms slow steering and make bikes wobble, and a mount's crippled legs slow it. You are only turned away when a ride cannot move at all.", 0, 1, 0 },
					&Config::riderLimbs, "Handling", "bRiderLimbs"),
				FloatSetting({ "Run-over damage", "RUN-OVER DAMAGE", "X", "Actor damage per unit of accepted impact speed.", 0, 1, 2 },
					&Config::runOverDamageMult, "Damage", "fRunOverDamageMult"),
				FloatSetting({ "Run-over launch", "RUN-OVER LAUNCH", "X", "Ragdoll push per metre per second a struck body is launched at. The launch speed itself comes from the vehicle's momentum.", 0, 20, 1 },
					&Config::runOverForcePerMS, "Damage", "fRunOverForcePerMS")
			},
			{
				UIntSetting({ "Dust", "DUST", "", "Cars and trucks gather dust on dirt and sand. Rain washes it off, or use Wash on the vehicle wheel. Off keeps every car clean.", 0, 1, 0 }, kGlobalToggle, &Config::vehicleDust, "Display", "bVehicleDust"),
				UIntSetting({ "Heading strip", "HEADING", "", "A compass strip in the bottom-left corner on motorised rides that hide the game's compass. Boats and aircraft keep the game's compass.", 0, 1, 0 }, kGlobalToggle, &Config::drivingHeadingStrip, "Display", "bDrivingHeadingStrip"),
				UIntSetting({ "Native compass", "COMPASS", "", "Keeps the game's bottom-left compass and quest markers on motorised land rides instead of the heading strip. Boats and aircraft always keep the game's compass.", 0, 1, 0 }, kGlobalToggle, &Config::drivingNativeCompass, "Display", "bDrivingNativeCompass"),
				UIntSetting({ "Rain on the windscreen", "GLASS RAIN", "", "Rain drops on the glass in first person, in any ride that closes you in. Turn it off if another mod already draws drops on the screen.", 0, 1, 0 }, kGlobalToggle, &Config::glassRain, "Display", "bGlassRain"),
				UIntSetting({ "Ride popups", "RIDE POPUPS", "", "Show stunt and record cards, vehicle awards, first-ride messages and mount bond notices. You still earn rewards with popups off.", 0, 1, 0 }, kGlobalToggle, &Config::ridePopups, "Display", "bRidePopups"),
				UIntSetting({ "Road dashboard", "DASHBOARD", "", "Full keeps all road instruments, Compact reduces them and Off hides them. Non-car UI is unchanged.", 0, 2, 0 }, kGlobalChoice, &Config::roadDashboardMode, "Display", "iRoadDashboardMode", kDashboardChoices, 3),
				UIntSetting({ "Speed units", "UNITS", "", "Changes road speedometer faces and exact speed readouts. Vehicle physics is unchanged.", 0, 1, 0 }, kGlobalChoice, &Config::speedUnits, "Display", "iSpeedUnits", kUnitChoices, 2),
				UIntSetting({ "Stunt XP", "STUNT XP", "", "Stunts, records, course finishes and race podiums give a little experience, at most 50 at once. The same stunt pays less each time, down to a tenth.", 0, 1, 0 }, kGlobalToggle, &Config::stuntXP, "Display", "bStuntXP")
			},
			{
				BoolSetting({ "Automatic headlights", "AUTO LIGHTS", "", "Turns car headlights on in interiors and between local sunset and sunrise. Manual use overrides it until dismount.", 0, 1, 0 },
					&Config::autoHeadlights, "Keys", "bAutoHeadlights"),
				BoolSetting({ "Easy roads", "EASY ROADS", "", "On level ground a rock or bump can lift a car only a little and cannot tip it over. A hard hit costs speed. Bikes stay upright over bumps and level out in the air, and hitting something costs speed and damages the bike without throwing the rider. On a motorcycle, leaning forward or back pauses air levelling. Slopes and ramps are left to physics.", 0, 1, 0 },
					&Config::easyRoads, "Handling", "bEasyRoads"),
				BoolSetting({ "Fit short driver to seat", "DRIVER SIZE", "", "Brings a shorter player or companion up to normal size while riding in a vehicle. Getting out restores their usual height.", 0, 1, 0 },
					&Config::fitShortDriver, "Handling", "bFitShortDriver"),
				UIntSetting({ "Handling preset", "HANDLING", "", "Sets assistance across the fleet. Planes: Arcade launches early over rough ground, Balanced softens bumps and helps when you pull up, Sim uses the original takeoff physics.", 0, 2, 0 }, kGlobalChoice, &Config::handlingPreset, "Handling", "iHandlingPreset", kHandlingChoices, 3),
				BoolSetting({ "Horn NPC reactions", "HORN REACTIONS", "", "Allows nearby eligible NPCs to notice a horn. It never changes combat state or makes anyone flee.", 0, 1, 0 },
					&Config::hornNpcReactions, "Keys", "bHornNPCReactions"),
				UIntSetting({ "Jump assist", "JUMP ASSIST", "", "Cars level out in the air and a wheels-down landing hurts less. Fun levels them firmly and shrugs off big drops, Balanced lets the nose drop a little, Realistic leaves it to physics. A real flip or roll still goes over.", 0, 2, 0 }, kGlobalChoice, &Config::jumpAssist, "Handling", "iJumpAssist", kJumpAssistChoices, 3),
				FloatSetting({ "Lateral grip", "LATERAL GRIP", "X", "Scales sideways steering and tyre capacity together across the fleet without changing braking or acceleration.", 0.70f, 1.40f, 2 },
					&Config::lateralGripScale, "Handling", "fLateralGripScale"),
				BoolSetting({ "Rider load", "RIDER LOAD", "", "What you carry slows bikes, boards, the wheelchair and mounts and makes them harder to steer, and tires mounts faster. Small-engine cars lose a little top speed. Only a massive load, 1000 pounds by default, stops you getting on.", 0, 1, 0 },
					&Config::riderLoad, "Handling", "bRiderLoad")
			},
			{
				BoolSetting({ "Auto-store parked vehicles", "AUTO-STORE", "", "Automatically moves parked owned vehicles into garage storage when you leave their area. Off leaves them parked where you left them until you store or retrieve them.", 0, 1, 0 },
					&Config::autoStoreParked, "Garage", "bAutoStoreParked"),
				FloatSetting({ "Customisation prices", "KIT PRICES", "X", "Scales vehicle customisation prices in caps. Scrap Metal and Repair requirements stay fixed.", 0.1f, 10.0f, 1 },
					&Config::kitPriceMultiplier, "Garage", "fPriceMultiplier"),
				FloatSetting({ "Delivery fees", "DELIVERY FEES", "X", "Scales garage delivery fees in caps. Base fees are 250, 500 or 1000 caps by vehicle weight.", 0.1f, 10.0f, 1 },
					&Config::deliveryFeeMultiplier, "Garage", "fDeliveryFeeMultiplier"),
				BoolSetting({ "Free customisation", "FREE CUSTOMISE", "", "Waives all vehicle customisation cap, Scrap Metal and Repair requirements. Free parts have no scrap value.", 0, 1, 0 },
					&Config::freeCustomisation, "Garage", "bFreeCustomisation"),
				BoolSetting({ "Free delivery", "FREE DELIVERY", "", "Waives garage delivery fees so retrieving any owned vehicle is free.", 0, 1, 0 },
					&Config::freeDelivery, "Garage", "bFreeDelivery")
			},
			{
				BoolSetting({ "Active mount map marker", "MOUNT MARKER", "", "Shows your active stable mount on the world and local maps. Changing your active mount moves the marker. This does not create a fast-travel destination.", 0, 1, 0 },
					&Config::horseMapMarker, "Horses", "bHorseMapMarker"),
				BoolSetting({ "Affectionate greetings", "GREETINGS", "", "Your owned active mount gives a quiet greeting when you return after time apart, once your bond reaches 25 percent. Greetings stay silent during combat and riding.", 0, 1, 0 },
					&Config::horseGreetings, "Horses", "bHorseGreetings"),
				UIntSetting({ "Affinity notifications", "NOTIFICATIONS", "", "Show bond gains and new relationship stages, milestones only, or neither. This does not change affinity progression.", 0, 2, 0 }, kGlobalChoice, &Config::horseAffinityFeedback, "Horses", "iHorseAffinityFeedback", kAffinityChoices, 3),
				BoolSetting({ "Mount view steering", "VIEW STEERING", "", "On by default: your mount turns toward mouse or right-stick view while your weapon is holstered. Off uses keys or the left stick independently of the view. A drawn weapon always uses keys or the left stick.", 0, 1, 0 },
					&Config::mountViewSteer, "Handling", "bMountViewSteer"),
				BoolSetting({ "Lantern at night", "LANTERN", "", "Your own saddled horses carry a lit lantern at the saddle after dark and indoors. It lights the ground around you while you ride.", 0, 1, 0 },
					&Config::horseLantern, "Horses", "bHorseLantern"),
				BoolSetting({ "Recovery sounds", "RECOVERY", "", "After a sustained gallop, breathing settles as stamina returns, followed by a quiet snort. Continues nearby after dismounting.", 0, 1, 0 },
					&Config::horseRecoverySounds, "Horses", "bHorseRecoverySounds"),
				BoolSetting({ "Reduced notification motion", "REDUCED MOTION", "", "Use a simple fade without the icon pulse, sliding card or animated progress fill.", 0, 1, 0 },
					&Config::horseAffinityReducedMotion, "Horses", "bHorseAffinityReducedMotion"),
				BoolSetting({ "Rider lanterns", "RIDER LANTERNS", "", "Riders you meet after dark carry a lit lantern at the saddle. The four nearest light the ground, the rest only glow.", 0, 1, 0 },
					&Config::riderLanterns, "Horses", "bRiderLanterns"),
				BoolSetting({ "Saddle guns", "SADDLE GUNS", "", "A holstered rifle rides at the saddle while mounted, yours and other riders'. Off leaves it on the back.", 0, 1, 0 },
					&Config::horseSaddleGuns, "Horses", "bHorseSaddleGuns")
			},
			{
				UIntSetting({ "Boost / sprint", "BOOST", "", "Hold to boost a vehicle or sprint a ride. Defaults to Left Shift and works independently of the game's Run binding.", 0, 255, 0 }, kGlobalKey, &Config::keyBoost, "Keys", "iKeyBoost"),
				UIntSetting({ "Cruise hold", "CRUISE", "", "Holds a plane's altitude and heading until you take the controls back.", 0, 255, 0 }, kGlobalKey, &Config::keyCruise, "Keys", "iKeyCruise"),
				UIntSetting({ "Handbrake", "HANDBRAKE", "", "Handbrake control.", 0, 255, 0 }, kGlobalKey, &Config::keyHandbrake, "Keys", "iKeyHandbrake"),
				UIntSetting({ "Headlights", "HEADLIGHTS", "", "Road headlights. Vertibird searchlight cycles aim, hold and off.", 0, 255, 0 }, kGlobalKey, &Config::keyLights, "Keys", "iKeyLights"),
				UIntSetting({ "Horn", "HORN", "", "Horn control for vehicles with an authored horn sound. On the patrol car it switches the siren and roof beacons on and off. On the hover bike it fires the repulsor pulse. On the alien recon craft, hold it for the tractor beam.", 0, 255, 0 }, kGlobalKey, &Config::keyHorn, "Keys", "iKeyHorn"),
				UIntSetting({ "Ignition", "IGNITION", "", "Starts or stops the engine while mounted.", 0, 255, 0 }, kGlobalKey, &Config::keyIgnition, "Keys", "iKeyIgnition"),
				UIntSetting({ "Landing gear", "LANDING GEAR", "", "Raises and lowers plane gear. On the Vertibird it cycles automatic, hold down and up.", 0, 255, 0 }, kGlobalKey, &Config::keyLandingGear, "Keys", "iKeyLandingGear"),
				UIntSetting({ "Lean back in air", "LEAN BACK", "", "Raise the nose of a motorcycle in midair.", 0, 255, 0 }, kGlobalKey, &Config::keyAirLeanBack, "Keys", "iKeyAirLeanBack"),
				UIntSetting({ "Lean forward in air", "LEAN FORWARD", "", "Lower the nose of a motorcycle in midair. If you boosted off the ramp with this key, release it and press again.", 0, 255, 0 }, kGlobalKey, &Config::keyAirLeanForward, "Keys", "iKeyAirLeanForward"),
				UIntSetting({ "Look back", "LOOK BACK", "", "Hold to look behind the vehicle. Getting off follows Activate in the game's controls.", 0, 255, 0 }, kGlobalKey, &Config::keyLookBack, "Keys", "iKeyLookBack"),
				UIntSetting({ "Machine work mode", "WORK MODE", "", "Toggle the street cleaner brush or bucket loader operating mode. In loader work mode use steering to swing, forward/back to lift/lower, jump/crouch to tip/curl. Press again to drive with the bucket held in place.", 0, 255, 0 }, kGlobalKey, &Config::keyWork, "Keys", "iKeyWork"),
				UIntSetting({ "Native settings menu", "NATIVE MENU", "", "Opens this settings and vehicle-workshop interface. This binding cannot be left unbound.", 1, 255, 0 }, kGlobalKey, &Config::keyConfigMenu, "Keys", "iKeyConfigMenu"),
				UIntSetting({ "Native settings menu, controller", "PAD MENU", "", "The two controller buttons that open this interface when pressed together. On foot each button still does its own game action as it goes down. Off leaves the keyboard key only.", 0, 5, 0 }, kGlobalChoice, &Config::padConfigMenu, "Keys", "iPadConfigMenu", kMenuChordChoices, 6),
				UIntSetting({ "Next radio station", "NEXT STATION", "", "Tunes the next station in range.", 0, 255, 0 }, kGlobalKey, &Config::keyRadioNext, "Keys", "iKeyRadioNext"),
				UIntSetting({ "Pat, pet and whistle", "MOUNT CARE", "", "Pat a horse while riding or pet it nearby. Whistle for your active mount from farther away.", 0, 255, 0 }, kGlobalKey, &Config::keyHorseWhistle, "Keys", "iKeyHorseWhistle"),
				UIntSetting({ "Payload", "PAYLOAD", "", "Fires missiles and rockets or drops aircraft mini-nukes. On the Fighter Jet, press while parked to reload its 12-round rack from carried mini-nukes.", 0, 255, 0 }, kGlobalKey, &Config::keyPayload, "Keys", "iKeyPayload"),
				UIntSetting({ "Radio power", "RADIO POWER", "", "Turns an available vehicle radio on or off.", 0, 255, 0 }, kGlobalKey, &Config::keyRadioToggle, "Keys", "iKeyRadioToggle"),
				UIntSetting({ "Recover vehicle", "RECOVER", "", "Recover a stuck or overturned vehicle when safe. Pad: hold Back for 0.7 seconds. Tap Back changes camera. Also in F10 Garage.", 0, 255, 0 }, kGlobalKey, &Config::keyReset, "Keys", "iKeyFlip"),
				UIntSetting({ "Flares", "FLARES", "", "Deploys aircraft countermeasures.", 0, 255, 0 }, kGlobalKey, &Config::keyFlare, "Keys", "iKeyFlare"),
				UIntSetting({ "Thermal vision", "THERMAL", "", "Toggles thermal vision.", 0, 255, 0 }, kGlobalKey, &Config::keyThermal, "Keys", "iKeyThermal"),
				UIntSetting({ "Camera trim mode", "TRIM MODE", "", "Toggles camera trim while riding.", 0, 255, 0 }, kGlobalKey, &Config::keyTrimToggle, "Keys", "iKeyTrimToggle"),
				UIntSetting({ "Raise ride camera", "TRIM UP", "", "Raises the camera in trim mode.", 0, 255, 0 }, kGlobalKey, &Config::keyTrimUp, "Keys", "iKeyTrimUp"),
				UIntSetting({ "Lower ride camera", "TRIM DOWN", "", "Lowers the camera in trim mode.", 0, 255, 0 }, kGlobalKey, &Config::keyTrimDown, "Keys", "iKeyTrimDown"),
				UIntSetting({ "Move ride camera closer", "TRIM IN", "", "Moves the camera closer in trim mode.", 0, 255, 0 }, kGlobalKey, &Config::keyTrimIn, "Keys", "iKeyTrimIn"),
				UIntSetting({ "Move ride camera back", "TRIM OUT", "", "Moves the camera farther away in trim mode.", 0, 255, 0 }, kGlobalKey, &Config::keyTrimOut, "Keys", "iKeyTrimOut"),
				UIntSetting({ "Reset camera trim", "TRIM RESET", "", "Restores the default camera trim.", 0, 255, 0 }, kGlobalKey, &Config::keyTrimReset, "Keys", "iKeyTrimReset"),
				UIntSetting({ "Weapon draw", "WEAPON", "", "Draws or holsters an allowed weapon while riding. Reload stays on the game's Ready Weapon control.", 0, 255, 0 }, kGlobalKey, &Config::keyWeaponToggle, "Keys", "iKeyWeaponToggle")
			},
			{
				BoolSetting({ "Capital Wasteland finds", "TTW FINDS", "", "Tale of Two Wastelands only. Bicycles, skateboards, a pogo stick, a space hopper, a unicycle, wheelchairs and a wooden cart wait in Capital Wasteland towns, each appearing the first time you pass. Ones already found stay when disabled.", 0, 1, 0 },
					&Config::worldSites, "World", "bWorldSites"),
				BoolSetting({ "World placements", "PLACEMENTS", "", "Places abandoned vehicles around the world. Vehicles you ride, repair, refuel or use for storage remain when disabled.", 0, 1, 0 },
					&Config::worldPlacements, "World", "bWorldPlacements"),
				BoolSetting({ "Keep placed mounts", "PLACED MOUNTS", "", "Keep saddled Brahmin and Bighorners when vehicle finds are off.", 0, 1, 0 },
					&Config::worldMountsOnly, "World", "bWorldMountsOnly"),
				BoolSetting({ "Debug spawning in the world", "DEBUG SPAWNING", "", "Debug only. With bSpawnDebug on, lets the garage's SPAWN action work outside the Thunderdome. Does nothing without it: owned vehicles, prizes and world discoveries are unaffected.", 0, 1, 0 },
					&Config::worldVehicleSpawning, "World", "bWorldVehicleSpawning"),
				BoolSetting({ "Wild horses", "WILD HORSES", "", "Five wild herds to find and tame. A horse you have tamed stays yours when this is off.", 0, 1, 0 },
					&Config::wildHorses, "Horses", "bWildHorses")
			},
			{
				BoolSetting({ "188 tandem bicycle", "TANDEM 188", "", "A working tandem bicycle lying on its side under the 188 Trading Post overpass. A companion can pedal on the back. Requires World placements. A claimed tandem remains when disabled.", 0, 1, 0 },
					&Config::worldTandem188, "World", "bWorldTandem188"),
				BoolSetting({ "Fusion Flea at REPCONN", "FUSION FLEA", "", "A damaged Fusion Flea in the REPCONN headquarters car park. A claimed car stays yours.", 0, 1, 0 },
					&Config::worldFusionFlea, "World", "bWorldFusionFlea"),
				BoolSetting({ "Alien Recon Craft recovery", "ALIEN CRAFT", "", "Recover the Wild Wasteland UFO at its camp north of Horowitz farmstead after defeating all three aliens. Use the Alien Recon Craft garage entry: Repair 100 and two carried Car Repair Tools. No fuel required. Recovered craft remain when disabled.", 0, 1, 0 },
					&Config::worldAlienCraft, "World", "bWorldAlienCraft"),
				BoolSetting({ "Bonnie Springs buggy", "APOCALYPTIC BUGGY", "", "A working buggy beside Bonnie Springs' ruined buildings. Starts empty. Bring Jerry Cans. Requires World placements. Claimed buggies remain when disabled.", 0, 1, 0 },
					&Config::worldApocalypticBuggy, "World", "bWorldApocalypticBuggy"),
				BoolSetting({ "Brooks Type 736 buggy", "TYPE 736 BUGGY", "", "An abandoned buggy in Brooks Tumbleweed Ranch's ruined barn. Restore with Repair 50 and one carried Car Repair Tools, then add Jerry Cans. Requires World placements. Claimed buggies remain when disabled.", 0, 1, 0 },
					&Config::worldType736, "World", "bWorldType736"),
				BoolSetting({ "Camp Golf cart", "GOLF CART", "", "A working NCR-owned golf cart outside the resort, with an empty tank. Requires World placements. A claimed cart remains when disabled.", 0, 1, 0 },
					&Config::worldGolfCart, "World", "bWorldGolfCart"),
				BoolSetting({ "Camp Golf trailer", "TRAILER GOLF", "", "An NCR M8A1 trailer outside Camp Golf, for any car with a tow hitch. Requires World placements. A claimed trailer remains when disabled.", 0, 1, 0 },
					&Config::worldTrailerCampGolf, "World", "bWorldTrailerCampGolf"),
				BoolSetting({ "Cottonwood Cove boat", "OLD RUSTY BOAT", "", "The working launch beside Cottonwood Cove's northern jetty. Requires World placements. A claimed boat remains when disabled.", 0, 1, 0 },
					&Config::worldBoat, "World", "bWorldBoat"),
				BoolSetting({ "Cottonwood Cove Motor Chariot", "MOTOR CHARIOT", "", "A damaged Motor Chariot outside at Cottonwood Cove. Repair 50 and one carried Car Repair Tools, then Jerry Cans. Requires World placements. A claimed chariot remains when disabled.", 0, 1, 0 },
					&Config::worldMotorChariot, "World", "bWorldMotorChariot"),
				BoolSetting({ "Crash-site vertibird", "VERTIBIRD", "", "Replaces the crashed vertibird with a disabled aircraft. Restore with Repair 100 and one sensor module, then add Reactor Coolant. Claimed aircraft remain when disabled.", 0, 1, 0 },
					&Config::worldVertibird, "World", "bWorldVertibird"),
				BoolSetting({ "El Dorado rusty car", "RUSTY CAR", "", "An abandoned car at El Dorado gas & service. Repair 75 restores it without parts. Starts with no fuel. Requires World placements. Claimed cars remain when disabled.", 0, 1, 0 },
					&Config::worldOldRustyCar, "World", "bWorldOldRustyCar"),
				BoolSetting({ "Fisherman's Pride hovercraft", "HOVERCRAFT", "", "A working scrapyard hovercraft off the Fisherman's Pride Shack dock. Runs on water and rides its air cushion up gentle banks. Requires World placements. A claimed hovercraft remains when disabled.", 0, 1, 0 },
					&Config::worldHovercraft, "World", "bWorldHovercraft"),
				BoolSetting({ "Forlorn Hope trailer", "TRAILER FH", "", "An NCR M8A1 trailer outside Camp Forlorn Hope, for any car with a tow hitch. Requires World placements. A claimed trailer remains when disabled.", 0, 1, 0 },
					&Config::worldTrailerForlornHope, "World", "bWorldTrailerForlornHope"),
				BoolSetting({ "Freeside east skateboard", "EAST GATE", "", "An abandoned skateboard beside the east-gate dumpster. Requires World placements. Claimed boards remain when disabled.", 0, 1, 0 },
					&Config::worldSkateboardEast, "World", "bWorldSkateboardEast"),
				BoolSetting({ "Freeside north skateboard", "NORTH GATE", "", "An abandoned skateboard beside the north-gate dumpsters. Requires World placements. Claimed boards remain when disabled.", 0, 1, 0 },
					&Config::worldSkateboardNorth, "World", "bWorldSkateboardNorth"),
				BoolSetting({ "Freeside unicycle", "UNICYCLE", "", "A discarded unicycle beside the dumpster northwest of the Silver Rush. Requires World placements. Claimed rides remain when disabled.", 0, 1, 0 },
					&Config::worldUnicycle, "World", "bWorldUnicycle"),
				BoolSetting({ "Goodsprings motorbike", "MOTORBIKE", "", "A broken motorbike outside the Prospector Saloon. Repair 100 restores it without parts. Starts with no fuel.", 0, 1, 0 },
					&Config::worldMotorbike, "World", "bWorldMotorbike"),
				BoolSetting({ "Gypsum Interceptor", "INTERCEPTOR", "", "A covered car behind the Gypsum quarry office. Restore with Repair 75 and one carried Car Repair Tools, then add Jerry Cans. Requires World placements. Restored cars remain when disabled.", 0, 1, 0 },
					&Config::worldInterceptor, "World", "bWorldInterceptor"),
				BoolSetting({ "HELIOS Commonwealth Tank", "COMMONWEALTH", "", "A camouflaged tank outside HELIOS One. Inspect the net: Repair 100 and two carried Car Repair Tools, then Jerry Cans. Requires World placements. Claimed tanks remain when disabled.", 0, 1, 0 },
					&Config::worldCommonwealthTank, "World", "bWorldCommonwealthTank"),
				BoolSetting({ "Horowitz DeSoto", "DESOTO", "", "An abandoned DeSoto outdoors beside the Horowitz barn. Repair 50 and one carried Car Repair Tools, then add Reactor Coolant. Requires World placements. Claimed cars remain when disabled.", 0, 1, 0 },
					&Config::worldDeSoto, "World", "bWorldDeSoto"),
				BoolSetting({ "Junction 15 Corvega", "CORVEGA", "", "An abandoned Corvega beside the billboard southwest of Junction 15. Restore with Repair 75 and one carried Car Repair Tools, then add Reactor Coolant. Requires World placements. Claimed cars remain when disabled.", 0, 1, 0 },
					&Config::worldCorvega, "World", "bWorldCorvega"),
				BoolSetting({ "Junction 15 Flatbed Truck", "JUNCTION TRUCK", "", "Replaces the abandoned flatbed near Junction 15. Repair 50 and one carried Car Repair Tools, then Jerry Cans. The original scenery returns when disabled unless the truck was claimed.", 0, 1, 0 },
					&Config::worldTruckJunction, "World", "bWorldTruckJunction"),
				BoolSetting({ "Khan Scramblers", "SCRAMBLERS", "", "Two Great Khan Scramblers at Red Rock Canyon, one by the drug lab and one by the longhouse. Khan-owned. Each starts with a quarter tank. Requires World placements. Claimed bikes remain when disabled.", 0, 1, 0 },
					&Config::worldKhanScramblers, "World", "bWorldKhanScramblers"),
				BoolSetting({ "McCarran bicycle", "BICYCLE", "", "A working bicycle propped against the parking barrier near McCarran's gate. Requires World placements. A claimed bicycle remains when disabled.", 0, 1, 0 },
					&Config::worldBicycleMcCarran, "World", "bWorldBicycleMcCarran"),
				BoolSetting({ "McCarran wheelchair", "WHEELCHAIR", "", "A working wheelchair beside the existing chair at McCarran's medical tents. Requires World placements. A claimed chair remains when disabled.", 0, 1, 0 },
					&Config::worldWheelchairMcCarran, "World", "bWorldWheelchairMcCarran"),
				BoolSetting({ "Medical clinic wheelchair", "WHEELCHAIR", "", "A working wheelchair outside the New Vegas Medical Clinic, free to take. Requires World placements. A claimed wheelchair remains when disabled.", 0, 1, 0 },
					&Config::worldWheelchairClinic, "World", "bWorldWheelchairClinic"),
				BoolSetting({ "Nellis B-29", "B-29", "", "Appears on the Nellis runway after completing Volare! successfully. Supply Jerry Cans before flying. Requires World placements. Claimed aircraft ignore placement switches but still require Volare!", 0, 1, 0 },
					&Config::worldB29, "World", "bWorldB29"),
				BoolSetting({ "Nellis fighter jet", "FIGHTER JET", "", "A working fighter jet on the long Nellis runway, ahead of the B-29. Requires World placements. A claimed jet remains when disabled.", 0, 1, 0 },
					&Config::worldFighterJet, "World", "bWorldFighterJet"),
				BoolSetting({ "Nellis school skateboard", "NELLIS", "", "A skateboard on the road outside Nellis school. Requires World placements. Claimed boards remain when disabled.", 0, 1, 0 },
					&Config::worldSkateboardNellis, "World", "bWorldSkateboardNellis"),
				BoolSetting({ "Nevada Highway patrol car", "HIGHWAY PATROL", "", "An abandoned patrol car outside Nevada Highway Patrol station. Repair 75 restores it without parts. Starts with a dry reactor, bring Reactor Coolant. Requires World placements. Claimed cars remain when disabled.", 0, 1, 0 },
					&Config::worldPatrolCarHighway, "World", "bWorldPatrolCarHighway"),
				BoolSetting({ "Novac Hopper", "NOVAC", "", "A working Hopper outdoors beside Dinky's gift-shop stairs. Free to take. No fuel or repair needed. Requires World placements. A claimed Hopper remains when disabled.", 0, 1, 0 },
					&Config::worldHopperNovac, "World", "bWorldHopperNovac"),
				BoolSetting({ "Nuclear test site Pershing", "PERSHING", "", "A camouflaged tank tucked alongside the southwest wall of the nuclear test shack. Inspect the net: Repair 100 and two carried Car Repair Tools, then Jerry Cans. Drive out through the existing entrance gate. Requires World placements. Claimed tanks remain when disabled.", 0, 1, 0 },
					&Config::worldPershing, "World", "bWorldPershing"),
				BoolSetting({ "OWB Hover Bike", "HOVER BIKE", "", "One working Hover Bike outside the Think Tank after completing Old World Blues. Bring Energy Cells or MFCs. Requires World placements. An awarded bike remains when disabled.", 0, 1, 0 },
					&Config::worldHoverBike, "World", "bWorldHoverBike"),
				BoolSetting({ "Powder Ganger Camp West Flatbed Truck", "POWDER TRUCK", "", "Replaces the abandoned flatbed at Powder Ganger Camp West. Repair 50 and one carried Car Repair Tools, then Jerry Cans. The original scenery returns when disabled unless the truck was claimed.", 0, 1, 0 },
					&Config::worldTruckPowder, "World", "bWorldTruckPowder"),
				BoolSetting({ "Primm bicycle", "BICYCLE", "", "A working bicycle beside the dead courier in Primm.", 0, 1, 0 },
					&Config::worldBicycle, "World", "bWorldBicycle"),
				BoolSetting({ "Primm Death Car", "DEATH CAR", "", "Repair the casino display after Primm has a sheriff and the casino reopens. Repair 75 and one carried Car Repair Tools recover it outside. Bring Jerry Cans. Repaired cars remain when disabled.", 0, 1, 0 },
					&Config::worldDeathCar, "World", "bWorldDeathCar"),
				BoolSetting({ "Quarry Junction Marine APC", "MARINE APC", "", "A tarped APC hidden among the quarry machinery. Inspect the tarp: Repair 100 and two carried Car Repair Tools, then Jerry Cans. Requires World placements. A restored APC remains when disabled.", 0, 1, 0 },
					&Config::worldMarineAPC, "World", "bWorldMarineAPC"),
				BoolSetting({ "Raul's shack Hotrod", "HOTROD", "", "An unfinished Hotrod outside Raul's shack. Restore with Repair 75 and one carried Car Repair Tools, then add Jerry Cans. Requires World placements. Claimed cars remain when disabled.", 0, 1, 0 },
					&Config::worldHotrod, "World", "bWorldHotrod"),
				BoolSetting({ "Repair bucket loaders", "BUCKET LOADERS", "", "Restore existing quarry shovels with Repair 35 and one Car Repair Tools. Add reactor coolant. The optional Long 15 patch adds its two shovels.", 0, 1, 0 },
					&Config::worldBucketLoader, "World", "bWorldBucketLoader"),
				BoolSetting({ "Repair street cleaner", "STREET CLEANER", "", "Restore the original El Dorado street cleaner with Repair 25 and one Car Repair Tools. Add reactor coolant. Restored machines remain available when disabled.", 0, 1, 0 },
					&Config::worldStreetCleaner, "World", "bWorldStreetCleaner"),
				BoolSetting({ "Searchlight Army Trucks", "ARMY TRUCKS", "", "Replaces the three abandoned army trucks at Searchlight with drivable ones. Repair 50 and one carried Car Repair Tools each, then Jerry Cans. The original scenery returns when disabled.", 0, 1, 0 },
					&Config::worldArmyTrucks, "World", "bWorldArmyTrucks"),
				BoolSetting({ "Searchlight Fire Engines", "FIRE ENGINES", "", "Replaces the two abandoned fire engines at Searchlight with drivable ones. Repair 50 and one carried Car Repair Tools each, then Jerry Cans. The original scenery returns when disabled.", 0, 1, 0 },
					&Config::worldFireTrucks, "World", "bWorldFireTrucks"),
				BoolSetting({ "Searchlight patrol car", "PATROL CAR", "", "An abandoned patrol car outside Searchlight police station. Repair 75 restores it without parts. Starts with a dry reactor, bring Reactor Coolant. Requires World placements. Claimed cars remain when disabled.", 0, 1, 0 },
					&Config::worldPatrolCar, "World", "bWorldPatrolCar"),
				BoolSetting({ "Searchlight plane", "PLANE", "", "Replaces one parked airport plane with a working aircraft and an empty tank. Unclaimed replacement scenery returns when disabled.", 0, 1, 0 },
					&Config::worldPlane, "World", "bWorldPlane"),
				BoolSetting({ "Vault 21 Hopper", "VAULT 21", "", "A working Hopper outside Vault 21 on the Strip. Free to take. No fuel or repair needed. Requires World placements. A claimed Hopper remains when disabled.", 0, 1, 0 },
					&Config::worldHopperVault21, "World", "bWorldHopperVault21"),
				BoolSetting({ "Westside pogo stick", "POGO", "", "A discarded pogo stick beside the rubbish near Miguel's Pawn Shop. Requires World placements. Claimed rides remain when disabled.", 0, 1, 0 },
					&Config::worldPogo, "World", "bWorldPogo"),
				BoolSetting({ "Wrecked Highwayman", "HIGHWAYMAN", "", "Restore the Highwayman with Repair 100 and two carried Car Repair Tools. Recovery moves it onto dry ground north of the wreck. Starts empty. Add Energy Cells or Microfusion Cells. Claimed cars remain when disabled.", 0, 1, 0 },
					&Config::worldHighwayman, "World", "bWorldHighwayman")
			},
			{
				BoolSetting({ "188 wooden cart", "CART 188", "", "A horse-drawn wooden cart beside the brahmin trough at the 188 Trading Post. A claimed cart remains when disabled.", 0, 1, 0 },
					&Config::worldWoodenCart188, "World", "bWorldWoodenCart188"),
				BoolSetting({ "Grub n' Gulp wooden cart", "CART GRUB", "", "A horse-drawn wooden cart at the Grub n' Gulp rest stop. A claimed cart remains when disabled.", 0, 1, 0 },
					&Config::worldWoodenCartGrub, "World", "bWorldWoodenCartGrub")
			},
			{
				BoolSetting({ "Alien dogfight", "ALIEN", "", "Wild Wasteland only. An alien craft may hunt your aircraft on about one night flight in five.", 0, 1, 0 },
					&Config::encounterDogfightAlien, "Encounters", "bEncounterDogfightAlien"),
				BoolSetting({ "Fiend warlord boss", "FIEND", "", "Rare. The Death Car and two buggies around Vault 3 from level 20. Beat the crew and the car is yours.", 0, 1, 0 },
					&Config::encounterBossFiendWarlord, "Encounters", "bEncounterBossFiendWarlord"),
				BoolSetting({ "Legion chariot boss", "CHARIOT", "", "Rare. The Cottonwood chariot and three riders on the east bank once the Legion hates you, from level 20. The chariot stays working if you win.", 0, 1, 0 },
					&Config::encounterBossLegionChariot, "Encounters", "bEncounterBossLegionChariot"),
				BoolSetting({ "Legion hit squad rides", "LEGION SQUAD", "", "About one Legion hit squad in four arrives on horseback.", 0, 1, 0 },
					&Config::encounterHitSquadLegion, "Encounters", "bEncounterHitSquadLegion"),
				BoolSetting({ "NCR air hunt", "NCR AIR", "", "From level 30, with maximum NCR infamy and the NCR hunt active, a vertibird may come for you on about one ride in five.", 0, 1, 0 },
					&Config::encounterHitSquadNCRAir, "Encounters", "bEncounterHitSquadNCRAir"),
				BoolSetting({ "NCR armour boss", "NCR ARMOUR", "", "Rare. A Pershing and two patrol cars hunt you once the NCR wants you dead and you are level 30. Beat the crew and the tank is yours.", 0, 1, 0 },
					&Config::encounterBossNCRArmour, "Encounters", "bEncounterBossNCRArmour"),
				BoolSetting({ "NCR hit squad rides", "NCR SQUAD", "", "About one NCR hit squad in four arrives on motorcycles, now and then with a patrol car. The squads themselves are the vanilla ones.", 0, 1, 0 },
					&Config::encounterHitSquadNCR, "Encounters", "bEncounterHitSquadNCR"),
				BoolSetting({ "Raider ram boss", "RAIDER RAM", "", "Rare. A Viper warlord and one escort in two buggies around Nipton from level 30. Beat the crew and the leader's buggy is yours.", 0, 1, 0 },
					&Config::encounterBossRaiderRam, "Encounters", "bEncounterBossRaiderRam"),
				BoolSetting({ "Regulator hit squad rides", "REGULATORS", "", "Tale of Two Wastelands only. About one Regulator squad in four comes for you in the Capital Wasteland on horseback or motorcycles. The squads themselves are the vanilla ones, sent once your karma is evil.", 0, 1, 0 },
					&Config::encounterHitSquadRegulator, "Encounters", "bEncounterHitSquadRegulator"),
				BoolSetting({ "Talon Company hit squad rides", "TALON SQUAD", "", "Tale of Two Wastelands only. About one Talon Company squad in four comes for you in the Capital Wasteland on motorcycles, Shurikens or a patrol car. The squads themselves are the vanilla ones, sent once your karma is good.", 0, 1, 0 },
					&Config::encounterHitSquadTalon, "Encounters", "bEncounterHitSquadTalon")
			},
			{
				BoolSetting({ "Coolant in clutter", "COOLANT LOOT", "", "Reactor Coolant can turn up in toolboxes and in factory, military and fire house clutter.", 0, 1, 0 },
					&Config::coolantLoot, "World", "bCoolantLoot"),
				FloatSetting({ "Coolant loot chance", "COOLANT CHANCE", "%", "Share of clutter draws that land on coolant and actually hold a can. Toolboxes draw it about one time in twelve.", 0.0f, 100.0f, 0 },
					&Config::coolantLootChance, "World", "fCoolantLootChance"),
				FloatSetting({ "Fuel use", "FUEL USE", "%", "Share of each vehicle's normal fuel and charge burn. 100 is the full rate. Damage leaks and Reactor Coolant are not affected.", 0.0f, 200.0f, 0 },
					&Config::fuelUse, "World", "fFuelUse"),
				BoolSetting({ "Livestock feed at hitching posts", "LIVESTOCK FEED", "", "One to three bags of Livestock Feed lie beside each hitching post and return after the cell respawns.", 0, 1, 0 },
					&Config::horseFeedDrops, "Horses", "bHorseFeedDrops"),
				BoolSetting({ "Jerry cans in clutter", "FUEL LOOT", "", "Jerry cans can turn up in toolboxes and in factory, military and fire house clutter.", 0, 1, 0 },
					&Config::jerrycanLoot, "World", "bJerrycanLoot"),
				FloatSetting({ "Jerry can loot chance", "FUEL CHANCE", "%", "Share of clutter draws that land on a jerry can and actually hold one. Toolboxes draw it about one time in twelve.", 0.0f, 100.0f, 0 },
					&Config::jerrycanLootChance, "World", "fJerrycanLootChance"),
				FloatSetting({ "Jerry can value", "CAN VALUE", "CAPS", "A jerry can's base value. Vendors charge more and pay less, depending on Barter.", 0.0f, 1000.0f, 0 },
					&Config::jerrycanValue, "World", "fJerrycanValue"),
				BoolSetting({ "Vendor coolant", "COOLANT VENDORS", "", "Tech and military vendors across the Mojave stock Reactor Coolant on their normal restock cycle.", 0, 1, 0 },
					&Config::vendorCoolant, "World", "bVendorCoolant"),
				BoolSetting({ "Vendor jerry cans", "FUEL VENDORS", "", "General stores, caravan hubs and faction quartermasters across the Mojave stock jerry cans on their normal restock cycle.", 0, 1, 0 },
					&Config::vendorJerryCans, "World", "bVendorJerryCans")
			}
		};
		// clang-format on

		//rows each category holds, a row past the last has no label
		struct GlobalCounts {
			UInt8 rows[kGlobalCategoryCount] = {};
			GlobalCounts()
			{
				for (UInt32 category = 0; category < kGlobalCategoryCount; category++)
					while (rows[category] < kGlobalRows && kGlobalSettings[category][rows[category]].setting.label) rows[category]++;
			}
			UInt8 operator[](UInt32 category) const { return rows[category]; }
		};
		const GlobalCounts kGlobalSettingCounts;

		const GlobalSettingDef kWeaponSettings[] = {
			UIntSetting({ "Vertibird nose gun", "NOSE GUN", "", "Left click: the rapid gatling or slower, heavier plasma bolts. Apply changes the fitting on your current bird too.", 0, 1, 0 },
				kGlobalChoice, &Config::vertibirdGun, "Weapons", "iVertibirdGun", kGunChoices, 2),
			UIntSetting({ "Vertibird payload", "PAYLOAD", "", "Q: two guided missiles, six unguided rockets, or one gravity-dropped mini-nuke. Mini-nukes use your inventory. The projectile camera follows guided missiles only. Apply changes the current bird's fitting.", 0, 2, 0 },
				kGlobalChoice, &Config::vertibirdPayload, "Weapons", "iVertibirdPayload", kPayloadChoices, 3)
		};
		constexpr UInt32 kWeaponSettingCount = sizeof(kWeaponSettings) / sizeof(kWeaponSettings[0]);

		const GlobalSettingDef kTankSettings[] = {
			BoolSetting({ "Require companion gunner", "GUNNER", "", "Requires a living human or ghoul companion aboard to fire the main cannon. A companion boards inside when you enter. Off allows solo firing. Apply changes the requirement immediately. Q weapons are unaffected.", 0, 1, 0 },
				&Config::requireCompanionGunner, "Weapons", "bRequireCompanionGunner")
		};

		const GlobalSettingDef kHoverSettings[] = {
			FloatSetting({ "Hop hang time", "HANG TIME", "S", "Time spent lingering at the top of a hop. The bike descends automatically, even with Space held. Changes apply to the next hop.", 0, 1.5f, 2 },
				&Config::hoverHopHangTime, "Hover", "fHoverHopHangTime"),
			FloatSetting({ "Obstacle crossing speed", "CROSSING SPEED", "%", "Preferred speed when a clear obstacle needs a slower approach. Higher values carry more momentum. The bike still slows further or stops when clearance requires it. Passable obstacles do not change.", .5f, 1, 0 },
				&Config::hoverObstacleSpeed, "Hover", "fHoverObstacleSpeed"),
			FloatSetting({ "Dodge distance", "DODGE DISTANCE", "M", "Sideways travel on a double-tap of left or right. Obstacles can prevent or interrupt the dodge. Changes apply to the next dodge.", HoverBikeDodge::kMinDistance, HoverBikeDodge::kMaxDistance, 2 },
				&Config::hoverDodgeDistance, "Hover", "fHoverDodgeDistance"),
			FloatSetting({ "Dodge cooldown", "DODGE COOLDOWN", "S", "Time between dodge launches. Zero allows another double-tap as soon as the current dodge finishes. Changes apply to the next dodge.", HoverBikeDodge::kMinCooldown, HoverBikeDodge::kMaxCooldown, 2 },
				&Config::hoverDodgeCooldown, "Hover", "fHoverDodgeCooldown")
		};
		constexpr UInt32 kHoverSettingCount = sizeof(kHoverSettings) / sizeof(kHoverSettings[0]);

		const GlobalSettingDef* ProfileSettings(const Config& config, UInt32& count)
		{
			if (UsesTankTurret(config)) { count = sizeof(kTankSettings) / sizeof(kTankSettings[0]); return kTankSettings; }
			if (UsesHoverBikeThrusters(config)) { count = kHoverSettingCount; return kHoverSettings; }
			if (UsesRotorcraftPresentation(config)) { count = kWeaponSettingCount; return kWeaponSettings; }
			count = 0;
			return nullptr;
		}
		bool s_open = false;
		bool s_openRequested = false;
		bool s_initialized = false;
		bool s_rendererWarning = false;
		bool s_frameHookAttempted = false;
		bool s_frameHookReady = false;
		RaceFinish::Board s_raceResults;
		bool s_raceResultsVisible=false;
		float s_raceResultsFade=0;
		bool s_choiceOpen = false;
		bool s_raceAfterChoice = false, s_hordeAfterChoice = false;
		bool s_choiceVehicle = false;
		bool s_choiceArmed = false;
		enum class NoticeEnd : UInt8 {
			Acknowledged,
			Postponed,
			Interrupted
		};
		//a card with one CONTINUE button: who hears how it ended, and whether its moment still holds
		struct Notice {
			const char* title = nullptr;
			const char* body = nullptr;
			char footer[160] = {};
			float height = 440;
			bool returnToKit = false;
			void (*ended)(NoticeEnd) = nullptr;
			bool (*active)() = nullptr;
			explicit operator bool() const { return body != nullptr; }
		};
		Notice s_notice;
		unsigned s_choiceSelected = 0;
		float s_choiceMouseX = 0, s_choiceMouseY = 0;
		bool s_renderQueued = false;
		CallDetour s_frameCleanupDetour;
		bool s_mouseDown[3] = {};
		bool s_mousePressed[3] = {};
		UInt8 s_keys[256] = {};
		UInt8 s_prevKeys[256] = {};
		UInt8 s_prevMouse[8] = {};
		XINPUT_GAMEPAD_EX s_pad = {};
		XINPUT_GAMEPAD_EX s_prevPad = {};
		UInt32 s_toggleKey = kToggleDefault;
		float s_mouseX = -1, s_mouseY = -1;
		float s_mouseWheel = 0;
		float s_displayWidth = 1920, s_displayHeight = 1080;
		float s_openAmount = 0;
		float s_openClock = 0;
		bool s_quietClose = false;
		//what the pointer and keys are on, compared frame to frame for the menu sounds
		struct FocusState
		{
			UInt32 section, family, vehicle, category, setting, padView, padRide, padRow, stable, racePage, raceRow, choice;
			bool tuning, showroom, nameModal, closePrompt, capture, pending;
			UInt32 values;
		};
		FocusState s_focus = {};
		bool s_focusValid = false;
		DWORD s_valueSoundAt = 0;
		UInt32 s_selectedVehicle = 0;
		UInt32 s_selectedCategory = 0;
		UInt32 s_activeSetting = 0;
		UInt32 s_vehicleScroll = 0;
		SInt32 s_dragSetting = -1;
		SInt32 s_keyCaptureSetting = -1;
		bool s_blockEscapeRelease = false;
		UInt8 s_blockKeyRelease = 0;
		bool s_blockMouseRelease = false;
		bool s_blockPadRelease = false;
		bool s_toggleDown = false;
		std::vector<VehicleRow> s_vehicleRows;
		std::vector<UInt32> s_filteredRows;
		std::vector<RawVehicleConfig> s_overrides;
		std::vector<RawConfigKey> s_globalOverrides;
		Config s_shippedGlobal;
		bool s_shippedGlobalKnown = false;
		float s_preview[kVehicleCategoryCount][kSettingCount] = {};
		float s_authored[kVehicleCategoryCount][kSettingCount] = {};
		float s_globalPreview[kGlobalCategoryCount][kGlobalRows] = {};
		float s_globalAuthored[kGlobalCategoryCount][kGlobalRows] = {};
		char s_search[32] = {};
		bool s_searchFocused = false;
		bool s_horseNameOpen = false;
		bool s_horseNamePending = false;
		bool s_horseHadCustomName = false;
		bool s_horseRenameStandalone = false;
		UInt32 s_horseRenameRequested = 0;
		//the name box is lettering a car's number plate
		bool s_plateEdit = false;
		bool s_platePending = false;
		constexpr size_t kPlateLength = 12;
		enum Section : UInt32 {
			kSectionGarage,
			kSectionWorld,
			kSectionSettings,
			kSectionControls,
			kSectionHorses,
			kSectionRacing,
			kSectionCount
		};
		constexpr UInt32 kFamilyCount = 6;
		constexpr UInt32 kOddballsFamily = 4;
		UInt32 s_section = kSectionGarage;
		bool s_tuningOpen = false;
		UInt32 s_garageVehicle = 0;
		UInt32 s_familyActive[kFamilyCount] = {};
		UInt32 s_familyActiveCount = 0;
		UInt32 s_family = 0;
		UInt32 s_garageScroll = 0;
		std::vector<UInt32> s_familyRows;
		bool s_usingPad = false;
		MenuNav::Repeat s_navRepeat;
		MenuNav::Frame s_nav;
		float s_stickDeadzone = MenuNav::kDefaultStickDeadzone;
		MenuNav::Zone s_zone = MenuNav::Zone::Rows;
		UInt32 s_promptFocus = 0;
		//a scrolling window that follows the focus when it moves and the wheel otherwise
		struct ListWindow
		{
			UInt32 first = 0, fitted = 0xFFFFFFFF;
		};

		ListWindow s_categoryWindow, s_rowWindow, s_rideWindow;

		void ResetWindows()
		{
			s_categoryWindow = s_rowWindow = s_rideWindow = ListWindow();
			s_zone = MenuNav::Zone::Rows;
			s_promptFocus = 0;
		}

		UInt32 s_padView = 0;
		UInt32 s_padRide = (UInt32)RideControls::Ride::Car;
		UInt32 s_padRow = 0;
		UInt32 s_padScroll = 0;
		SInt32 s_padCapture = -1;
		bool s_padCaptureRelease = false;
		BoardShortcut::Capture s_boardCapture;
		DWORD s_padCaptureStart = 0;
		constexpr UInt32 kPadRowCapacity = RideControls::kActionCount;
		constexpr UInt32 kVisiblePadRows = 15;
		constexpr DWORD kPadCaptureTimeoutMs = 8000;
		UInt32 s_horseNameRefID = 0;
		UInt32 s_pendingHorseNameRefID = 0;
		UInt32 s_horseTargetRefID = 0;
		UInt32 s_selectedStableRefID = 0;
		UInt32 s_stableScroll = 0;
		UInt32 s_pendingStableRefID = 0;
		HorseStableAction s_pendingStableAction = kHorseStableNone;
		char s_horseNameInput[kHorseNameCapacity] = {};
		char s_horseBaseName[64] = {};
		char s_pendingHorseName[kHorseNameCapacity] = {};
		HorseOwnership::NameInfo s_currentHorseInfo;
		HorseOwnership::StableHorseInfo s_targetHorseInfo;
		bool s_targetHorseValid = false;
		std::vector<HorseOwnership::StableHorseInfo> s_stableRows;
		bool s_raceReady = false, s_raceApplyPending = false;
		bool s_spawnPending = false;
		UInt32 s_recoverPending = 0;
		UInt32 s_pendingSpawnFormID = 0, s_pendingSpawnRefID = 0, s_pendingDeliveryFee = 0;
		char s_pendingSpawnName[64] = {};
		unsigned s_racePage = 0;
		bool s_raceSetupRequested=false, s_raceSetupOpen=false, s_raceStartPending=false, s_raceKindPending=false;
		bool s_arenaPending=false;
		Racing::StartRequest s_raceSetup, s_pendingStart;
		unsigned s_raceMode=0, s_raceSetupRow=0;
		//the setup page's own rows, the roster rows follow them
		constexpr unsigned kRaceSetupRows = 9;
		constexpr unsigned kRaceChoices=128;
		struct RaceVehicleChoice { unsigned base=0; Racing::VehicleKind kind=Racing::InvalidVehicle; char name[64]{}; };
		RaceVehicleChoice s_raceChoices[kRaceChoices];
		unsigned s_raceChoiceCount=0, s_raceRoster[7]{};
		Racing::VehicleKind s_raceKind=Racing::Cars;
		unsigned s_raceCourse=0;
		RaceSettings::Values s_racePreview, s_raceSaved, s_pendingRace;
		constexpr unsigned kRacePageStart[] = {0, 5, 8, 12};
		constexpr unsigned kRacePageCount[] = {5, 3, 2 + RaceSettings::kAnnouncerRows, 3, 0};
		constexpr unsigned kHordePage = 4;
		const char* const kRacePages[] = { "SETUP", "HAZARDS", "SOUND", "CROWD", "HORDE" };
		constexpr unsigned kRacePageTotal = sizeof kRacePages / sizeof *kRacePages;
		bool s_applyPending = false;
		ClosePromptPolicy::State s_closePrompt;
		ResetPromptPolicy::State s_resetPrompt;
		bool s_insanePromptOpen = false;
		unsigned s_insanePromptFocus = 0;
		UInt8 s_insanePending = 0; //1 enable, 2 disable, applied on main game tick
		bool s_pendingGlobal = false;
		UInt32 s_pendingFormID = 0;
		char s_pendingSection[96] = {};
		Config s_pendingConfig;
		char s_status[96] = {};
		ImGuiContext* s_context = nullptr;
		ImFont* s_font = nullptr;
		ImFont* s_bigFont = nullptr;
		void* s_device = nullptr;
		NiDX9Renderer* s_resetOwner = nullptr;
		bool s_resetPending = false;
		void* s_retryDevice = nullptr;
		DWORD s_lastRendererAttempt = 0;
		constexpr DWORD kRendererRetryMs = 3000;
		LARGE_INTEGER s_clockFrequency = {};
		LARGE_INTEGER s_lastFrame = {};

		char __cdecl FrameCleanupHook()
		{
			char result = ((char(__cdecl*)())s_frameCleanupDetour.GetOverwrittenAddr())();
			DrawQueued();
			return result;
		}

		void InitFrameHook()
		{
			if (s_frameHookAttempted) return;
			s_frameHookAttempted = true;
			s_frameHookReady = s_frameCleanupDetour.ReplaceCall(
				0xB6B737, (UInt32)FrameCleanupHook);
			Log("config ui: late frame hook %u installed", s_frameHookReady ? 1u : 0u);
		}

		float GlobalValue(const Config& config, const GlobalSettingDef& def)
		{
			if (def.floatMember) return config.*def.floatMember;
			if (def.uintMember) return (float)(config.*def.uintMember);
			if (def.boolMember) return config.*def.boolMember ? 1.0f : 0.0f;
			return 0;
		}

		void SetGlobalValue(Config& config, const GlobalSettingDef& def, float value)
		{
			if (def.floatMember) config.*def.floatMember = value;
			else if (def.uintMember) config.*def.uintMember = (UInt32)(value + 0.5f);
			else if (def.boolMember) config.*def.boolMember = value >= 0.5f;
		}

		void ConfigToGlobalValues(const Config& config,
			float values[kGlobalCategoryCount][kGlobalRows])
		{
			memset(values, 0, sizeof(float) * kGlobalCategoryCount * kGlobalRows);
			for (UInt32 category = 0; category < kGlobalCategoryCount; category++)
				for (UInt32 setting = 0; setting < kGlobalSettingCounts[category]; setting++)
					values[category][setting] = GlobalValue(config,
						kGlobalSettings[category][setting]);
		}

		void GlobalValuesToConfig(const float values[kGlobalCategoryCount][kGlobalRows],
			Config& config)
		{
			for (UInt32 category = 0; category < kGlobalCategoryCount; category++)
				for (UInt32 setting = 0; setting < kGlobalSettingCounts[category]; setting++)
					SetGlobalValue(config, kGlobalSettings[category][setting],
						values[category][setting]);
		}

		bool GlobalValuesDiffer(const float values[kGlobalCategoryCount][kGlobalRows],
			const Config& config)
		{
			for (UInt32 category = 0; category < kGlobalCategoryCount; category++)
				for (UInt32 setting = 0; setting < kGlobalSettingCounts[category]; setting++) {
					const GlobalSettingDef& def = kGlobalSettings[category][setting];
					float range = def.setting.maximum - def.setting.minimum;
					if (fabsf(values[category][setting] - GlobalValue(config, def))
						> range * 0.00001f) return true;
				}
			return false;
		}

		bool GlobalPreviewModified()
		{
			for (UInt32 category = 0; category < kGlobalCategoryCount; category++)
				for (UInt32 setting = 0; setting < kGlobalSettingCounts[category]; setting++) {
					const SettingDef& def = kGlobalSettings[category][setting].setting;
					float range = def.maximum - def.minimum;
					if (fabsf(s_globalPreview[category][setting]
						- s_globalAuthored[category][setting]) > range * 0.00001f)
						return true;
				}
			return false;
		}

		bool GlobalSelected()
		{
			return s_selectedVehicle < s_vehicleRows.size()
				&& s_vehicleRows[s_selectedVehicle].global;
		}

		UInt32 ActiveCategoryCount()
		{
			if (GlobalSelected()) return kGlobalMenuCategories;
			UInt32 count = 0;
			if (s_selectedVehicle < s_vehicleRows.size())
				ProfileSettings(s_vehicleRows[s_selectedVehicle].authored, count);
			return count ? kVehicleCategoryCount : kCategoryCount;
		}

		bool ProfileSettingsSelected()
		{
			return !GlobalSelected() && s_selectedCategory == kWeaponsCategory
				&& ActiveCategoryCount() == kVehicleCategoryCount;
		}

		UInt32 SettingCountIn(UInt32 category)
		{
			if (s_selectedVehicle >= s_vehicleRows.size()) return 0;
			if (GlobalSelected()) return category < kGlobalCategoryCount ? kGlobalSettingCounts[category] : 0;
			if (category == kWeaponsCategory && ActiveCategoryCount() == kVehicleCategoryCount) {
				UInt32 count = 0;
				ProfileSettings(s_vehicleRows[s_selectedVehicle].authored, count);
				return count;
			}
			return category < kCategoryCount ? VehicleSettingCount(category, s_vehicleRows[s_selectedVehicle].authored) : 0;
		}

		UInt32 ActiveSettingCount()
		{
			return SettingCountIn(s_selectedCategory);
		}

		const GlobalSettingDef* FindWeaponSetting(const char* key)
		{
			for (const auto& def : kWeaponSettings)
				if (!_stricmp(key, def.key)) return &def;
			return nullptr;
		}

		const GlobalSettingDef* FindGlobalSetting(const char* section, const char* key)
		{
			if (!section || !key) return nullptr;
			if (!_stricmp(section, "Weapons")) return FindWeaponSetting(key);
			for (UInt32 category = 0; category < kGlobalCategoryCount; category++)
				for (UInt32 setting = 0; setting < kGlobalSettingCounts[category]; setting++) {
					const GlobalSettingDef& def = kGlobalSettings[category][setting];
					if (!_stricmp(section, def.section) && !_stricmp(key, def.key)) return &def;
				}
			return nullptr;
		}

		SettingDef ResolveSetting(UInt32 category, UInt32 setting, const Config& config, const Config& shipped,
			const Config& saved)
		{
			SettingDef resolved = kSettings[category][setting];
			if (category == 0 && setting == 0) {
				VehicleTorqueLimits limits = GetVehicleTorqueLimits(config);
				resolved.minimum = limits.minimum;
				resolved.maximum = limits.maximum;
			}
			else if (category == 0 && setting == 1) {
				float simulationMinimum = IsPedalBike(config) ? 70.0f : 560.0f;
				float reverseMinimum = config.reverseMax + 1.0f;
				resolved.minimum = reverseMinimum > simulationMinimum
					? reverseMinimum : simulationMinimum;
			}
			//the values a vehicle ships and runs with are always inside its own row
			for (const Config* own : {&shipped, &saved}) {
				float value = own->*kMembers[category][setting];
				if (!std::isfinite(value)) continue;
				if (value < resolved.minimum) resolved.minimum = value;
				if (value > resolved.maximum) resolved.maximum = value;
			}
			return resolved;
		}

		struct PerformanceEstimate
		{
			float requestedTorque = 0;
			float effectiveTorque = 0;
			float launchG = 0;
			float gearLimit = 0;
			bool torqueLimited = false;
			bool gripLimited = false;
			bool gearingLimited = false;
			bool drivetrain = true;
		};

		PerformanceEstimate EstimatePerformance(const Config& config)
		{
			PerformanceEstimate estimate;
			estimate.drivetrain = !config.deckPropulsion && !config.boat;
			float minimumMass = config.bicycle ? 15.0f : 100.0f;
			float mass = config.mass > minimumMass ? config.mass : minimumMass;
			float wheelRadius = config.wheelRadR / 70.0f;
			if (wheelRadius < 0.05f) wheelRadius = 0.05f;
			float firstRatio = config.gearRatio[0] * config.finalDrive;
			estimate.requestedTorque = config.engineTorque;
			if (estimate.requestedTorque <= 0 && firstRatio > 0.01f) {
				float targetAcceleration = Clamp(config.maxForceX * 0.95f, 6.0f, 10.0f);
				estimate.requestedTorque = mass * targetAcceleration * wheelRadius
					/ (firstRatio * 0.90f);
			}
			VehicleTorqueLimits limits = GetVehicleTorqueLimits(config);
			estimate.effectiveTorque = Clamp(estimate.requestedTorque,
				limits.minimum, limits.maximum);
			estimate.torqueLimited = fabsf(estimate.effectiveTorque
				- estimate.requestedTorque) > 0.01f;
			if (!estimate.drivetrain || firstRatio <= 0.01f || mass <= 0) return estimate;
			float driveForce = estimate.effectiveTorque * 0.72f
				* firstRatio * 0.90f / wheelRadius;
			float frontDistance = EffectiveDynamicsFrontDistance(config);
			float rearDistance = EffectiveDynamicsRearDistance(config);
			float wheelbase = frontDistance + rearDistance;
			float rearShare = wheelbase > 0 ? frontDistance / wheelbase : 0.5f;
			float gripForce = mass * 9.81f * rearShare
				* Clamp(config.gripHard, 0.05f, 3.0f);
			estimate.gripLimited = driveForce > gripForce;
			float launchForce = estimate.gripLimited ? gripForce : driveForce;
			float rollingForce = mass * 9.81f * 0.015f;
			estimate.launchG = (launchForce - rollingForce) / mass / 9.81f;
			if (estimate.launchG < 0 || !std::isfinite(estimate.launchG))
				estimate.launchG = 0;
			UInt32 gearCount = config.directDrive ? 1 : config.gears;
			if (gearCount < 1) gearCount = 1;
			else if (gearCount > DrivingDynamics::kMaxGears)
				gearCount = DrivingDynamics::kMaxGears;
			float highRatio = config.gearRatio[gearCount - 1] * config.finalDrive;
			if (highRatio > 0.01f && config.engineRedlineRPM > 0) {
				estimate.gearLimit = DrivingDynamics::RPMToOmega(config.engineRedlineRPM)
					* wheelRadius / highRatio * 70.0f;
				estimate.gearingLimited = config.topSpeed > estimate.gearLimit;
			}
			return estimate;
		}

		bool KeyPressed(UInt32 scancode)
		{
			return scancode < 256 && s_keys[scancode] && !s_prevKeys[scancode];
		}

		bool PadButtonPressed(WORD mask)
		{
			return !s_padCaptureRelease && (s_pad.wButtons & mask) && !(s_prevPad.wButtons & mask);
		}

		bool PadCaptureHeld(const XINPUT_GAMEPAD_EX& pad)
		{
			return pad.wButtons != 0
				|| pad.bLeftTrigger > RideControls::kTriggerIntent
				|| pad.bRightTrigger > RideControls::kTriggerIntent;
		}

		bool Nav(MenuNav::Action action) { return s_nav.Fired(action); }

		//the back press's release stays with the menu, so it never reaches the game once the menu shuts
		void ConsumeBack()
		{
			const MenuNav::Binding& back = MenuNav::Bound(MenuNav::Action::Back);
			s_blockEscapeRelease = KeyPressed(back.key);
			s_blockPadRelease = PadButtonPressed(back.button);
		}

		void ReleaseRenderer()
		{
			ConfigMenuRenderer::Release();
			NativeUI::Release();
			s_device = nullptr;
			if (s_context) {
				ImGui::SetCurrentContext(s_context);
				ImGui::DestroyContext(s_context);
			}
			s_context = nullptr;
			s_font = nullptr;
			s_bigFont = nullptr;
			MenuDraw::SetFonts(nullptr, nullptr);
			s_initialized = false;
		}

		bool OnDeviceReset(bool before, void* owner)
		{
			if (owner != s_resetOwner) return true;
			s_resetPending = before;
			//on d3d9ex the atlas and native ui textures are default pool, which a reset refuses to keep
			if (before && RenderDeviceEx()) ReleaseRenderer();
			else if (before) ConfigMenuRenderer::ReleaseStateBlock();
			else s_retryDevice = nullptr;
			return true;
		}

		bool InitRenderer(NiDX9Renderer* renderer)
		{
			void* device = renderer->device;
			if (renderer != s_resetOwner) {
				ThisCall<UInt32>(0x86BAE0, renderer, OnDeviceReset, renderer);
				s_resetOwner = renderer;
				s_resetPending = false;
				s_retryDevice = nullptr;
			}
			if (s_resetPending) return false;
			if (s_initialized && device == s_device) return true;
			DWORD now = GetTickCount();
			if (device == s_retryDevice && now - s_lastRendererAttempt < kRendererRetryMs) return false;
			s_retryDevice = device;
			s_lastRendererAttempt = now;
			if (s_initialized) ReleaseRenderer();

			IMGUI_CHECKVERSION();
			s_context = ImGui::CreateContext();
			if (!s_context) return false;
			ImGui::SetCurrentContext(s_context);
			ImGuiIO& io = ImGui::GetIO();
			io.IniFilename = nullptr;
			io.LogFilename = nullptr;
			io.BackendRendererName = "drivables_d3d9_up";
			io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
			ImFontConfig fontConfig;
			fontConfig.SizePixels = 36.0f;
			fontConfig.OversampleH = 2;
			fontConfig.OversampleV = 2;
			fontConfig.PixelSnapH = true;
			char fontPath[MAX_PATH] = {};
			const char* loadedPath = nullptr;
			GetModuleFileNameA(nullptr, fontPath, MAX_PATH);
			if (char* slash = strrchr(fontPath, '\\')) {
				*slash = '\0';
				strcat_s(fontPath,
					"\\Data\\fonts\\Drivables\\Gothic821Condensed-Regular.otf");
				s_font = io.Fonts->AddFontFromFileTTF(fontPath, 36.0f, &fontConfig);
				if (s_font) loadedPath = fontPath;
			}
			if (s_font) Log("config ui: font Gothic 821 Condensed loaded");
			else if ((s_font = io.Fonts->AddFontFromFileTTF(
				"C:\\Windows\\Fonts\\bahnschrift.ttf", 36.0f, &fontConfig))) loadedPath = "C:\\Windows\\Fonts\\bahnschrift.ttf";
			if (!s_font && (s_font = io.Fonts->AddFontFromFileTTF(
				"C:\\Windows\\Fonts\\ARIALN.TTF", 36.0f, &fontConfig))) loadedPath = "C:\\Windows\\Fonts\\ARIALN.TTF";
			if (!s_font) s_font = io.Fonts->AddFontDefault(&fontConfig);
			//only the countdown's characters at display size, a 36 px glyph blows up blurred
			static const ImWchar kCountdownGlyphs[] = { '0', '9', 'G', 'G', 'O', 'O', 0 };
			ImFontConfig bigConfig;
			bigConfig.SizePixels = 160.0f;
			s_bigFont = loadedPath ? io.Fonts->AddFontFromFileTTF(loadedPath, 160.0f, &bigConfig, kCountdownGlyphs) : nullptr;
			io.FontDefault = s_font;
			MenuDraw::SetFonts(s_font, s_bigFont);
			unsigned char* pixels = nullptr;
			int width = 0, height = 0;
			io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
			void* textureID = nullptr;
			if (!ConfigMenuRenderer::Init(device, pixels, width, height, textureID)) {
				ReleaseRenderer();
				return false;
			}
			io.Fonts->SetTexID((ImTextureID)(uintptr_t)textureID);
			NativeUI::SetDevice(device);
			s_device = device;
			s_initialized = true;
			s_retryDevice = nullptr;
			QueryPerformanceFrequency(&s_clockFrequency);
			QueryPerformanceCounter(&s_lastFrame);
			Log("config ui: renderer initialized, imgui %s, d3d9ex %d", ImGui::GetVersion(), RenderDeviceEx());
			return true;
		}

		void ConfigToValues(const Config& config,
			float values[kVehicleCategoryCount][kSettingCount])
		{
			for (UInt32 category = 0; category < kCategoryCount; category++)
				for (UInt32 setting = 0; setting < kSettingCounts[category]; setting++)
					values[category][setting] = VehicleSettingApplies(category, setting, config)
						? config.*kMembers[category][setting]
						: 0;
			UInt32 count;
			const auto* defs = ProfileSettings(config, count);
			for (UInt32 setting = 0; setting < kSettingCount; ++setting)
				values[kWeaponsCategory][setting] = setting < count ? GlobalValue(config, defs[setting]) : 0;
		}

		void ValuesToConfig(const float values[kVehicleCategoryCount][kSettingCount], Config& config)
		{
			for (UInt32 category = 0; category < kCategoryCount; category++)
				for (UInt32 setting = 0; setting < kSettingCounts[category]; setting++)
					if (VehicleSettingApplies(category, setting, config))
						config.*kMembers[category][setting] = values[category][setting];
			UInt32 count;
			const auto* defs = ProfileSettings(config, count);
			for (UInt32 setting = 0; setting < count; ++setting)
				SetGlobalValue(config, defs[setting], values[kWeaponsCategory][setting]);
		}

		bool ValuesDiffer(const float values[kVehicleCategoryCount][kSettingCount],
			const Config& config)
		{
			for (UInt32 category = 0; category < kCategoryCount; category++)
				for (UInt32 setting = 0; setting < kSettingCounts[category]; setting++) {
					if (!VehicleSettingApplies(category, setting, config)) continue;
					float range = kSettings[category][setting].maximum
						- kSettings[category][setting].minimum;
					if (fabsf(values[category][setting]
						- config.*kMembers[category][setting]) > range * 0.00001f)
						return true;
				}
			UInt32 count;
			const auto* defs = ProfileSettings(config, count);
			for (UInt32 setting = 0; setting < count; ++setting)
				if (values[kWeaponsCategory][setting] != GlobalValue(config, defs[setting])) return true;
			return false;
		}

		const char* ProfileSaveStatus(bool ridingThis, const Config& previous, const Config& saved)
		{
			float savedValues[kVehicleCategoryCount][kSettingCount] = {};
			ConfigToValues(saved, savedValues);
			if (!ValuesDiffer(savedValues, previous)) return "SAVED";
			if (!ridingThis) return "SAVED - ACTIVE NEXT MOUNT";
			Config liveOnly = previous;
			bool liveCamera = false;
			for (UInt32 setting = 0; setting < kSettingCounts[kVehicleCameraCategory]; setting++) {
				if (!VehicleSettingApplies(kVehicleCameraCategory, setting, saved)) continue;
				float range = kSettings[kVehicleCameraCategory][setting].maximum
					- kSettings[kVehicleCameraCategory][setting].minimum;
				float before = previous.*kMembers[kVehicleCameraCategory][setting];
				float after = saved.*kMembers[kVehicleCameraCategory][setting];
				if (fabsf(before - after) > range * 0.00001f) liveCamera = true;
				liveOnly.*kMembers[kVehicleCameraCategory][setting] = after;
			}
			bool liveHover = UsesHoverBikeThrusters(saved)
				&& (fabsf(previous.hoverHopHangTime - saved.hoverHopHangTime) > 0.0001f
					|| fabsf(previous.hoverObstacleSpeed - saved.hoverObstacleSpeed) > 0.0001f
					|| fabsf(previous.hoverDodgeDistance - saved.hoverDodgeDistance) > 0.0001f
					|| fabsf(previous.hoverDodgeCooldown - saved.hoverDodgeCooldown) > 0.0001f);
			bool liveWeapons = UsesRotorcraftPresentation(saved)
				&& (previous.vertibirdGun != saved.vertibirdGun
					|| previous.vertibirdPayload != saved.vertibirdPayload);
			bool liveGunner = UsesTankTurret(saved)
				&& previous.requireCompanionGunner != saved.requireCompanionGunner;
			if (!liveCamera && !liveHover && !liveWeapons && !liveGunner)
				return "SAVED - ACTIVE NEXT MOUNT";

			if (UsesHoverBikeThrusters(saved)) {
				liveOnly.hoverHopHangTime = saved.hoverHopHangTime;
				liveOnly.hoverObstacleSpeed = saved.hoverObstacleSpeed;
				liveOnly.hoverDodgeDistance = saved.hoverDodgeDistance;
				liveOnly.hoverDodgeCooldown = saved.hoverDodgeCooldown;
			}
			if (UsesRotorcraftPresentation(saved)) {
				liveOnly.vertibirdGun = saved.vertibirdGun;
				liveOnly.vertibirdPayload = saved.vertibirdPayload;
			}
			if (UsesTankTurret(saved))
				liveOnly.requireCompanionGunner = saved.requireCompanionGunner;

			if (!ValuesDiffer(savedValues, liveOnly))
				return "SAVED - APPLIED TO CURRENT RIDE";
			if (liveHover)
				return liveCamera ? "SAVED - HOVER & CAMERA LIVE. OTHER HANDLING NEXT MOUNT"
								  : "SAVED - HOVER LIVE. OTHER HANDLING NEXT MOUNT";
			if (liveWeapons)
				return liveCamera ? "SAVED - WEAPONS & CAMERA LIVE. HANDLING NEXT MOUNT"
								  : "SAVED - WEAPONS LIVE. HANDLING NEXT MOUNT";
			if (liveGunner)
				return liveCamera ? "SAVED - GUNNER & CAMERA LIVE. OTHER HANDLING NEXT MOUNT"
								  : "SAVED - GUNNER LIVE. OTHER HANDLING NEXT MOUNT";
			return "SAVED - CAMERA LIVE. OTHER HANDLING NEXT MOUNT";
		}

		bool PreviewModified()
		{
			return s_selectedVehicle < s_vehicleRows.size() && ValuesDiffer(s_preview, s_vehicleRows[s_selectedVehicle].authored);
		}

		void LoadVehiclePreview(const VehicleRow& row)
		{
			memcpy(s_preview, row.draft, sizeof(s_preview));
			ConfigToValues(row.authored, s_authored);
		}

		void StoreCurrentDraft()
		{
			if (s_selectedVehicle >= s_vehicleRows.size()) return;
			if (s_vehicleRows[s_selectedVehicle].global) return;
			memcpy(s_vehicleRows[s_selectedVehicle].draft, s_preview, sizeof(s_preview));
		}

		bool ContainsInsensitive(const char* text, const char* query)
		{
			if (!query || !*query) return true;
			if (!text) return false;
			size_t queryLength = strlen(query);
			for (const char* at = text; *at; at++)
				if (!_strnicmp(at, query, queryLength)) return true;
			return false;
		}

		bool VehicleMatches(const VehicleRow& row)
		{
			return ContainsInsensitive(row.name, s_search)
				|| ContainsInsensitive(row.family, s_search)
				|| ContainsInsensitive(row.section, s_search);
		}

		SInt32 FilterPosition(UInt32 vehicleIndex)
		{
			for (UInt32 index = 0; index < s_filteredRows.size(); index++)
				if (s_filteredRows[index] == vehicleIndex) return (SInt32)index;
			return -1;
		}

		void KeepSelectionVisible()
		{
			SInt32 position = FilterPosition(s_selectedVehicle);
			if (position < 0) return;
			UInt32 index = (UInt32)position;
			if (index < s_vehicleScroll) s_vehicleScroll = index;
			else if (index >= s_vehicleScroll + kVisibleVehicleRows)
				s_vehicleScroll = index - kVisibleVehicleRows + 1;
		}

		void SelectVehicle(UInt32 index);

		void RebuildFilter()
		{
			s_filteredRows.clear();
			s_filteredRows.reserve(s_vehicleRows.size());
			for (UInt32 index = 0; index < s_vehicleRows.size(); index++)
				if (VehicleMatches(s_vehicleRows[index])) s_filteredRows.push_back(index);
			if (!s_filteredRows.empty() && FilterPosition(s_selectedVehicle) < 0)
				SelectVehicle(s_filteredRows[0]);
			UInt32 maximum = s_filteredRows.size() > kVisibleVehicleRows
				? (UInt32)s_filteredRows.size() - kVisibleVehicleRows : 0;
			if (s_vehicleScroll > maximum) s_vehicleScroll = maximum;
			KeepSelectionVisible();
		}

		void GarageSearchChanged();

		void AppendSearch(char character)
		{
			size_t length = strlen(s_search);
			if (!character || length + 1 >= sizeof(s_search)) return;
			s_search[length] = character;
			s_search[length + 1] = '\0';
			GarageSearchChanged();
		}

		void UpdateSearchInput()
		{
			if (!s_searchFocused) return;
			if (KeyPressed(kKeyBackspace)) {
				size_t length = strlen(s_search);
				if (length) {
					s_search[length - 1] = '\0';
					GarageSearchChanged();
				}
			}
			static const struct { UInt8 scan; char character; } keys[] = {
				{ 0x10, 'Q' }, { 0x11, 'W' }, { 0x12, 'E' }, { 0x13, 'R' },
				{ 0x14, 'T' }, { 0x15, 'Y' }, { 0x16, 'U' }, { 0x17, 'I' },
				{ 0x18, 'O' }, { 0x19, 'P' }, { 0x1E, 'A' }, { 0x1F, 'S' },
				{ 0x20, 'D' }, { 0x21, 'F' }, { 0x22, 'G' }, { 0x23, 'H' },
				{ 0x24, 'J' }, { 0x25, 'K' }, { 0x26, 'L' }, { 0x2C, 'Z' },
				{ 0x2D, 'X' }, { 0x2E, 'C' }, { 0x2F, 'V' }, { 0x30, 'B' },
				{ 0x31, 'N' }, { 0x32, 'M' },
				{ 0x02, '1' }, { 0x03, '2' }, { 0x04, '3' }, { 0x05, '4' },
				{ 0x06, '5' }, { 0x07, '6' }, { 0x08, '7' }, { 0x09, '8' },
				{ 0x0A, '9' }, { 0x0B, '0' }, { 0x39, ' ' }
			};
			for (auto& key : keys)
				if (KeyPressed(key.scan)) AppendSearch(key.character);
		}

		void BeginHorseName(const HorseOwnership::NameInfo& info)
		{
			s_horseNameRefID = info.refID;
			strncpy_s(s_horseBaseName, info.baseName, _TRUNCATE);
			strncpy_s(s_horseNameInput, info.customName, _TRUNCATE);
			s_horseHadCustomName = info.customName[0] != 0;
			s_plateEdit = false;
			s_horseNameOpen = true;
			s_searchFocused = false;
			s_keyCaptureSetting = -1;
			s_dragSetting = -1;
			s_status[0] = 0;
		}

		void BeginPlate(UInt32 vehicle, const char* text)
		{
			s_horseNameRefID = vehicle;
			s_horseBaseName[0] = 0;
			strncpy_s(s_horseNameInput, text, _TRUNCATE);
			s_horseHadCustomName = false;
			s_plateEdit = true;
			s_horseNameOpen = true;
			s_searchFocused = false;
			s_keyCaptureSetting = -1;
			s_dragSetting = -1;
			s_status[0] = 0;
		}

		void CancelHorseName()
		{
			s_horseNameOpen = false;
			s_horseNameRefID = 0;
			s_horseNameInput[0] = 0;
			s_horseBaseName[0] = 0;
			s_horseHadCustomName = false;
			strncpy_s(s_status, s_plateEdit ? "PLATE UNCHANGED" : "MOUNT NAME UNCHANGED", _TRUNCATE);
			s_plateEdit = false;
			if (s_horseRenameStandalone) {
				s_horseRenameStandalone = false;
				s_blockMouseRelease = s_blockEscapeRelease = s_blockPadRelease = true;
				s_quietClose = true;
				Close();
			}
		}

		void QueueHorseName(const char* name)
		{
			if (!s_horseNameRefID) return;
			s_pendingHorseNameRefID = s_horseNameRefID;
			strncpy_s(s_pendingHorseName, name ? name : "", _TRUNCATE);
			s_horseNamePending = true;
			s_platePending = s_plateEdit;
			s_plateEdit = false;
			s_horseNameOpen = false;
			s_horseNameRefID = 0;
			s_horseNameInput[0] = 0;
			s_horseBaseName[0] = 0;
			s_horseHadCustomName = false;
			strncpy_s(s_status, s_platePending ? "LETTERING THE PLATE..." : "SAVING MOUNT NAME...", _TRUNCATE);
		}

		void AppendHorseName(char character)
		{
			size_t length = strlen(s_horseNameInput);
			if (!character || length + 1 >= sizeof(s_horseNameInput)) return;
			if (s_plateEdit) {
				if (length >= kPlateLength) return;
				character = (char)toupper((unsigned char)character);
			}
			if (character == ' ' && (!length || s_horseNameInput[length - 1] == ' ')) return;
			s_horseNameInput[length] = character;
			s_horseNameInput[length + 1] = 0;
		}

		void UpdateHorseNameInput()
		{
			if (Nav(MenuNav::Action::Back)) {
				CancelHorseName();
				return;
			}
			if (KeyPressed(kKeyEnter) || PadButtonPressed(kXboxMask_BUTTON_A)) {
				if (s_horseNameInput[0] || s_plateEdit) QueueHorseName(s_horseNameInput);
				return;
			}
			if (KeyPressed(kKeyBackspace)) {
				size_t length = strlen(s_horseNameInput);
				if (length) s_horseNameInput[length - 1] = 0;
			}
			if (KeyPressed(0xD3)) s_horseNameInput[0] = 0; //delete
			bool upper = s_keys[0x2A] || s_keys[0x36];
			static const struct { UInt8 scan; char lower; } letters[] = {
				{ 0x10, 'q' }, { 0x11, 'w' }, { 0x12, 'e' }, { 0x13, 'r' },
				{ 0x14, 't' }, { 0x15, 'y' }, { 0x16, 'u' }, { 0x17, 'i' },
				{ 0x18, 'o' }, { 0x19, 'p' }, { 0x1E, 'a' }, { 0x1F, 's' },
				{ 0x20, 'd' }, { 0x21, 'f' }, { 0x22, 'g' }, { 0x23, 'h' },
				{ 0x24, 'j' }, { 0x25, 'k' }, { 0x26, 'l' }, { 0x2C, 'z' },
				{ 0x2D, 'x' }, { 0x2E, 'c' }, { 0x2F, 'v' }, { 0x30, 'b' },
				{ 0x31, 'n' }, { 0x32, 'm' }
			};
			for (const auto& key : letters)
				if (KeyPressed(key.scan))
					AppendHorseName(upper ? key.lower - 'a' + 'A' : key.lower);
			static const struct { UInt8 scan; char character; } other[] = {
				{ 0x02, '1' }, { 0x03, '2' }, { 0x04, '3' }, { 0x05, '4' },
				{ 0x06, '5' }, { 0x07, '6' }, { 0x08, '7' }, { 0x09, '8' },
				{ 0x0A, '9' }, { 0x0B, '0' }, { 0x0C, '-' }, { 0x28, '\'' },
				{ 0x34, '.' }, { 0x39, ' ' }
			};
			for (const auto& key : other)
				if (KeyPressed(key.scan)) AppendHorseName(key.character);
		}

		bool ValidateCandidate(const Config& config, const Config& shipped, const Config& saved, char* reason,
			size_t reasonSize)
		{
			for (UInt32 category = 0; category < kCategoryCount; category++)
				for (UInt32 setting = 0; setting < kSettingCounts[category]; setting++) {
					if (!VehicleSettingApplies(category, setting, config)) continue;
					float value = config.*kMembers[category][setting];
					SettingDef def = ResolveSetting(category, setting, config, shipped, saved);
					if (!std::isfinite(value) || value < def.minimum || value > def.maximum) {
						if (category == 0 && setting == 0 && std::isfinite(value))
							snprintf(reason, reasonSize, "TORQUE RANGE IS %.0f TO %.0f N m",
								def.minimum, def.maximum);
						else snprintf(reason, reasonSize, "%s IS OUT OF RANGE", def.shortLabel);
						return false;
					}
				}
			UInt32 count;
			const auto* defs = ProfileSettings(config, count);
			for (UInt32 setting = 0; setting < count; ++setting) {
				const auto& def = defs[setting];
				float value = GlobalValue(config, def);
				if (!std::isfinite(value) || value < def.setting.minimum || value > def.setting.maximum) {
					snprintf(reason, reasonSize, "%s IS OUT OF RANGE", def.setting.shortLabel);
					return false;
				}
			}
			if (config.engineRedlineRPM <= config.engineIdleRPM) {
				strncpy_s(reason, reasonSize, "REDLINE MUST EXCEED IDLE", _TRUNCATE);
				return false;
			}
			if (config.steerMax < config.steerMin) {
				strncpy_s(reason, reasonSize, "STEERING LOCK IS BELOW STEER MIN", _TRUNCATE);
				return false;
			}
			return true;
		}

		bool ValidateGlobalCandidate(const Config& config, char* reason, size_t reasonSize)
		{
			for (UInt32 category = 0; category < kGlobalCategoryCount; category++)
				for (UInt32 setting = 0; setting < kGlobalSettingCounts[category]; setting++) {
					const GlobalSettingDef& def = kGlobalSettings[category][setting];
					float value = GlobalValue(config, def);
					if (!std::isfinite(value) || value < def.setting.minimum
						|| value > def.setting.maximum) {
						snprintf(reason, reasonSize, "%s IS OUT OF RANGE",
							def.setting.shortLabel);
						return false;
					}
				}
			return true;
		}

		const char* VehicleFamily(const Config& c)
		{
			if (c.monsterTruck) return "MONSTER TRUCK";
			if (c.tracked) return "TRACKED VEHICLE";
			if (c.boat) return "POWER BOAT";
			if (IsBalloon(c)) return "BALLOON";
			if (IsHangGlider(c)) return "HANG GLIDER";
			if (UsesRotorcraftPresentation(c)) return "ROTORCRAFT";
			if (IsVtolAircraft(c)) return "VTOL CRAFT";
			if (c.hoverBike) return "HOVER VEHICLE";
			if (c.bicycle) return "PEDAL CYCLE";
			if (c.motorcycle) return "MOTORCYCLE";
			if (c.humanPowered) return "HUMAN POWERED";
			if (c.deckPropulsion) return "RIDEABLE DECK";
			return "ROAD VEHICLE";
		}

		SInt32 StableRowIndex(UInt32 refID)
		{
			for (UInt32 i = 0; i < s_stableRows.size(); i++)
				if (s_stableRows[i].name.refID == refID) return (SInt32)i;
			return -1;
		}

		void RefreshHorseStableInfo()
		{
			s_stableRows.clear();
			UInt32 count = HorseOwnership::StableHorseCount();
			s_stableRows.resize(count);
			count = HorseOwnership::GetStableHorses(s_stableRows.data(), count);
			s_stableRows.resize(count);
			s_currentHorseInfo = HorseOwnership::NameInfo();
			for (const HorseOwnership::StableHorseInfo& info : s_stableRows) {
				if (info.active) {
					s_currentHorseInfo = info.name;
				}
			}
			s_targetHorseValid = HorseOwnership::GetHorseInfo(
				s_horseTargetRefID, s_targetHorseInfo);
			if (StableRowIndex(s_selectedStableRefID) < 0) {
				s_selectedStableRefID = HorseOwnership::ActiveHorseRefID();
				if (StableRowIndex(s_selectedStableRefID) < 0)
					s_selectedStableRefID = s_stableRows.empty()
						? 0 : s_stableRows.front().name.refID;
			}
			SInt32 selected = StableRowIndex(s_selectedStableRefID);
			if (selected >= 0) {
				UInt32 row = (UInt32)selected;
				if (row < s_stableScroll) s_stableScroll = row;
				else if (row >= s_stableScroll + kVisibleStableRows)
					s_stableScroll = row - kVisibleStableRows + 1;
			}
			UInt32 maximum = s_stableRows.size() > kVisibleStableRows
				? (UInt32)s_stableRows.size() - kVisibleStableRows : 0;
			if (s_stableScroll > maximum) s_stableScroll = maximum;
		}

		void BeginHorseStable()
		{
			RefreshHorseStableInfo();
			if (s_targetHorseValid && s_targetHorseInfo.stabled)
				s_selectedStableRefID = s_targetHorseInfo.name.refID;
			s_searchFocused = false;
			s_keyCaptureSetting = -1;
			s_dragSetting = -1;
			s_status[0] = 0;
		}

		void QueueHorseStableAction(HorseStableAction action, UInt32 refID)
		{
			if (action == kHorseStableNone || !refID
				|| s_pendingStableAction != kHorseStableNone) return;
			s_pendingStableAction = action;
			s_pendingStableRefID = refID;
			strncpy_s(s_status, "UPDATING STABLE...", _TRUNCATE);
		}

		void SelectRiddenVehicle()
		{
			UInt32 profile = GetRiddenProfile();
			if (!profile) return;
			for (UInt32 index = 0; index < s_vehicleRows.size(); ++index)
				if (!s_vehicleRows[index].global && s_vehicleRows[index].formID == profile) {
					SelectVehicle(index);
					KeepSelectionVisible();
					Log("config ui: selected ridden profile %08X", profile);
					return;
				}
		}

		struct RowKey {
			UInt32 formID = 0, refID = 0;
			bool global = false;
		};

		RowKey KeyOf(UInt32 index)
		{
			if (index >= s_vehicleRows.size()) return {};
			const VehicleRow& row = s_vehicleRows[index];
			return {row.formID, row.refID, row.global};
		}

		//an owned copy and the catalogue row of its base stand in for each other
		UInt32 FindRow(const RowKey& key, UInt32 fallback)
		{
			bool loose = false;
			for (UInt32 i = 0; i < s_vehicleRows.size(); ++i) {
				const VehicleRow& row = s_vehicleRows[i];
				if (row.global != key.global || row.formID != key.formID) continue;
				if (row.refID == key.refID) return i;
				if (!loose) {
					fallback = i;
					loose = true;
				}
			}
			return fallback;
		}

		void BuildVehicleRows()
		{
			s_raceReady = Racing::GetSettings(s_raceSaved);
			s_racePreview = s_raceSaved;
			RefreshHorseStableInfo();
			const RowKey selected = KeyOf(s_selectedVehicle), garage = KeyOf(s_garageVehicle);
			s_vehicleRows.clear();
			UInt32 count = GetProfileCount();
			s_vehicleRows.reserve(count + 1);
			Config global;
			if (GetGlobalConfig(global)) {
				VehicleRow row;
				row.global = true;
				row.authored = global;
				strncpy_s(row.name, "Global Settings", _TRUNCATE);
				strncpy_s(row.section, "Global", _TRUNCATE);
				strncpy_s(row.family, "PLAYER OPTIONS", _TRUNCATE);
				s_vehicleRows.push_back(row);
				ConfigToGlobalValues(global, s_globalPreview);
				ConfigToGlobalValues(global, s_globalAuthored);
			}
			for (UInt32 index = 0; index < count; index++) {
				VehicleProfile profile;
				if (!GetProfile(index, profile)) continue;
				VehicleRow row;
				row.formID = profile.formID;
				row.shipped = profile.shipped;
				row.authored = profile.authored;
				ConfigToValues(profile.authored, row.draft);
				strncpy_s(row.name, profile.name, _TRUNCATE);
				strncpy_s(row.section, profile.section, _TRUNCATE);
				strncpy_s(row.family, VehicleFamily(profile.authored), _TRUNCATE);
				s_vehicleRows.push_back(row);
				GarageLiveries::Row liveries[4];
				unsigned liveryCount = GarageLiveries::Rows(profile.authored, profile.formID, profile.name, liveries, 4);
				for (unsigned livery = 0; livery < liveryCount; ++livery) {
					row.formID = liveries[livery].formID;
					strncpy_s(row.name, liveries[livery].name, _TRUNCATE);
					s_vehicleRows.push_back(row);
				}
			}
			const UInt32 first = !s_vehicleRows.empty() && s_vehicleRows[0].global ? 1 : 0;
			const UInt32 catalogue = static_cast<UInt32>(s_vehicleRows.size()) - first;
			std::vector<GarageAccess::View> views(catalogue);
			for (UInt32 j = 0; j < catalogue; ++j) views[j] = GarageAccess::Snapshot(s_vehicleRows[first + j].formID);
			static VehicleGarage::Row owned[VehicleGarage::kCapacity];
			static uint32_t owners[VehicleGarage::kCapacity];
			UInt32 ownedCount = VehicleGarage::GetOwnedRows(owned, VehicleGarage::kCapacity);
			for (UInt32 i = 0; i < ownedCount; ++i) {
				UInt32 source = catalogue;
				for (UInt32 j = 0; j < catalogue; ++j)
					if (s_vehicleRows[first + j].formID == owned[i].base) {
						source = j;
						break;
					}
				if (source == catalogue) {
					Config* profile = ProfileForForm(owned[i].base);
					for (UInt32 j = 0; profile && j < catalogue; ++j)
						if (ProfileForForm(s_vehicleRows[first + j].formID) == profile) {
							source = j;
							break;
						}
				}
				owners[i] = source;
			}
			std::vector<uint32_t> order(catalogue + ownedCount);
			order.resize(GarageAccess::Arrange(views.data(), catalogue, owners, ownedCount, order.data()));
			std::vector<VehicleRow> rows(s_vehicleRows.begin(), s_vehicleRows.begin() + first);
			rows.reserve(first + order.size());
			UInt32 group = catalogue, copy = 0;
			for (UInt32 slot : order) {
				if (slot < catalogue) {
					rows.push_back(s_vehicleRows[first + slot]);
					rows.back().access = views[slot];
					continue;
				}
				UInt32 i = slot - catalogue;
				copy = owners[i] == group ? copy + 1 : 1;
				group = owners[i];
				const VehicleRow& source = s_vehicleRows[first + owners[i]];
				rows.push_back(source);
				VehicleRow& row = rows.back();
				row.formID = owned[i].base;
				row.refID = owned[i].id;
				row.access = GarageAccess::Snapshot(row.formID, row.refID);
				sprintf_s(row.name, "%.43s (Owned %u)", source.name, copy);
			}
			s_vehicleRows.swap(rows);
			s_selectedVehicle = FindRow(selected, s_selectedVehicle);
			s_garageVehicle = FindRow(garage, s_garageVehicle);
			if (s_selectedVehicle >= s_vehicleRows.size()) s_selectedVehicle = 0;
			s_search[0] = '\0';
			s_searchFocused = false;
			s_vehicleScroll = 0;
			RebuildFilter();
			if (s_selectedCategory >= ActiveCategoryCount()) s_selectedCategory = 0;
			if (!s_vehicleRows.empty() && !s_vehicleRows[s_selectedVehicle].global)
				LoadVehiclePreview(s_vehicleRows[s_selectedVehicle]);
			else memset(s_preview, 0, sizeof(s_preview));
			s_status[0] = '\0';
			Log("config ui: opened with global settings and %u vehicle profiles", count);
		}

		//a page opens at its focused row, the scroll position belongs to the page it was made on
		void SelectCategory(UInt32 category)
		{
			if (category == s_selectedCategory) return;
			s_selectedCategory = category;
			s_rowWindow = ListWindow();
		}

		void SelectVehicle(UInt32 index)
		{
			if (index >= s_vehicleRows.size() || index == s_selectedVehicle) return;
			StoreCurrentDraft();
			s_selectedVehicle = index;
			s_rowWindow = ListWindow();
			if (s_selectedCategory >= ActiveCategoryCount()) s_selectedCategory = 0;
			KeepSelectionVisible();
			s_activeSetting = 0;
			s_dragSetting = -1;
			s_keyCaptureSetting = -1;
			if (!s_vehicleRows[index].global) LoadVehiclePreview(s_vehicleRows[index]);
			s_status[0] = '\0';
		}

		void WorkshopIniPath(char* output, size_t outputSize)
		{
			GetModuleFileNameA(nullptr, output, (DWORD)outputSize);
			if (char* slash = strrchr(output, '\\')) *slash = '\0';
			strcat_s(output, outputSize, "\\Data\\config\\NewVegasDrivables_workshop.ini");
		}

		void SettingsIniPath(char* output, size_t outputSize)
		{
			if (!UserSettings::ConfigPath(UserSettings::kFileName, output, outputSize)) output[0] = 0;
		}

		void FormatGlobalValue(char (&value)[32], const Config& config, const GlobalSettingDef& def)
		{
			if (def.floatMember) snprintf(value, sizeof(value), "%.9g", config.*def.floatMember);
			else if (def.uintMember) snprintf(value, sizeof(value), "%u", config.*def.uintMember);
			else snprintf(value, sizeof(value), "%u", config.*def.boolMember ? 1u : 0u);
		}

		//only keys that differ from the shipped NewVegasDrivables.ini are kept, weapons keep their own legacy block
		bool SaveGlobalOverride(const Config& config)
		{
			for (UInt32 category = 0; category < kGlobalCategoryCount; category++)
				for (UInt32 setting = 0; setting < kGlobalSettingCounts[category]; setting++) {
					const GlobalSettingDef& def = kGlobalSettings[category][setting];
					if (!def.section || !_stricmp(def.section, "Weapons")) continue;
					char value[32], shipped[32];
					FormatGlobalValue(value, config, def);
					FormatGlobalValue(shipped, s_shippedGlobal, def);
					if (s_shippedGlobalKnown && !strcmp(value, shipped)) UserSettings::Erase(def.section, def.key);
					else UserSettings::Put(def.section, def.key, value);
				}
			if (!UserSettings::Flush()) {
				Log("config ui: settings save failed");
				return false;
			}
			Log("config ui: global settings override saved");
			return true;
		}

		std::string Trim(const std::string& value)
		{
			size_t first = value.find_first_not_of(" \t\r");
			if (first == std::string::npos) return "";
			size_t last = value.find_last_not_of(" \t\r");
			return value.substr(first, last - first + 1);
		}

		bool ManagedKey(const std::string& key)
		{
			if (key == "fEngineIdleRPM" || FindWeaponSetting(key.c_str())) return true;
			for (const auto& def : kHoverSettings) if (key == def.key) return true;
			for (const auto& def : kTankSettings) if (key == def.key) return true;
			for (UInt32 category = 0; category < kCategoryCount; category++)
				for (UInt32 setting = 0; setting < kSettingCounts[category]; setting++)
					if (key == kOverrideKeys[category][setting]) return true;
			return false;
		}

		RawVehicleConfig* FindOverride(std::vector<RawVehicleConfig>& overrides,
			const char* section)
		{
			for (auto& entry : overrides)
				if (!_stricmp(entry.section.c_str(), section)) return &entry;
			return nullptr;
		}

		const RawVehicleConfig* FindOverride(const char* section)
		{
			for (auto& entry : s_overrides)
				if (!_stricmp(entry.section.c_str(), section)) return &entry;
			return nullptr;
		}

		void SetOverrideKey(RawVehicleConfig& profile, const char* key,
			const char* value)
		{
			for (auto& raw : profile.keys)
				if (raw.key == key) {
					raw.value = value;
					return;
				}
			profile.keys.push_back({ profile.section, key, value });
		}

		bool SaveProfileOverride(const char* section, const Config& config)
		{
			if (!section || !*section) return false;
			std::vector<RawVehicleConfig> next = s_overrides;
			RawVehicleConfig* profile = FindOverride(next, section);
			if (!profile) {
				next.push_back(RawVehicleConfig());
				profile = &next.back();
				profile->section = section;
			}
			profile->keys.clear();
			for (UInt32 category = 0; category < kCategoryCount; category++)
				for (UInt32 setting = 0; setting < kSettingCounts[category]; setting++) {
					if (!VehicleSettingApplies(category, setting, config)) continue;
					char value[32];
					snprintf(value, sizeof(value), "%.9g",
						config.*kMembers[category][setting]);
					SetOverrideKey(*profile, kOverrideKeys[category][setting], value);
				}
			UInt32 count;
			const auto* defs = ProfileSettings(config, count);
			for (UInt32 setting = 0; setting < count; ++setting) {
				char value[32];
				snprintf(value, sizeof(value), "%.9g", GlobalValue(config, defs[setting]));
				SetOverrideKey(*profile, defs[setting].key, value);
			}
			char idleValue[32];
			snprintf(idleValue, sizeof(idleValue), "%.9g", config.engineIdleRPM);
			SetOverrideKey(*profile, "fEngineIdleRPM", idleValue);

			char path[MAX_PATH];
			WorkshopIniPath(path, sizeof(path));
			char temporary[MAX_PATH];
			strcpy_s(temporary, path);
			strcat_s(temporary, ".tmp");
			std::ofstream file(temporary, std::ios::trunc);
			if (!file.is_open()) {
				Log("config ui: cannot write workshop temp %s", temporary);
				return false;
			}
			file << ";written by New Vegas Drivables workshop, safe to delete\n";
			for (auto& entry : next) {
				if (entry.section.empty() || entry.keys.empty()) continue;
				file << "\n[" << entry.section << "]\n";
				for (auto& raw : entry.keys)
					if (ManagedKey(raw.key)) file << raw.key << '=' << raw.value << '\n';
			}
			file.flush();
			bool wrote = file.good();
			file.close();
			if (!wrote) {
				Log("config ui: workshop temp write failed %s", temporary);
				DeleteFileA(temporary);
				return false;
			}
			if (!UserConfigFile::Replace(temporary, path)) {
				Log("config ui: workshop save failed %s error %u", path, GetLastError());
				DeleteFileA(temporary);
				return false;
			}
			s_overrides.swap(next);
			Log("config ui: [%s] workshop override saved", section);
			return true;
		}

		using namespace NativeUI;
		using GameFonts::kGlowLarge;
		using GameFonts::kLarge;
		using GameFonts::kGlowFutura;

		constexpr float kPanelX = 70, kPanelY = 56, kPanelW = 1460, kPanelH = 790;
		constexpr float kLeft = 100, kRight = 1500, kSubTabY = 148, kRuleY = 198, kPromptY = 796;
		constexpr UInt32 kKeyR = 0x13, kKeyT = 0x14, kKeyD = 0x20, kKeyS = 0x1F, kKeyH = 0x23, kKeyC = 0x2E;
		constexpr UInt32 kKeyG = 0x22;
		constexpr UInt32 kKeyV = 0x2F, kKeyN = 0x31, kKeySpace = 0x39, kKeyDelete = 0xD3, kKeySlash = 0x35;
		constexpr UInt32 kSettingsListThreshold = 8;
		constexpr float kSettingRowStep = 100;
		constexpr float kSettingRowsTop = 222, kSettingRowsBottom = 776;
		constexpr UInt32 kVisibleSettingRows = (UInt32)((kSettingRowsBottom - kSettingRowsTop) / kSettingRowStep);
		constexpr float kCategoryListTop = 212, kCategoryStep = 32;
		constexpr UInt32 kVisibleCategories = 17;
		constexpr float kRideListTop = 216, kRideStep = 40;
		constexpr UInt32 kVisibleRides = 13;

		const char* const kSectionLabels[kSectionCount] = {"GARAGE", "WORLD", "SETTINGS", "CONTROLS", "MOUNTS", "RACING"};
		const char* const kFamilyLabels[kFamilyCount] = {"CARS", "BIKES", "AIR", "WATER", "ODDBALLS", "MOUNTS"};
		const char* const kPadViews[] = {"KEYS", "TIPS", "RECORDS", "GUIDES"};
		constexpr UInt32 kGuideView = 3;
		static_assert((unsigned)FeatureGuides::Count <= RideControls::kRideCount);
		UInt32 s_guideIndex = 0;

		void FormatSetting(char* output, size_t outputSize, float value,
			const SettingDef& setting, const Config& config)
		{
			if (!strcmp(setting.unit, "SPEED")) {
				const char* unit = DashboardPolicy::Units(config.speedUnits)
					== DashboardPolicy::kKmh ? "KM/H" : "MPH";
				sprintf_s(output, outputSize, "%.0f %s",
					DashboardPolicy::DisplaySpeed(value, config.speedUnits), unit);
			}
			else if (!strcmp(setting.unit, "%"))
				sprintf_s(output, outputSize, "%.0f%%", value * 100.0f);
			else if (!strcmp(setting.unit, ":1"))
				sprintf_s(output, outputSize, "%.2f:1", value);
			else if (setting.precision == 3)
				sprintf_s(output, outputSize, "%.3f %s", value, setting.unit);
			else if (setting.precision == 2)
				sprintf_s(output, outputSize, "%.2f %s", value, setting.unit);
			else if (setting.precision == 1)
				sprintf_s(output, outputSize, "%.1f %s", value, setting.unit);
			else sprintf_s(output, outputSize, "%.0f %s", value, setting.unit);
		}

		void FormatKey(char* output, size_t outputSize, UInt32 scanCode)
		{
			if (!scanCode) {
				strncpy_s(output, outputSize, "UNBOUND", _TRUNCATE);
				return;
			}
			LONG descriptor = (LONG)((scanCode & 0x7F) << 16);
			if (scanCode & 0x80) descriptor |= 1 << 24;
			if (!GetKeyNameTextA(descriptor, output, (int)outputSize))
				snprintf(output, outputSize, "SCAN %02X", scanCode);
			_strupr_s(output, outputSize);
		}

		void FormatGlobalSetting(char* output, size_t outputSize, float value,
			const GlobalSettingDef& def, const Config& config, bool capturing = false)
		{
			if (capturing) {
				strncpy_s(output, outputSize, "PRESS A KEY...", _TRUNCATE);
				return;
			}
			if (def.kind == kGlobalKey) {
				FormatKey(output, outputSize, (UInt32)(value + 0.5f));
				return;
			}
			if (def.kind == kGlobalToggle) {
				strncpy_s(output, outputSize, value >= 0.5f ? "ON" : "OFF", _TRUNCATE);
				return;
			}
			if (def.kind == kGlobalChoice) {
				UInt32 choice = (UInt32)(value + 0.5f);
				if (def.choices && choice < def.choiceCount)
					strncpy_s(output, outputSize, def.choices[choice], _TRUNCATE);
				else snprintf(output, outputSize, "OPTION %u", choice);
				return;
			}
			FormatSetting(output, outputSize, value, def.setting, config);
		}

		const HorseOwnership::StableHorseInfo* SelectedStableHorse()
		{
			SInt32 index = StableRowIndex(s_selectedStableRefID);
			return index >= 0 ? &s_stableRows[(UInt32)index] : nullptr;
		}

		const char* StableStatus(const HorseOwnership::StableHorseInfo& info)
		{
			if (!info.available) return info.active ? "ACTIVE / UNAVAILABLE" : "STABLED / UNAVAILABLE";
			if (info.dead) return "DEAD";
			if (info.riddenByPlayer)
				return info.active ? "ACTIVE / YOU ARE RIDING" : "YOU ARE RIDING";
			if (info.ridden) return info.active ? "ACTIVE / BEING RIDDEN" : "BEING RIDDEN";
			if (info.hostile) return info.active ? "ACTIVE / FRIGHTENED" : "FRIGHTENED";
			if (info.active) return info.stolen ? "ACTIVE / STOLEN" : "ACTIVE";
			return info.stolen ? "STABLED / STOLEN" : "STABLED";
		}

		UInt32 CurrentPadRows(RideControls::PadRow* rows)
		{
			return ControlsKeysPage::Rows((RideControls::Ride)s_padRide, rows, kPadRowCapacity);
		}

		void BeginPadCapture(UInt32 row)
		{
			s_padRow = row;
			s_padCapture = (SInt32)row;
			s_padCaptureStart = GetTickCount();
			s_boardCapture = {};
			strncpy_s(s_status, "PRESS A PAD BUTTON  /  ESC CANCELS  /  BACKSPACE UNBINDS", _TRUNCATE);
		}

		void BindPadRow(UInt8 code)
		{
			RideControls::PadRow rows[kPadRowCapacity];
			UInt32 count = CurrentPadRows(rows);
			if (s_padCapture < 0 || (UInt32)s_padCapture >= count) { s_padCapture = -1; return; }
			RideControls::Ride ride = (RideControls::Ride)s_padRide;
			RideControls::Action action = rows[s_padCapture].action;
			s_padCapture = -1;
			char reason[96] = {};
			if (!RideControls::SetUserPadOverride(ride, action, code, reason, sizeof(reason))) {
				strncpy_s(s_status, reason[0] ? reason : "THAT BUTTON CANNOT BE USED HERE", _TRUNCATE);
				return;
			}
			char label[64];
			strncpy_s(label, RideControls::ActionLabel(ride, action), _TRUNCATE);
			for (char* c = label; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32;
			sprintf_s(s_status, "%s: %s", label, RideControls::PadButtonLabel(code));
		}

		//engine pad codes a binding may use, start stays the pause button
		const UInt8 kCapturablePad[] = {
			RideControls::kPadA, RideControls::kPadB, RideControls::kPadX, RideControls::kPadY,
			RideControls::kPadLB, RideControls::kPadRB, RideControls::kPadLT, RideControls::kPadRT,
			RideControls::kPadL3, RideControls::kPadR3, RideControls::kPadBack,
			RideControls::kPadUp, RideControls::kPadDown, RideControls::kPadLeft, RideControls::kPadRight
		};

		//half a trigger pull counts as a press, so a resting finger does not bind it
		RideControls::PadState MenuPadState(const XINPUT_GAMEPAD_EX& pad)
		{
			RideControls::PadState state;
			state.buttons = pad.wButtons;
			state.leftTrigger = pad.bLeftTrigger > 64 ? pad.bLeftTrigger : 0;
			state.rightTrigger = pad.bRightTrigger > 64 ? pad.bRightTrigger : 0;
			return state;
		}

		void UpdatePadCapture()
		{
			const UInt16 startMask = RideControls::PadMask(RideControls::kPadStart);
			bool startCancel = (s_pad.wButtons & startMask) && !(s_prevPad.wButtons & startMask);
			if (KeyPressed(kKeyEscape) || startCancel || GetTickCount() - s_padCaptureStart > kPadCaptureTimeoutMs) {
				s_blockEscapeRelease = KeyPressed(kKeyEscape);
				if (startCancel) s_blockPadRelease = s_padCaptureRelease = true;
				s_padCapture = -1;
				strncpy_s(s_status, "BINDING CHANGE CANCELLED", _TRUNCATE);
				return;
			}
			if (s_boardCapture.active) {
				if (KeyPressed(kKeyBackspace)) {
					if (s_boardCapture.keyboard) BoardShortcut::SetKey(0, s_toggleKey, s_status, sizeof(s_status));
					else BoardShortcut::SetChord(0, 0, RideControls::MenuChord(), s_status, sizeof(s_status));
				} else if (!s_boardCapture.Update(s_keys, s_prevKeys, MenuPadState(s_pad), s_toggleKey,
							   RideControls::MenuChord(), s_status, sizeof(s_status))) return;
				if (!s_boardCapture.keyboard) s_blockPadRelease = s_padCaptureRelease = true;
				s_padCapture = -1;
				return;
			}
			if (KeyPressed(kKeyBackspace)) { BindPadRow(RideControls::kPadNone); return; }
			RideControls::PadState now = MenuPadState(s_pad), before = MenuPadState(s_prevPad);
			for (UInt8 code : kCapturablePad) {
				if (RideControls::PadHeld(now, code) && !RideControls::PadHeld(before, code)) {
					s_blockPadRelease = s_padCaptureRelease = true;
					BindPadRow(code);
					return;
				}
			}
		}

		GlobalSettingDef RaceSetting(unsigned index)
		{
			const auto& def = RaceSettings::kDefinitions[index];
			GlobalSettingDef result;
			result.setting = { def.label, "RACING", "", def.description,
				(float)def.minimum, (float)def.maximum, 0 };
			result.kind = def.kind == RaceSettings::Choice ? kGlobalChoice
				: def.kind == RaceSettings::Toggle ? kGlobalToggle : kGlobalSlider;
			result.choices = def.choices;
			result.choiceCount = def.choices ? (UInt8)(def.maximum + 1) : 0;
			return result;
		}

		void RacePage(unsigned page)
		{
			s_racePage = page % kRacePageTotal;
			s_activeSetting = 0;
			s_dragSetting = s_keyCaptureSetting = -1;
		}

		void EditRaceSetting(int direction)
		{
			if (!s_raceReady || s_raceApplyPending || s_racePage == kHordePage) return;
			unsigned index = kRacePageStart[s_racePage] + s_activeSetting;
			const auto& def = RaceSettings::kDefinitions[index];
			int value = (int)s_racePreview.value[index] + direction * (int)def.step;
			s_racePreview.value[index] = (unsigned)Clamp((float)value,
				(float)def.minimum, (float)def.maximum);
		}

		const char* RaceVehicleName(unsigned base)
		{
			for (unsigned i=0;i<s_raceChoiceCount;++i)
				if (s_raceChoices[i].base==base) return s_raceChoices[i].name;
			return "Unavailable vehicle";
		}

		//the event row walks the kinds the profile list can field
		Racing::VehicleKind NextRaceKind(Racing::VehicleKind kind)
		{
			constexpr Racing::VehicleKind order[]={Racing::Cars,Racing::Bicycles,Racing::Horses};
			unsigned index=0;
			for (unsigned i=0;i<3;++i) if (order[i]==kind) index=i;
			for (unsigned step=1;step<=3;++step) {
				Racing::VehicleKind next=order[(index+step)%3];
				for (unsigned i=0;i<s_raceChoiceCount;++i) if (s_raceChoices[i].kind==next) return next;
			}
			return kind;
		}

		unsigned NextRaceVehicle(unsigned base, int direction)
		{
			if (!s_raceChoiceCount) return 0;
			unsigned index=direction>0 ? s_raceChoiceCount-1 : 0;
			for (unsigned i=0;i<s_raceChoiceCount;++i) if (s_raceChoices[i].base==base) index=i;
			for (unsigned i=0;i<s_raceChoiceCount;++i) {
				index=(index+s_raceChoiceCount+direction)%s_raceChoiceCount;
				if (s_raceChoices[index].kind==s_raceKind) return s_raceChoices[index].base;
			}
			return 0;
		}

		//the chosen course sets the kind, the field and the laps, the ride follows the kind
		void ApplyRaceCourse()
		{
			Racing::StartRequest defaults;
			if (!RaceTravel::CourseDefaults(s_raceCourse,defaults)) return;
			Racing::VehicleKind kind=Racing::VehicleForBase(defaults.playerBase);
			s_raceKind=kind==Racing::InvalidVehicle ? Racing::Cars : kind;
			s_raceSetup.laps=defaults.laps; s_raceSetup.opponents=defaults.opponents;
			s_raceSetup.obstacles=defaults.obstacles; s_raceSetup.raiders=defaults.raiders;
			s_raceSetup.world=defaults.world; s_raceSetup.setup=true;
			s_raceSetup.playerBase=RaceVehicleName(defaults.playerBase)[0] ? defaults.playerBase : NextRaceVehicle(0,1);
			for (unsigned i=0;i<7;++i) s_raceRoster[i]=defaults.count
				? defaults.vehicles[i%defaults.count] : s_raceSetup.playerBase;
			s_raceMode=defaults.count ? defaults.count==1 && defaults.vehicles[0]==s_raceSetup.playerBase ? 1 : 2
				: s_raceKind!=Racing::Cars ? 1 : 0;
		}
		void EditRaceSetup(unsigned row, int direction)
		{
			if (s_raceStartPending) return;
			if (row==0) {
				unsigned count=Racing::CourseCount();
				for (unsigned i=0;i<count;++i) {
					s_raceCourse=(s_raceCourse+count+direction)%count;
					if (Racing::CourseWorld(s_raceCourse)) break;
				}
				ApplyRaceCourse();
				//this runs inside the device poll, the course switch waits for the main loop
				s_raceKindPending=true;
			}
			else if (row==1) s_raceSetup.playerBase=NextRaceVehicle(s_raceSetup.playerBase,direction);
			else if (row==2) s_raceMode=(s_raceMode+3+direction)%3;
			else if (row==3) s_raceSetup.laps=(unsigned)Clamp((float)((int)s_raceSetup.laps+direction),1,10);
			else if (row==4) s_raceSetup.opponents=(unsigned)Clamp((float)((int)s_raceSetup.opponents+direction),1,7);
			else if (row==5) s_raceSetup.obstacles=(s_raceSetup.obstacles+4+direction)%4;
			else if (row==6) s_raceSetup.raiders=(s_raceSetup.raiders+4+direction)%4;
			else if (row == 7) {
				unsigned count = RaceConditions::WeatherCount();
				s_raceSetup.weather = RaceConditions::WeatherForm((RaceConditions::WeatherIndex(s_raceSetup.weather) + count + direction) % count);
			} else if (row == 8) s_raceSetup.hour = (s_raceSetup.hour + RaceConditions::HourCount + direction) % RaceConditions::HourCount;
			else if (row >= kRaceSetupRows && row < kRaceSetupRows + 7) s_raceRoster[row - kRaceSetupRows] = NextRaceVehicle(s_raceRoster[row - kRaceSetupRows], direction);
		}

		//a race or the Horde can be someone's first ride, so the tips question comes before it rather than never
		bool AskTipsFirst()
		{
			if (Hints::ChoiceAnswered()) return false;
			s_notice = {};
			s_choiceVehicle = false;
			s_choiceOpen = true;
			s_choiceArmed = false;
			s_choiceSelected = 0;
			Log("hints: first ride choice shown before an event");
			return true;
		}

		void QueueHorde(HordeChallenge::Action action)
		{
			if (action == HordeChallenge::Action::Start && AskTipsFirst()) s_hordeAfterChoice = true;
			else HordeChallenge::Queue(action);
		}

		void QueueRaceStart()
		{
			if (!s_raceSetup.playerBase || s_raceStartPending) return;
			s_pendingStart=s_raceSetup; s_pendingStart.count=0;
			if (s_raceMode==1) { s_pendingStart.count=1; s_pendingStart.vehicles[0]=s_raceSetup.playerBase; }
			else if (s_raceMode==2) {
				s_pendingStart.count=s_raceSetup.opponents;
				for (unsigned i=0;i<s_pendingStart.count;++i) s_pendingStart.vehicles[i]=s_raceRoster[i];
			}
			if (AskTipsFirst()) s_raceAfterChoice = true;
			else s_raceStartPending = true;
		}

		bool Busy()
		{
			return s_applyPending || s_horseNamePending || s_pendingStableAction != kHorseStableNone
				|| s_raceApplyPending || s_spawnPending || s_recoverPending || s_keyCaptureSetting >= 0 || s_horseNameOpen
				|| s_padCapture >= 0 || ShowroomPage::IsOpen();
		}

		UInt32 FamilyOf(const Config& config)
		{
			if (config.monsterTruck || !_stricmp(config.rideClass, "Go-kart")) return kOddballsFamily;
			switch (RideControls::RideFor(config)) {
			case RideControls::Ride::Car: return 0;
			case RideControls::Ride::Motorbike:
			case RideControls::Ride::Bicycle: return 1;
			case RideControls::Ride::Vertibird:
			case RideControls::Ride::Glider:
			case RideControls::Ride::Balloon:
			case RideControls::Ride::Plane: return 2;
			case RideControls::Ride::Boat: return 3;
			case RideControls::Ride::Horse: return 5;
			default: return kOddballsFamily;
			}
		}

		void RebuildFamilyRows()
		{
			bool present[kFamilyCount] = {};
			for (const VehicleRow& row : s_vehicleRows)
				if (!row.global) present[FamilyOf(row.authored)] = true;
			UInt32 current = s_familyActiveCount ? s_familyActive[s_family % s_familyActiveCount] : 0;
			s_familyActiveCount = 0;
			for (UInt32 family = 0; family < kFamilyCount; family++)
				if (present[family]) s_familyActive[s_familyActiveCount++] = family;
			s_family = 0;
			for (UInt32 i = 0; i < s_familyActiveCount; i++) if (s_familyActive[i] == current) s_family = i;
			s_familyRows.clear();
			if (!s_familyActiveCount) return;
			for (UInt32 index = 0; index < s_vehicleRows.size(); index++) {
				const VehicleRow& row = s_vehicleRows[index];
				if (row.global) continue;
				//a search looks across every family, by name, class or family
				bool wanted = s_search[0]
					? ContainsInsensitive(row.name, s_search) || ContainsInsensitive(row.authored.rideClass, s_search)
						|| ContainsInsensitive(kFamilyLabels[FamilyOf(row.authored)], s_search)
					: FamilyOf(row.authored) == s_familyActive[s_family];
				if (wanted) s_familyRows.push_back(index);
			}
		}

		SInt32 FamilyPosition(UInt32 vehicle)
		{
			for (UInt32 i = 0; i < s_familyRows.size(); i++) if (s_familyRows[i] == vehicle) return (SInt32)i;
			return -1;
		}

		void KeepGarageVisible()
		{
			SInt32 position = FamilyPosition(s_selectedVehicle);
			if (position < 0) return;
			if ((UInt32)position < s_garageScroll) s_garageScroll = (UInt32)position;
			else if ((UInt32)position >= s_garageScroll + GaragePage::kVisibleRows)
				s_garageScroll = (UInt32)position - GaragePage::kVisibleRows + 1;
		}

		//puts the garage on the family holding that vehicle
		void GarageShow(UInt32 vehicle)
		{
			if (vehicle >= s_vehicleRows.size() || s_vehicleRows[vehicle].global) {
				vehicle = 0;
				while (vehicle < s_vehicleRows.size() && s_vehicleRows[vehicle].global) vehicle++;
				if (vehicle >= s_vehicleRows.size()) return;
			}
			UInt32 family = FamilyOf(s_vehicleRows[vehicle].authored);
			RebuildFamilyRows();
			for (UInt32 i = 0; i < s_familyActiveCount; i++) if (s_familyActive[i] == family) s_family = i;
			RebuildFamilyRows();
			SelectVehicle(vehicle);
			s_garageScroll = 0;
			KeepGarageVisible();
		}

		void GarageSearchChanged()
		{
			RebuildFamilyRows();
			s_garageScroll = 0;
			if (!s_familyRows.empty() && FamilyPosition(s_selectedVehicle) < 0) SelectVehicle(s_familyRows[0]);
			KeepGarageVisible();
		}

		void ClearGarageSearch()
		{
			s_search[0] = 0;
			s_searchFocused = false;
			GarageShow(s_selectedVehicle);
		}

		void GarageFamily(int direction)
		{
			if (!s_familyActiveCount) return;
			if (s_search[0]) {
				s_search[0] = 0;
				s_searchFocused = false;
			}
			s_family = (s_family + s_familyActiveCount + direction) % s_familyActiveCount;
			RebuildFamilyRows();
			s_garageScroll = 0;
			if (!s_familyRows.empty()) SelectVehicle(s_familyRows[0]);
		}

		void GarageFamilyAt(UInt32 family)
		{
			if (family >= s_familyActiveCount || family == s_family) return;
			GarageFamily((int)family - (int)s_family);
		}

		void FeatureNotice(bool garage)
		{
			auto* card = FeatureGuides::Open(s_usingPad, garage);
			if (!card) return;
			char menu[48];
			Hints::MenuLabel(menu, s_usingPad);
			s_notice = {};
			s_notice.title = card->title;
			s_notice.body = card->text;
			s_notice.height = 540;
			s_notice.returnToKit = garage;
			snprintf(s_notice.footer, sizeof(s_notice.footer), "Review any card in %s under Controls, Guides. Esc postpones this card.", menu);
			s_notice.active = FeatureGuides::Active;
			s_notice.ended = [](NoticeEnd end) {
				FeatureGuides::Dismiss(end == NoticeEnd::Acknowledged, end == NoticeEnd::Postponed);
			};
		}

		UInt32 SelectedKitVehicle()
		{
			if (s_selectedVehicle >= s_vehicleRows.size()) return 0;
			const VehicleRow& row = s_vehicleRows[s_selectedVehicle];
			if (row.refID) return row.refID;
			return row.formID && row.formID == GetRiddenProfile() ? GetPlayerVehicle() : 0;
		}

		void OpenKit()
		{
			if (Busy()) return;
			KitPage::Open(SelectedKitVehicle());
			if (!KitPage::IsOpen()) {
				strcpy_s(s_status, "Select a ride you are driving or an owned car parked beside you.");
				return;
			}
			FeatureNotice(true);
			if (s_notice) {
				s_choiceOpen = true;
				s_choiceArmed = false;
				s_choiceSelected = 0;
			}
		}

		void OpenPlate()
		{
			if (Busy()) return;
			char text[kPlateLength + 1];
			KitPage::PlateText(text, sizeof(text));
			BeginPlate(KitPage::Vehicle(), text);
		}

		void QueueRecovery()
		{
			if (!Busy()) s_recoverPending = PlayerRecoveryVehicle();
		}

		const char* SpawnRefusal(UInt32 base)
		{
			if (s_selectedVehicle >= s_vehicleRows.size()) return "NO VEHICLE SELECTED";
			const auto& row = s_vehicleRows[s_selectedVehicle];
			if (row.formID != base) return "SELECT THIS VEHICLE FIRST";
			return row.access.allowed ? nullptr : row.access.status;
		}

		void QueueSpawn(UInt32 vehicle, UInt32 fee = 0)
		{
			if (vehicle >= s_vehicleRows.size() || s_vehicleRows[vehicle].global || Busy()) return;
			UInt32 base = s_vehicleRows[vehicle].formID;
			if (const char* refusal = SpawnRefusal(base)) {
				strncpy_s(s_status, refusal, _TRUNCATE); return;
			}
			s_pendingDeliveryFee = fee;
			s_spawnPending = true;
			s_pendingSpawnFormID = s_vehicleRows[vehicle].formID;
			s_pendingSpawnRefID = s_vehicleRows[vehicle].refID;
			strncpy_s(s_pendingSpawnName, s_vehicleRows[vehicle].name, _TRUNCATE);
		}

		void OpenTuning()
		{
			if (Busy() || s_selectedVehicle >= s_vehicleRows.size() || s_vehicleRows[s_selectedVehicle].global) return;
			s_tuningOpen = true;
			ResetWindows();
			s_selectedCategory = 0;
			s_activeSetting = 0;
			s_dragSetting = -1;
			s_status[0] = 0;
		}

		void OpenPadPage()
		{
			s_padView = 0;
			s_padCapture = -1;
			s_padRow = 0;
			s_padScroll = 0;
			RideControls::Ride riding = RideControls::CurrentRide();
			if (riding != RideControls::Ride::OnFoot) s_padRide = (UInt32)riding;
			s_status[0] = 0;
		}

		void ShowSection(UInt32 section)
		{
			if (KitPage::IsOpen()) KitPage::Close();
			ResetWindows();
			s_section = section;
			s_tuningOpen = false;
			s_activeSetting = 0;
			s_dragSetting = -1;
			s_keyCaptureSetting = -1;
			s_status[0] = 0;
			if (section == kSectionSettings || section == kSectionWorld) {
				s_garageVehicle = s_selectedVehicle;
				for (UInt32 i = 0; i < s_vehicleRows.size(); i++)
					if (s_vehicleRows[i].global) { SelectVehicle(i); break; }
				s_selectedCategory = 0;
			} else if (section == kSectionControls) OpenPadPage();
			else if (section == kSectionHorses) BeginHorseStable();
			else if (section == kSectionRacing) RacePage(0);
			if (section == kSectionWorld) WorldPage::Reset();
			else if (section == kSectionGarage) GarageShow(s_selectedVehicle);
		}

		void EnterSection(UInt32 section)
		{
			if (section >= kSectionCount || section == s_section || Busy() || Racing::Active() || HordeChallenge::Active() || HordeChallenge::Results()) return;
			StoreCurrentDraft();
			if (s_section == kSectionSettings || s_section == kSectionWorld) SelectVehicle(s_garageVehicle);
			ShowSection(section);
		}

		//a running race opens on its card, a horse on its stable page, anything else where you left off
		void OpenInContext()
		{
			UInt32 section = s_section < kSectionCount ? s_section : kSectionGarage;
			UInt32 ridden = GetPlayerVehicle();
			if (Racing::Active() || HordeChallenge::Active() || HordeChallenge::InArena()) section = kSectionRacing;
			else if (ridden && Racing::VehicleForBase(GetRiddenProfile()) == Racing::Horses) {
				s_selectedStableRefID = ridden;
				section = kSectionHorses;
			}
			if (ridden && section == kSectionGarage && !s_tuningOpen) {
				for (UInt32 i = 0; i < s_vehicleRows.size(); ++i)
					if (s_vehicleRows[i].refID == ridden) {
						s_selectedVehicle = i;
						break;
					}
			}
			bool tuning = s_tuningOpen && section == kSectionGarage;
			ShowSection(section);
			if (section == kSectionRacing && (HordeChallenge::Active() || HordeChallenge::InArena())) RacePage(kHordePage);
			s_tuningOpen = tuning;
		}

		MenuNav::Pad NavPad(const XINPUT_GAMEPAD_EX& pad)
		{
			MenuNav::Pad result;
			result.buttons = pad.wButtons;
			result.leftTrigger = pad.bLeftTrigger;
			result.rightTrigger = pad.bRightTrigger;
			result.stickX = pad.sThumbLX;
			result.stickY = pad.sThumbLY;
			return result;
		}

		void ReadNav()
		{
			//a trigger captured at half-pull climbs past MenuNav::kTriggerPress on the next frame unless pad nav waits for release
			if (s_padCaptureRelease && !PadCaptureHeld(s_pad)) s_padCaptureRelease = false;
			MenuNav::Devices devices;
			devices.keys = s_keys;
			devices.prevKeys = s_prevKeys;
			if (s_padCapture < 0 && !s_padCaptureRelease) {
				devices.pad = NavPad(s_pad);
				devices.prevPad = NavPad(s_prevPad);
			}
			s_nav = MenuNav::Read(devices, s_stickDeadzone, GetTickCount(), s_navRepeat);
		}

		Prompt NavPrompt(MenuNav::Action action, const char* label, bool enabled = true)
		{
			const MenuNav::Binding& binding = MenuNav::Bound(action);
			return { binding.glyph, binding.keyName, label, enabled };
		}

		const char* NavName(MenuNav::Action action)
		{
			const MenuNav::Binding& binding = MenuNav::Bound(action);
			return PadGlyphs() ? binding.padName : binding.keyName;
		}

		//the Controls page row that binds the same action on the pad, the ride in use first
		bool PadRowFor(const GlobalSettingDef& def, UInt32& ride, UInt32& row)
		{
			if (def.kind != kGlobalKey || !def.uintMember) return false;
			auto action = ControlsKeysPage::ActionFor(def.uintMember);
			if (action == RideControls::Action::Count || RideControls::IsTrim(action)) return false;
			UInt32 order[RideControls::kRideCount + 2];
			UInt32 candidates = 0;
			RideControls::Ride riding = RideControls::CurrentRide();
			if (riding != RideControls::Ride::OnFoot) order[candidates++] = (UInt32)riding;
			order[candidates++] = s_padRide;
			for (UInt32 i = 0; i < RideControls::kRideCount; i++) order[candidates++] = i;
			RideControls::PadRow rows[kPadRowCapacity];
			for (UInt32 i = 0; i < candidates; i++) {
				UInt32 count = RideControls::PadRows((RideControls::Ride)order[i], rows, kPadRowCapacity);
				for (UInt32 r = 0; r < count; r++)
					if (rows[r].action == action) {
						ride = order[i];
						row = r;
						return true;
					}
			}
			return false;
		}

		void OpenPadRow(UInt32 ride, UInt32 row)
		{
			EnterSection(kSectionControls);
			if (s_section != kSectionControls) return;
			s_padView = 0;
			s_padRide = ride;
			RideControls::PadRow rows[kPadRowCapacity];
			UInt32 count = CurrentPadRows(rows);
			s_padRow = row < count ? row : 0;
			s_padScroll = MenuNav::KeepVisible(0, s_padRow, kVisiblePadRows, count);
			s_zone = MenuNav::Zone::Rows;
			BeginPadCapture(s_padRow);
		}

		struct RowView
		{
			GlobalSettingDef def;
			float* value = nullptr;
			float authored = 0;
		};

		bool SettingRow(UInt32 index, const Config& previewConfig, RowView& row)
		{
			if (s_selectedVehicle >= s_vehicleRows.size() || index >= ActiveSettingCount()) return false;
			if (GlobalSelected()) {
				row.def = kGlobalSettings[s_selectedCategory][index];
				row.value = &s_globalPreview[s_selectedCategory][index];
				row.authored = s_globalAuthored[s_selectedCategory][index];
				return true;
			}
			if (ProfileSettingsSelected()) {
				UInt32 count = 0;
				const GlobalSettingDef* defs = ProfileSettings(s_vehicleRows[s_selectedVehicle].authored, count);
				if (!defs || index >= count) return false;
				row.def = defs[index];
				row.value = &s_preview[kWeaponsCategory][index];
				row.authored = s_authored[kWeaponsCategory][index];
				return true;
			}
			row.def = GlobalSettingDef();
			const VehicleRow& vehicle = s_vehicleRows[s_selectedVehicle];
			UInt32 slot = VehicleSettingSlot(s_selectedCategory, index, vehicle.authored);
			if (slot >= kSettingCounts[s_selectedCategory]) return false;
			row.def.setting = ResolveSetting(s_selectedCategory, slot, previewConfig, vehicle.shipped, vehicle.authored);
			row.value = &s_preview[s_selectedCategory][slot];
			row.authored = s_authored[s_selectedCategory][slot];
			return true;
		}

		float ValueUnit(const SettingDef& setting)
		{
			if (!strcmp(setting.unit, "%")) return 0.01f;
			return setting.precision >= 3 ? 0.001f : setting.precision == 2 ? 0.01f : setting.precision == 1 ? 0.1f : 1.0f;
		}

		float SnapValue(float value, const SettingDef& setting)
		{
			float unit = ValueUnit(setting);
			return Clamp(std::round(value / unit) * unit, setting.minimum, setting.maximum);
		}

		void AdjustRow(RowView& row, int direction)
		{
			if (!direction || !row.value) return;
			float& value = *row.value;
			const SettingDef& setting = row.def.setting;
			if (row.def.kind == kGlobalToggle) value = value >= 0.5f ? 0.0f : 1.0f;
			else if (row.def.kind == kGlobalChoice) {
				UInt32 count = row.def.choiceCount ? row.def.choiceCount : 1;
				value = (float)(((UInt32)(value + 0.5f) + count + direction) % count);
			}
			else if (row.def.kind == kGlobalSlider) {
				float step = (setting.maximum - setting.minimum) / 100.0f;
				float unit = ValueUnit(setting);
				if (step < unit) step = unit;
				value = SnapValue(value + direction * step, setting);
			}
			s_status[0] = 0;
		}

		bool CurrentModified()
		{
			if (s_selectedVehicle >= s_vehicleRows.size()) return false;
			return s_vehicleRows[s_selectedVehicle].global ? GlobalPreviewModified() : PreviewModified();
		}

		void RestoreCurrent()
		{
			if (s_selectedVehicle >= s_vehicleRows.size() || !CurrentModified() || Busy()) return;
			VehicleRow& vehicle = s_vehicleRows[s_selectedVehicle];
			if (vehicle.global) ConfigToGlobalValues(vehicle.authored, s_globalPreview);
			else {
				ConfigToValues(vehicle.authored, vehicle.draft);
				LoadVehiclePreview(vehicle);
			}
			strncpy_s(s_status, "UNSAVED CHANGES RESTORED", _TRUNCATE);
		}

		bool RowModified(const VehicleRow& row)
		{
			return row.global ? GlobalPreviewModified() : ValuesDiffer(row.draft, row.authored);
		}

		bool RaceModified()
		{
			for (unsigned i = 0; i < RaceSettings::Count; ++i)
				if (s_racePreview.value[i] != s_raceSaved.value[i]) return true;
			return false;
		}

		bool UnappliedChanges()
		{
			StoreCurrentDraft();
			for (const VehicleRow& row : s_vehicleRows)
				if (RowModified(row)) return true;
			return RaceModified();
		}

		bool QueueRowApply(UInt32 index)
		{
			if (index >= s_vehicleRows.size() || Busy()) return false;
			VehicleRow& vehicle = s_vehicleRows[index];
			if (!RowModified(vehicle)) return false;
			char reason[96] = {};
			Config candidate = vehicle.authored;
			if (vehicle.global) GlobalValuesToConfig(s_globalPreview, candidate);
			else ValuesToConfig(vehicle.draft, candidate);
			bool valid = vehicle.global
				? ValidateGlobalCandidate(candidate, reason, sizeof(reason))
				: ValidateCandidate(candidate, vehicle.shipped, vehicle.authored, reason, sizeof(reason));
			if (!valid) {
				strncpy_s(s_status, reason, _TRUNCATE);
				return false;
			}
			s_pendingGlobal = vehicle.global;
			if (!vehicle.global) {
				s_pendingFormID = vehicle.formID;
				strncpy_s(s_pendingSection, vehicle.section, _TRUNCATE);
			}
			s_pendingConfig = candidate;
			s_applyPending = true;
			strncpy_s(s_status, "SAVING...", _TRUNCATE);
			return true;
		}

		void ApplyCurrent()
		{
			StoreCurrentDraft();
			QueueRowApply(s_selectedVehicle);
		}

		Config PreviewConfig()
		{
			if (s_selectedVehicle >= s_vehicleRows.size()) return Config();
			const VehicleRow& vehicle = s_vehicleRows[s_selectedVehicle];
			Config config = vehicle.authored;
			if (vehicle.global) GlobalValuesToConfig(s_globalPreview, config);
			else ValuesToConfig(s_preview, config);
			return config;
		}

		void UnbindSetting(UInt32 index)
		{
			const GlobalSettingDef& def = kGlobalSettings[s_selectedCategory][index];
			if (def.setting.minimum > 0) strncpy_s(s_status, "THE MENU KEY CAN'T BE UNBOUND", _TRUNCATE);
			else {
				s_globalPreview[s_selectedCategory][index] = 0;
				strncpy_s(s_status, "KEY UNBOUND, APPLY TO SAVE", _TRUNCATE);
			}
			s_keyCaptureSetting = -1;
		}

		void BeginKeyCapture(UInt32 index)
		{
			s_keyCaptureSetting = (SInt32)index;
			s_dragSetting = -1;
			strncpy_s(s_status, "PRESS A KEY.  BACKSPACE UNBINDS, ESC CANCELS", _TRUNCATE);
		}

		//rebind a key, flip a toggle, step a choice. a key row is keyboard only, the pad opens its pad row
		void ActivateRow(bool pad)
		{
			Config config = PreviewConfig();
			RowView row;
			if (!SettingRow(s_activeSetting, config, row)) return;
			if (row.def.kind == kGlobalKey) {
				if (!GlobalSelected()) return;
				if (!pad) { BeginKeyCapture(s_activeSetting); return; }
				UInt32 ride = 0, padRow = 0;
				if (PadRowFor(row.def, ride, padRow)) OpenPadRow(ride, padRow);
				else sprintf_s(s_status, "KEYBOARD ONLY, %s ON THE KEYBOARD CHANGES THIS KEY",
					MenuNav::Bound(MenuNav::Action::Accept).keyName);
			}
			else if (row.def.kind != kGlobalSlider) AdjustRow(row, 1);
		}

		constexpr UInt32 kSettingsPromptCount = 5;

		//the global page adds reset before close, tuning has no reset
		UInt32 SettingsPromptCount() { return GlobalSelected() ? kSettingsPromptCount : kSettingsPromptCount - 1; }

		MenuNav::Shape SettingsShape(uint32_t (&rows)[kGlobalCategoryCount])
		{
			MenuNav::Shape shape;
			UInt32 categories = ActiveCategoryCount();
			for (UInt32 i = 0; i < categories; i++) rows[i] = SettingCountIn(i);
			shape.categories = categories;
			shape.rows = rows;
			shape.list = categories > kSettingsListThreshold;
			shape.categoryTabs = !shape.list;
			Config config = PreviewConfig();
			RowView row;
			shape.adjustable = SettingRow(s_activeSetting, config, row) && row.def.kind != kGlobalKey;
			shape.prompts = SettingsPromptCount();
			return shape;
		}

		void OpenResetPrompt()
		{
			if (!Busy()) s_resetPrompt.Open();
		}

		enum class Via : UInt8 {
			Mouse,
			Keyboard,
			Pad,
			Shortcut
		};

		//the press that closed the menu is held back from the game until it is released
		void CloseVia(Via via)
		{
			if (via == Via::Mouse) s_blockMouseRelease = true;
			else if (via == Via::Pad) s_blockPadRelease = true;
			else if (via == Via::Keyboard) s_blockKeyRelease = MenuNav::Bound(MenuNav::Action::Accept).key;
			Close();
		}

		constexpr UInt32 kCloseNone = 0xFFFFFFFF, kCloseRace = 0xFFFFFFFE;
		Via s_closeVia = Via::Shortcut;
		UInt32 s_closeLast = kCloseNone;

		//a closing press over unapplied changes asks first, every other close goes straight through
		void RequestClose(Via via)
		{
			if (s_closePrompt.Request(UnappliedChanges()) == ClosePromptPolicy::Outcome::Close) CloseVia(via);
		}

		void ResolveClose(ClosePromptPolicy::Choice choice, Via via)
		{
			ClosePromptPolicy::Outcome outcome = s_closePrompt.Choose(choice);
			if (outcome == ClosePromptPolicy::Outcome::Close) CloseVia(via);
			else if (outcome == ClosePromptPolicy::Outcome::Apply) {
				s_closeVia = via;
				s_closeLast = kCloseNone;
				strncpy_s(s_status, "SAVING...", _TRUNCATE);
			}
		}

		void UpdateClosePromptInput(bool togglePressed)
		{
			if (!s_closePrompt.open) return;
			bool back = Nav(MenuNav::Action::Back);
			if (back || togglePressed) {
				if (back) ConsumeBack();
				ResolveClose(ClosePromptPolicy::Choice::Cancel, Via::Shortcut);
				return;
			}
			s_closePrompt.Move(s_nav.Horizontal());
			if (Nav(MenuNav::Action::Accept))
				ResolveClose(s_closePrompt.focus, s_nav.FromPad(MenuNav::Action::Accept) ? Via::Pad : Via::Keyboard);
		}

		//race settings, then garage rows, then the global row, whose save rebuilds every row
		UInt32 NextUnapplied()
		{
			if (RaceModified()) return kCloseRace;
			for (UInt32 pass = 0; pass < 2; pass++)
				for (UInt32 i = 0; i < s_vehicleRows.size(); i++)
					if (s_vehicleRows[i].global == (pass == 1) && RowModified(s_vehicleRows[i])) return i;
			return kCloseNone;
		}

		void ShowUnapplied(UInt32 item)
		{
			char status[sizeof(s_status)];
			strcpy_s(status, s_status);
			if (item == kCloseRace) ShowSection(kSectionRacing);
			else if (item < s_vehicleRows.size() && s_vehicleRows[item].global) ShowSection(kSectionSettings);
			else if (item < s_vehicleRows.size()) {
				ShowSection(kSectionGarage);
				SelectVehicle(item);
				s_tuningOpen = true;
			}
			strcpy_s(s_status, status);
		}

		//one save a frame through the normal apply, a save that leaves its change unapplied stops the close
		void StepCloseApply()
		{
			if (!s_closePrompt.applying || s_applyPending || s_raceApplyPending) return;
			StoreCurrentDraft();
			UInt32 next = NextUnapplied();
			bool stuck = next != kCloseNone && next == s_closeLast;
			if (!stuck && next != kCloseNone) {
				s_closeLast = next;
				if (next == kCloseRace) {
					s_pendingRace = s_racePreview;
					s_raceApplyPending = true;
					strncpy_s(s_status, "SAVING RACE SETTINGS...", _TRUNCATE);
					return;
				}
				if (QueueRowApply(next)) return;
				stuck = true;
			}
			s_closeLast = kCloseNone;
			if (s_closePrompt.Applied(stuck) == ClosePromptPolicy::Outcome::Close) {
				s_quietClose = true;
				CloseVia(s_closeVia);
				return;
			}
			ShowUnapplied(next);
		}

		void DrawClosePrompt(ImDrawList* draw, const Canvas& canvas, const ImVec2& display)
		{
			if (!s_closePrompt.open) return;
			ClosePromptPolicy::Choice clicked = ConfigClosePrompt::Draw(draw, canvas, display, s_closePrompt.focus);
			if (clicked != ClosePromptPolicy::Choice::Count) ResolveClose(clicked, Via::Mouse);
		}

		void SettingsPrompt(UInt32 index, Via via)
		{
			switch (index) {
			case 0: ActivateRow(via == Via::Pad); break;
			case 1: RestoreCurrent(); break;
			case 2: ApplyCurrent(); break;
			case 3:
				if (GlobalSelected()) OpenResetPrompt();
				else {
					StoreCurrentDraft();
					s_tuningOpen = false;
					s_status[0] = 0;
				}
				break;
			case 4: RequestClose(via); break;
			}
		}

		//every player setting back to the shipped files, saved through the normal apply
		void ResetAllSettings()
		{
			LogScope scope;
			if (Busy() || !s_shippedGlobalKnown) {
				strncpy_s(s_status, "SETTINGS ARE BUSY, TRY AGAIN", _TRUNCATE);
				return;
			}
			for (const UserSettings::Key& key : UserSettings::kTrafficKeys) UserSettings::Erase(key.section, key.key);
			bool saved = UserSettings::Flush();
			TravellerSettings::Values travellers;
			travellers.enabled = UserSettings::ReadInt(UserSettings::kTravellersEnabled) != 0;
			travellers.civilian = UserSettings::ReadInt(UserSettings::kTravellersCivilian) != 0;
			travellers.ncr = UserSettings::ReadInt(UserSettings::kTravellersNCR) != 0;
			travellers.legion = UserSettings::ReadInt(UserSettings::kTravellersLegion) != 0;
			travellers.chance = UserSettings::ReadFloat(UserSettings::kTravellersChance);
			TravellerSettings::Queue(travellers);
			saved = Traffic::SetDensity((UInt32)UserSettings::ReadInt(UserSettings::kTrafficDensity)) && saved;
			saved = RideShares::SetPlayerTable(RideShares::ShippedTable()) && saved;
			bool journeys = UserSettings::ReadInt(UserSettings::kJourneys) != 0;
			if (journeys != JourneyContent::Enabled()) saved = JourneyContent::SetEnabled(journeys) && saved;
			BoardShortcut::Clear(true, true);
			for (UInt32 ride = 0; ride < RideControls::kRideCount; ride++)
				RideControls::ClearUserPadOverrides((RideControls::Ride)ride);
			saved = RideControls::SaveUserPadOverrides() && saved;
			ConfigToGlobalValues(s_shippedGlobal, s_globalPreview);
			bool queued = false;
			for (UInt32 i = 0; i < s_vehicleRows.size() && !queued; i++)
				if (s_vehicleRows[i].global) queued = QueueRowApply(i);
			Log("config ui: every setting reset to the shipped defaults%s", saved ? "" : ", a save failed");
			if (!saved) strncpy_s(s_status, "RESET, BUT A SAVE FAILED. SEE NEW_VEGAS_DRIVABLES.LOG", _TRUNCATE);
			else if (!queued) strncpy_s(s_status, "EVERY SETTING IS BACK TO ITS DEFAULT", _TRUNCATE);
		}

		void ResetAllTips()
		{
			Hints::Reset();
			if (!Hints::Enabled()) Hints::SetEnabled(true);
			strncpy_s(s_status, "TIPS ON AND RESET, THEY'LL SHOW AGAIN AS YOU RIDE", _TRUNCATE);
		}

		void ResolveReset(ResetPromptPolicy::Choice choice)
		{
			ResetPromptPolicy::Choice chosen = s_resetPrompt.Choose(choice);
			if (chosen == ResetPromptPolicy::Choice::Settings) ResetAllSettings();
			else if (chosen == ResetPromptPolicy::Choice::Tips) ResetAllTips();
		}

		void UpdateResetPromptInput(bool togglePressed)
		{
			bool back = Nav(MenuNav::Action::Back);
			if (back || togglePressed) {
				if (back) ConsumeBack();
				ResolveReset(ResetPromptPolicy::Choice::Cancel);
				return;
			}
			s_resetPrompt.Move(s_nav.Horizontal());
			if (Nav(MenuNav::Action::Accept)) ResolveReset(s_resetPrompt.focus);
		}

		void DrawResetPrompt(ImDrawList* draw, const Canvas& canvas, const ImVec2& display)
		{
			if (!s_resetPrompt.open) return;
			ResetPromptPolicy::Choice clicked = ConfigResetPrompt::Draw(draw, canvas, display, s_resetPrompt.focus);
			if (clicked != ResetPromptPolicy::Choice::Count) ResolveReset(clicked);
		}

		void RequestInsaneMode(bool enable)
		{
			if (!enable) {
				s_insanePending = 2;
				strncpy_s(s_status, "INSANE MODE OFF, SPAWNS RETIRING", _TRUNCATE);
				return;
			}
			s_insanePromptOpen = true;
			s_insanePromptFocus = 0;
		}

		void ResolveInsanePrompt(bool unleash)
		{
			s_insanePromptOpen = false;
			s_insanePromptFocus = 0;
			if (!unleash) return;
			s_insanePending = 1;
			strncpy_s(s_status, "INSANE MODE ACTIVE FOR THIS SESSION", _TRUNCATE);
		}

		void UpdateInsanePromptInput(bool togglePressed)
		{
			bool back = Nav(MenuNav::Action::Back);
			if (back || togglePressed) {
				if (back) ConsumeBack();
				ResolveInsanePrompt(false);
				return;
			}
			if (s_nav.Horizontal() != 0) s_insanePromptFocus = 1 - s_insanePromptFocus;
			if (Nav(MenuNav::Action::Accept)) ResolveInsanePrompt(s_insanePromptFocus == 1);
		}

		void DrawInsanePrompt(ImDrawList* draw, const Canvas& canvas, const ImVec2& display)
		{
			if (!s_insanePromptOpen) return;
			constexpr float kX = 400, kY = 230, kW = 800, kH = 430;
			constexpr float kButtonW = 356, kButtonH = 58, kButtonGap = 20;
			SetLive(true);
			Backdrop(draw, display, 0.65f);
			Panel(draw, canvas, kX, kY, kW, kH);
			TextFit(draw, canvas, GameFonts::kGlowFutura, kX + 34, kY + 18, 42, kW - 68, Hud(1), "INSANE MODE (UNOFFICIAL CHEAT)");
			TextWrapped(draw, canvas, GameFonts::kLarge, kX + 36, kY + 84, 22, 29, kW - 72, Hud(0.85f),
				"Spawns disposable hostile maniacs in overpowered, armed vehicles who will hunt you, each other, and anyone nearby. "
				"They WILL kill non-essential quest NPCs and wreck towns.\n\n"
				"Make a manual save first and do not overwrite your main save while this is active. "
				"Insane Mode turns off automatically on reload, and any spawns saved mid-chaos retire when you load.");
			const char* labels[2] = {"CANCEL", "UNLEASH CHAOS"};
			int clicked = -1;
			for (unsigned i = 0; i < 2; ++i) {
				float x = kX + 34 + i * (kButtonW + kButtonGap);
				if (Button(draw, canvas, x, kY + kH - 130, kButtonW, kButtonH, labels[i], true, s_insanePromptFocus == i))
					clicked = (int)i;
			}
			TextFit(draw, canvas, GameFonts::kLarge, kX + 34, kY + kH - 50, 18, kW - 68, Hud(0.5f),
				PadGlyphs() ? "Stick or D-pad to choose, A to confirm, B cancels." : "Mouse or arrows to choose, Enter to confirm, Esc cancels.");
			if (clicked >= 0) ResolveInsanePrompt(clicked == 1);
		}

		UInt32 Follow(ListWindow& window, UInt32 focused, UInt32 visible, UInt32 count, const Rect& area)
		{
			if (focused != window.fitted) {
				window.first = MenuNav::KeepVisible(window.first, focused, visible, count);
				window.fitted = focused;
			}
			UInt32 last = count > visible ? count - visible : 0;
			if (s_mouseWheel != 0 && Hovered(area)) {
				if (s_mouseWheel < 0 && window.first < last) window.first++;
				else if (s_mouseWheel > 0 && window.first) window.first--;
			}
			if (window.first > last) window.first = last;
			return window.first;
		}

		void DrawStatus(ImDrawList* draw, const Canvas& canvas, const char* fallback, bool pending)
		{
			const char* text = s_status[0] ? s_status : fallback;
			if (text && *text)
				TextFit(draw, canvas, kLarge, kLeft + 16, kPromptY + 4, 20, 560, Hud(pending || s_status[0] ? 0.9f : 0.5f), text);
		}

		void DrawHeader(ImDrawList* draw, const Canvas& canvas, const char* title, const char* subtitle)
		{
			float width = Text(draw, canvas, kGlowFutura, 106, 70, 54, Hud(1), title);
			if (subtitle && *subtitle)
				TextFit(draw, canvas, kGlowLarge, 106 + width + 26, 88, 30, 560 - width, Hud(0.75f), subtitle);
			constexpr float kSize = 22;
			float gap = kSize * 1.3f, total = 0;
			for (UInt32 i = 0; i < kSectionCount; i++) total += TextWidth(kLarge, kSize, kSectionLabels[i]) + (i ? gap : 0);
			float right = 1494, glyph = PadGlyphs() ? 44 : 0;
			float x = right - total - glyph;
			if (glyph) {
				Image(draw, canvas.Box(x - glyph - 6, 78, 44, 44), "interface\\shared\\button\\glow_general_button_lt.dds", Hud(0.8f));
				Image(draw, canvas.Box(right - glyph + 6, 78, 44, 44), "interface\\shared\\button\\glow_general_button_rt.dds", Hud(0.8f));
			}
			int clicked = Tabs(draw, canvas, kLarge, x, 88, kSize, x + total, kSectionLabels, kSectionCount, s_section);
			if (clicked >= 0) EnterSection((UInt32)clicked);
		}

		//one editable setting: name and value, then a slider, the choices or the key
		void DrawSettingRow(ImDrawList* draw, const Canvas& canvas, float x, float y, float w, UInt32 index,
			RowView& row, const Config& config)
		{
			bool focused = index == s_activeSetting;
			bool capturing = s_keyCaptureSetting == (SInt32)index;
			const SettingDef& setting = row.def.setting;
			Rect hit = canvas.Box(x, y - 8, w, kSettingRowStep - 8);
			if (focused) Highlight(draw, canvas, x, y - 8, w, kSettingRowStep - 8, s_zone == MenuNav::Zone::Rows);
			else if (Hovered(hit)) MenuDraw::Filled(draw, hit, Hud(0.05f));
			float range = setting.maximum - setting.minimum;
			bool modified = fabsf(*row.value - row.authored) > range * 0.0001f;
			char value[64];
			FormatGlobalSetting(value, sizeof(value), *row.value, row.def, config, capturing);
			float valueWidth = Text(draw, canvas, kGlowLarge, x + w - 16, y, 26, Hud(focused || modified ? 1.0f : 0.8f), value, Align::Right);
			TextFit(draw, canvas, kGlowLarge, x + 16, y, 26, w - valueWidth - 56, Hud(focused ? 1.0f : 0.72f), setting.label);
			float lineY = y + 44;
			if (row.def.kind == kGlobalSlider) {
				float sx = x + 64, sw = w - 64 - (modified ? 250 : 80);
				Slider(draw, canvas, sx, lineY, sw, range > 0 ? (*row.value - setting.minimum) / range : 0, focused);
				int step = SliderArrows(draw, canvas, sx, lineY, sw, focused);
				if (step) { s_activeSetting = index; AdjustRow(row, step); }
				Rect bar = canvas.Box(sx, lineY - 8, sw, 40);
				if (Clicked(bar)) { s_activeSetting = index; s_dragSetting = (SInt32)index; }
				if (s_dragSetting == (SInt32)index && s_mouseDown[0]) {
					float t = Clamp((s_mouseX - bar.x) / bar.w, 0, 1);
					*row.value = SnapValue(setting.minimum + t * range, setting);
					s_status[0] = 0;
				}
			}
			else if (row.def.kind == kGlobalChoice || row.def.kind == kGlobalToggle) {
				static const char* const kToggle[] = { "OFF", "ON" };
				const char* const* options = row.def.kind == kGlobalToggle ? kToggle : row.def.choices;
				UInt32 count = row.def.kind == kGlobalToggle ? 2 : row.def.choiceCount;
				UInt32 chosen = (UInt32)(*row.value + 0.5f);
				float at = x + 64;
				for (UInt32 i = 0; options && i < count; i++) {
					float ow = TextWidth(kLarge, 21, options[i]);
					Rect option = canvas.Box(at - 8, lineY - 5, ow + 16, 32);
					if (i == chosen) Highlight(draw, canvas, at - 8, lineY - 5, ow + 16, 32, focused);
					Text(draw, canvas, kLarge, at, lineY, 21, Hud(i == chosen ? 1.0f : 0.45f), options[i]);
					if (Clicked(option)) { s_activeSetting = index; *row.value = (float)i; s_status[0] = 0; }
					at += ow + 34;
				}
			}
			else if (row.def.kind == kGlobalKey) {
				char hint[64] = {};
				UInt32 ride = 0, padRow = 0;
				if (capturing) strcpy_s(hint, "PRESS THE NEW KEY");
				else if (focused && !PadGlyphs()) sprintf_s(hint, "%s TO CHANGE", NavName(MenuNav::Action::Accept));
				else if (focused && PadRowFor(row.def, ride, padRow))
					sprintf_s(hint, "KEYBOARD ONLY, %s FOR THE PAD BUTTON", NavName(MenuNav::Action::Accept));
				else if (focused) strcpy_s(hint, "KEYBOARD ONLY");
				Text(draw, canvas, kLarge, x + 64, lineY, 20, Hud(capturing ? 1.0f : 0.5f), hint);
				if (focused && !capturing && Clicked(canvas.Box(x + w - valueWidth - 30, y - 4, valueWidth + 30, 36)))
					BeginKeyCapture(index);
			}
			if (modified && !capturing && row.def.kind == kGlobalSlider) {
				char saved[80], authored[64];
				FormatGlobalSetting(authored, sizeof(authored), row.authored, row.def, config);
				sprintf_s(saved, "SAVED %s", authored);
				Text(draw, canvas, kLarge, x + w - 16, lineY + 2, 19, Hud(0.55f), saved, Align::Right);
			}
			if (Clicked(hit) && s_activeSetting != index) {
				s_activeSetting = index;
				if (s_keyCaptureSetting != (SInt32)index) s_keyCaptureSetting = -1;
			}
		}

		void DrawSettingNotes(ImDrawList* draw, const Canvas& canvas, float x, float w, RowView& row,
			const Config& config, bool powertrain)
		{
			TextFit(draw, canvas, kGlowLarge, x, 216, 27, w, Hud(1), row.def.setting.label);
			Rule(draw, canvas, x - 8, 260, w + 8, 0.35f);
			unsigned lines = TextWrapped(draw, canvas, kLarge, x, 276, 21, 28, w, Hud(0.8f), row.def.setting.description);
			float y = 276 + (lines ? lines : 1) * 28.0f + 30;
			if (y < 440) y = 440;
			auto readout = [&](const char* label, const char* value, const char* note, bool warn) {
				Text(draw, canvas, kLarge, x, y, 19, Hud(0.55f), label);
				float vw = Text(draw, canvas, kGlowLarge, x, y + 24, 27, Hud(1), value);
				if (note && *note) TextFit(draw, canvas, kLarge, x + vw + 14, y + 29, 19, w - vw - 14, Hud(warn ? 1.0f : 0.55f), note);
				y += 72;
			};
			if (powertrain) {
				PerformanceEstimate estimate = EstimatePerformance(config);
				VehicleTorqueLimits limits = GetVehicleTorqueLimits(config);
				char value[64];
				if (!estimate.drivetrain) readout("TORQUE", "DIRECT DRIVE", "", false);
				else {
					sprintf_s(value, "%.0f N M", estimate.effectiveTorque);
					char note[48];
					if (estimate.torqueLimited) sprintf_s(note, "LIMIT, ASKED %.0f", estimate.requestedTorque);
					else sprintf_s(note, "OF %.0f", limits.maximum);
					readout("TORQUE AT THE WHEELS", value, note, estimate.torqueLimited);
				}
				if (estimate.drivetrain && estimate.gearLimit > 0) {
					FormatSetting(value, sizeof(value), estimate.gearLimit, ResolveSetting(0, 1, config, config, config), config);
					readout("GEARED TOP SPEED", value, estimate.gearingLimited ? "THIS IS THE LIMIT" : "HEADROOM", estimate.gearingLimited);
				}
				if (estimate.drivetrain) {
					sprintf_s(value, "%.2f G", estimate.launchG);
					readout("LAUNCH", value, estimate.gripLimited ? "GRIP LIMITED" : "TORQUE LIMITED", false);
				}
				return;
			}
			char saved[64];
			FormatGlobalSetting(saved, sizeof(saved), row.authored, row.def, config);
			readout("SAVED", saved, "", false);
		}

		//the WORLD tab's lists are the table's categories past the SETTINGS ones
		const GlobalSettingDef& WorldDef(unsigned list, unsigned row) { return kGlobalSettings[kWorldSwitches + list][row]; }

		void WorldSet(unsigned list, unsigned row, float value)
		{
			const SettingDef& setting = WorldDef(list, row).setting;
			s_globalPreview[kWorldSwitches + list][row] = Clamp(value, setting.minimum, setting.maximum);
		}

		void WorldStep(unsigned list, unsigned row, int direction)
		{
			RowView view;
			view.def = WorldDef(list, row);
			view.value = &s_globalPreview[kWorldSwitches + list][row];
			AdjustRow(view, direction);
		}

		void WorldPrint(unsigned list, unsigned row, char* text, size_t size)
		{
			const GlobalSettingDef& def = WorldDef(list, row);
			float value = s_globalPreview[kWorldSwitches + list][row];
			if (def.kind == kGlobalToggle) snprintf(text, size, "%s", value >= 0.5f ? "ON" : "OFF");
			else snprintf(text, size, "%g%s", value, def.setting.unit ? def.setting.unit : "");
		}

		WorldPage::Host WorldHost()
		{
			WorldPage::Host host;
			host.count = [](unsigned list) -> unsigned {
				return kGlobalSettingCounts[kWorldSwitches + list];
			};
			host.label = [](unsigned list, unsigned row) {
				return WorldDef(list, row).setting.label;
			};
			host.note = [](unsigned list, unsigned row) {
				return WorldDef(list, row).setting.description;
			};
			host.key = [](unsigned list, unsigned row) {
				return WorldDef(list, row).key ? WorldDef(list, row).key : "";
			};
			host.toggle = [](unsigned list, unsigned row) {
				return WorldDef(list, row).kind == kGlobalToggle;
			};
			host.value = [](unsigned list, unsigned row) {
				return s_globalPreview[kWorldSwitches + list][row];
			};
			host.set = WorldSet;
			host.step = WorldStep;
			host.print = WorldPrint;
			host.wheel = s_mouseWheel;
			host.status = s_status;
			host.debugSpawning = GarageAccess::Debug();
			host.insaneActive = s_insanePending ? s_insanePending == 1 : InsaneMode::Active();
			host.insaneCount = InsaneMode::ActiveCount();
			host.requestInsane = RequestInsaneMode;
			host.back = NavPrompt(MenuNav::Action::Back, "BACK");
			return host;
		}

		//a change on the WORLD tab is saved as it is made
		void ApplyWorldChanges()
		{
			if (s_section == kSectionWorld && GlobalSelected() && !Busy() && GlobalPreviewModified()) QueueRowApply(s_selectedVehicle);
		}

		void DrawSettingsPage(ImDrawList* draw, const Canvas& canvas)
		{
			if (s_selectedVehicle >= s_vehicleRows.size()) return;
			VehicleRow& vehicle = s_vehicleRows[s_selectedVehicle];
			bool global = vehicle.global;
			Config config = PreviewConfig();
			UInt32 categories = ActiveCategoryCount();
			if (s_selectedCategory >= categories) s_selectedCategory = 0;
			const char* labels[kGlobalCategoryCount];
			for (UInt32 i = 0; i < categories; i++)
				labels[i] = global ? kGlobalCategories[i]
					: i == kWeaponsCategory && UsesHoverBikeThrusters(vehicle.authored) ? "HOVER" : kCategories[i];
			float rowsX = kLeft, rowsW = 920;
			if (categories > kSettingsListThreshold) {
				Rect area = canvas.Box(kLeft, kCategoryListTop - 3, 250, kCategoryStep * kVisibleCategories);
				UInt32 first = Follow(s_categoryWindow, s_selectedCategory, kVisibleCategories, categories, area);
				for (UInt32 slot = 0; slot < kVisibleCategories && first + slot < categories; slot++) {
					UInt32 i = first + slot;
					float y = kCategoryListTop + slot * kCategoryStep;
					Rect row = canvas.Box(kLeft, y - 3, 250, kCategoryStep - 3);
					bool chosen = i == s_selectedCategory;
					if (chosen) Highlight(draw, canvas, kLeft, y - 3, 250, kCategoryStep - 3, s_zone == MenuNav::Zone::List);
					else if (Hovered(row)) MenuDraw::Filled(draw, row, Hud(0.05f));
					TextFit(draw, canvas, kLarge, kLeft + 12, y, 22, 226, Hud(chosen ? 1.0f : 0.55f), labels[i]);
					if (Clicked(row)) {
						s_zone = MenuNav::Zone::List;
						if (!chosen) {
							SelectCategory(i);
							s_activeSetting = 0;
							s_keyCaptureSetting = -1;
						}
					}
				}
				Scrollbar(draw, canvas, kLeft + 262, kCategoryListTop - 3, kCategoryStep * kVisibleCategories, first,
					kVisibleCategories, categories);
				RuleVertical(draw, canvas, kLeft + 270, 208, 590);
				rowsX = kLeft + 290;
				rowsW = 640;
				char hint[48];
				sprintf_s(hint, "%s / %s  CATEGORY", NavName(MenuNav::Action::PrevZone), NavName(MenuNav::Action::NextZone));
				Text(draw, canvas, kLarge, kLeft + 16, kSubTabY, 22, Hud(0.5f), hint);
			}
			else {
				int clicked = Tabs(draw, canvas, kLarge, kLeft + 16, kSubTabY, 22, kRight - 10, labels, categories, s_selectedCategory,
					s_zone == MenuNav::Zone::Tabs);
				if (clicked >= 0) {
					s_zone = MenuNav::Zone::Tabs;
					if ((UInt32)clicked != s_selectedCategory) {
						SelectCategory((UInt32)clicked);
						s_activeSetting = 0;
					}
				}
			}
			Rule(draw, canvas, kLeft, kRuleY, kRight - kLeft);
			UInt32 count = ActiveSettingCount();
			if (s_activeSetting >= count) s_activeSetting = 0;
			Rect rowsArea = canvas.Box(rowsX, kSettingRowsTop - 8, rowsW, kSettingRowStep * kVisibleSettingRows);
			UInt32 firstRow = Follow(s_rowWindow, s_activeSetting, kVisibleSettingRows, count, rowsArea);
			for (UInt32 slot = 0; slot < kVisibleSettingRows && firstRow + slot < count; slot++) {
				UInt32 i = firstRow + slot;
				RowView row;
				UInt32 was = s_activeSetting;
				if (SettingRow(i, config, row))
					DrawSettingRow(draw, canvas, rowsX, kSettingRowsTop + slot * kSettingRowStep, rowsW, i, row, config);
				if (s_activeSetting != was || s_dragSetting == (SInt32)i) s_zone = MenuNav::Zone::Rows;
			}
			Scrollbar(draw, canvas, rowsX + rowsW + 8, kSettingRowsTop - 8, kSettingRowStep * kVisibleSettingRows, firstRow,
				kVisibleSettingRows, count);
			if (!s_mouseDown[0]) s_dragSetting = -1;
			config = PreviewConfig();
			RowView active;
			float notesX = rowsX + rowsW + 40;
			RuleVertical(draw, canvas, notesX - 20, 208, 560);
			if (SettingRow(s_activeSetting, config, active))
				DrawSettingNotes(draw, canvas, notesX, kRight - notesX - 10, active, config,
					!global && !ProfileSettingsSelected() && s_selectedCategory == 0);

			bool modified = CurrentModified();
			char cameraHint[96] = {};
			UInt32 trimScan = !s_vehicleRows.empty() && s_vehicleRows[0].global
				? s_vehicleRows[0].authored.keyTrimToggle
				: vehicle.authored.keyTrimToggle;
			if (!modified && !global && s_selectedCategory == kVehicleCameraCategory && trimScan) {
				char trimKey[32] = {};
				FormatKey(trimKey, sizeof(trimKey), trimScan);
				snprintf(cameraHint, sizeof(cameraHint), "DISTANCE AND HEIGHT: TRIM WHILE RIDING, %s", trimKey);
			}
			const char* fallback = modified                    ? (global ? "UNSAVED SETTINGS" : "UNSAVED TUNING")
				: global                                       ? "DISPLAY, CAMERA AND KEYS APPLY AT ONCE, DRIVING ON THE NEXT RIDE"
				: s_selectedCategory == kVehicleCameraCategory ? cameraHint
				: UsesRotorcraftPresentation(vehicle.authored) ? "WEAPONS APPLY AT ONCE, HANDLING ON THE NEXT RIDE"
															   : "SAVED TUNING APPLIES ON THE NEXT RIDE";
			DrawStatus(draw, canvas, fallback, modified);
			RowView focusedRow;
			bool keyRow = SettingRow(s_activeSetting, config, focusedRow) && focusedRow.def.kind == kGlobalKey && global;
			UInt32 padRide = 0, padRow = 0;
			bool padTarget = keyRow && PadGlyphs() && PadRowFor(focusedRow.def, padRide, padRow);
			const char* change = !keyRow ? "CHANGE" : !PadGlyphs() ? "REBIND" : padTarget ? "PAD BUTTON" : "KEYBOARD ONLY";
			Prompt prompts[kSettingsPromptCount] = {
				NavPrompt(MenuNav::Action::Accept, change,
					focusedRow.def.kind != kGlobalSlider && !Busy() && (!keyRow || !PadGlyphs() || padTarget)),
				{"x", "R", "RESTORE", modified && !Busy()},
				{"y", "ENTER", "APPLY", modified && !Busy()},
				{"back", "DEL", "RESET", !Busy()},
				NavPrompt(MenuNav::Action::Back, global ? "CLOSE" : "BACK")};
			UInt32 promptCount = SettingsPromptCount();
			if (!global) prompts[promptCount - 1] = prompts[kSettingsPromptCount - 1];
			int focusedPrompt = s_zone == MenuNav::Zone::Prompts ? (int)s_promptFocus : -1;
			int clicked = Prompts(draw, canvas, 1496, kPromptY, prompts, promptCount, focusedPrompt);
			if (clicked >= 0) SettingsPrompt((UInt32)clicked, Via::Mouse);
		}

		void OpenGarageManage()
		{
			if (Busy() || s_selectedVehicle >= s_vehicleRows.size()) return;
			const VehicleRow& row = s_vehicleRows[s_selectedVehicle];
			if (row.refID) GarageManage::Open(row.refID, row.name);
		}

		void ApplyGarageManage(const GarageManage::Outcome& outcome)
		{
			if (outcome.delivery) {
				if (s_selectedVehicle < s_vehicleRows.size() && s_vehicleRows[s_selectedVehicle].refID == outcome.delivery
					&& s_vehicleRows[s_selectedVehicle].formID == outcome.base) QueueSpawn(s_selectedVehicle, outcome.fee);
				return;
			}
			if (outcome.changed) BuildVehicleRows();
			strncpy_s(s_status, outcome.status, _TRUNCATE);
		}

		void UpdateGarageManageInput(bool togglePressed)
		{
			bool back = Nav(MenuNav::Action::Back);
			if (back) ConsumeBack();
			if (togglePressed) {
				GarageManage::Close();
				return;
			}
			GarageManage::Outcome outcome;
			if (GarageManage::Input(s_nav.Horizontal(), Nav(MenuNav::Action::Accept), back, outcome)) ApplyGarageManage(outcome);
		}

		void DrawGarageManage(ImDrawList* draw, const Canvas& canvas, const ImVec2& display)
		{
			GarageManage::Outcome outcome;
			if (GarageManage::Draw(draw, canvas, display, outcome)) ApplyGarageManage(outcome);
		}

		void DrawGarage(ImDrawList* draw, const Canvas& canvas)
		{
			static std::vector<GaragePage::Ride> rides;
			rides.clear();
			UInt32 selected = 0;
			for (UInt32 i = 0; i < s_familyRows.size(); i++) {
				const VehicleRow& row = s_vehicleRows[s_familyRows[i]];
				rides.push_back({ row.name, &row.authored, row.formID });
				if (s_familyRows[i] == s_selectedVehicle) selected = i;
			}
			const char* families[kFamilyCount];
			for (UInt32 i = 0; i < s_familyActiveCount; i++) families[i] = kFamilyLabels[s_familyActive[i]];
			GaragePage::Model model;
			model.rides = rides.data();
			model.count = (UInt32)rides.size();
			model.selected = selected;
			model.scroll = s_garageScroll;
			model.families = families;
			model.familyCount = s_familyActiveCount;
			model.family = s_family;
			model.totalRides = s_vehicleRows.empty() ? 0 : (UInt32)s_vehicleRows.size() - 1;
			UInt32 base = s_selectedVehicle < s_vehicleRows.size() ? s_vehicleRows[s_selectedVehicle].formID : 0;

			const char* refusal = SpawnRefusal(base);
			model.canSpawn = !Busy() && !refusal;
			model.spawnLabel = s_selectedVehicle < s_vehicleRows.size()
				? s_vehicleRows[s_selectedVehicle].access.action
				: "RETRIEVE";
			model.canRecover = !Busy() && PlayerRecoveryVehicle() != 0;
			model.canKit = !Busy() && KitPage::Available(SelectedKitVehicle());
			model.canManage = !Busy() && s_selectedVehicle < s_vehicleRows.size() && s_vehicleRows[s_selectedVehicle].refID;
			model.status = s_status[0] ? s_status : s_selectedVehicle < s_vehicleRows.size() ? s_vehicleRows[s_selectedVehicle].access.status
																							 : "";
			model.search = s_search;
			model.searchFocused = s_searchFocused;
			Config global;
			if (GetGlobalConfig(global)) model.speedUnits = global.speedUnits;
			GaragePage::Result result = GaragePage::Draw(draw, canvas, model, s_mouseWheel);
			switch (result.action) {
			case GaragePage::Action::Select:
				if (result.value < s_familyRows.size()) SelectVehicle(s_familyRows[result.value]);
				break;
			case GaragePage::Action::Family: GarageFamilyAt(result.value); break;
			case GaragePage::Action::Scroll: {
				UInt32 maximum = s_familyRows.size() > GaragePage::kVisibleRows ? (UInt32)s_familyRows.size() - GaragePage::kVisibleRows : 0;
				s_garageScroll = result.value > maximum ? maximum : result.value;
				break;
			}
			case GaragePage::Action::Recover: QueueRecovery(); break;
			case GaragePage::Action::Spawn: QueueSpawn(s_selectedVehicle); break;
			case GaragePage::Action::Tuning: OpenTuning(); break;
			case GaragePage::Action::Showroom: if (!Busy()) ShowroomPage::Open(); break;
			case GaragePage::Action::Close: RequestClose(Via::Mouse); break;
			case GaragePage::Action::FocusSearch: s_searchFocused = true; break;
			case GaragePage::Action::ClearSearch: ClearGarageSearch(); break;
			case GaragePage::Action::Stable: EnterSection(kSectionHorses); break;
			case GaragePage::Action::Kit: OpenKit(); break;
			case GaragePage::Action::Manage: OpenGarageManage(); break;
			default: break;
			}
		}

		SInt32 RideKeyRow(RideControls::Action action)
		{
			static const auto rows = [] {
				std::array<SInt32, RideControls::kActionCount> result;
				result.fill(-1);
				for (UInt32 row = 0; row < kGlobalSettingCounts[kKeysCategory]; ++row) {
					const auto& def = kGlobalSettings[kKeysCategory][row];
					if (def.kind != kGlobalKey) continue;
					auto action = ControlsKeysPage::ActionFor(def.uintMember);
					if (action != RideControls::Action::Count) result[(UInt32)action] = row;
				}
				return result;
			}();
			return action < RideControls::Action::Count ? rows[(UInt32)action] : -1;
		}

		void EditRideBinding(RideControls::Action action, bool pad, bool unbind)
		{
			if (Busy()) return;
			if (action == RideControls::Action::UseSkateboard) {
				if (unbind) {
					if (pad) BoardShortcut::SetChord(0, 0, RideControls::MenuChord(), s_status, sizeof(s_status));
					else BoardShortcut::SetKey(0, s_toggleKey, s_status, sizeof(s_status));
				} else {
					BeginPadCapture(s_padRow);
					s_boardCapture = {true, !pad, false};
					strcpy_s(s_status, pad ? "RELEASE THE BUTTONS, THEN HOLD TWO TOGETHER" : "PRESS A KEY  /  ESC CANCELS  /  BACKSPACE UNBINDS");
				}
				return;
			}
			if (pad) {
				if (!ControlsKeysPage::HasPadCell(action)) {
					strcpy_s(s_status, "THIS ACTION HAS NO EDITABLE PAD BUTTON");
					return;
				}
				BeginPadCapture(s_padRow);
				if (unbind) BindPadRow(RideControls::kPadNone);
				return;
			}
			SInt32 row = RideKeyRow(action);
			if (row < 0) {
				strcpy_s(s_status, RideControls::DefaultKey(action).source == RideControls::Source::Control ? "CHANGE THIS BINDING IN THE GAME'S CONTROLS MENU" : "THIS ACTION HAS NO EDITABLE KEY");
				return;
			}
			EnterSection(kSectionSettings);
			if (s_section != kSectionSettings || !GlobalSelected()) return;
			s_selectedCategory = kKeysCategory;
			s_activeSetting = (UInt32)row;
			s_zone = MenuNav::Zone::Rows;
			if (unbind) UnbindSetting(s_activeSetting);
			else BeginKeyCapture(s_activeSetting);
		}

		UInt32 ControlsPromptCount() { return s_padView >= 2 ? 1 : s_padView == 1 ? 3
																				  : 4; }

		void ControlsPrompt(UInt32 index, Via via)
		{
			if (index + 1 == ControlsPromptCount()) {
				RequestClose(via);
				return;
			}
			if (s_padView == 1) {
				if (index == 0) Hints::SetEnabled(!Hints::Enabled());
				else {
					Hints::Reset();
					strncpy_s(s_status, "TIPS RESET, THEY'LL SHOW AGAIN AS YOU RIDE", _TRUNCATE);
				}
				return;
			}
			if (s_padView != 0 || s_padCapture >= 0) return;
			RideControls::PadRow rows[kPadRowCapacity];
			UInt32 count = CurrentPadRows(rows);
			if (index <= 1 && s_padRow < count)
				EditRideBinding(rows[s_padRow].action, via == Via::Pad || (via == Via::Mouse && PadGlyphs()), index == 1);
			else if (index == 2) {
				RideControls::ClearUserPadOverrides((RideControls::Ride)s_padRide);
				RideControls::SaveUserPadOverrides();
				sprintf_s(s_status, "%s PAD BUTTONS RESET", RideControls::kRideLabels[s_padRide]);
			}
		}

		void DrawControls(ImDrawList* draw, const Canvas& canvas)
		{
			int view = Tabs(draw, canvas, kLarge, kLeft + 16, kSubTabY, 23, 700, kPadViews, _countof(kPadViews), s_padView, s_zone == MenuNav::Zone::Tabs);
			if (view >= 0 && s_padCapture < 0) { s_padView = (UInt32)view; s_padRow = s_padScroll = 0; s_status[0] = 0; s_zone = MenuNav::Zone::Tabs; }
			bool guides = s_padView == kGuideView;
			UInt32 countLeft = guides ? (UInt32)FeatureGuides::Count : RideControls::kRideCount;
			UInt32& selection = guides ? s_guideIndex : s_padRide;
			const char* note = guides ? "SELECT A GUIDE TO READ IT AGAIN"
				: s_padView == 2      ? "YOUR BEST FOR EACH RIDE, SAVED WITH THIS CHARACTER"
				: s_padView == 1      ? "A TICK MEANS YOU'VE DONE IT, THAT TIP WON'T SHOW AGAIN"
									  : "KEYBOARD BINDS ACROSS RIDES. PAD BUTTONS APPLY TO THIS RIDE.";
			TextFit(draw, canvas, kLarge, kRight - 10, kSubTabY + 2, 20, 700, Hud(0.5f), note, Align::Right);
			Rule(draw, canvas, kLeft, kRuleY, kRight - kLeft);
			Rect rideArea = canvas.Box(kLeft, kRideListTop - 6, 260, kRideStep * kVisibleRides);
			UInt32 firstRide = Follow(s_rideWindow, selection, kVisibleRides, countLeft, rideArea);
			for (UInt32 slot = 0; slot < kVisibleRides && firstRide + slot < countLeft; slot++) {
				UInt32 ride = firstRide + slot;
				float y = kRideListTop + slot * kRideStep;
				Rect row = canvas.Box(kLeft, y - 6, 260, kRideStep - 4);
				bool chosen = ride == selection;
				if (chosen) Highlight(draw, canvas, kLeft, y - 6, 260, kRideStep - 4, s_zone == MenuNav::Zone::List);
				else if (Hovered(row)) MenuDraw::Filled(draw, row, Hud(0.05f));
				TextFit(draw, canvas, kLarge, kLeft + 12, y, 23, 236, Hud(chosen ? 1.0f : 0.55f), guides ? FeatureGuides::Title(ride) : RideControls::kRideLabels[ride]);
				if (s_padCapture < 0 && Clicked(row)) {
					s_zone = MenuNav::Zone::List;
					if (!chosen) {
						selection = ride;
						s_padRow = s_padScroll = 0;
					}
				}
			}
			Scrollbar(draw, canvas, kLeft + 272, kRideListTop - 6, kRideStep * kVisibleRides, firstRide, kVisibleRides,
				countLeft);
			RuleVertical(draw, canvas, kLeft + 280, 208, 560);
			float x = kLeft + 300, right = kRight - 20;
			RideControls::Ride ride = (RideControls::Ride)s_padRide;
			Rect list = canvas.Box(x, 210, right - x, 560);
			if (guides || s_padView == 2) {
				if (guides) {
					FeatureGuides::Card card;
					FeatureGuides::Describe(selection, s_usingPad, card);
					TextFit(draw, canvas, kGlowFutura, x + 20, 222, 40, right - x - 40, Hud(1), card.title);
					TextWrapped(draw, canvas, kLarge, x + 20, 298, 26, 36, right - x - 60, Hud(0.85f), card.text);
				} else {
					UInt32 lineCount = RecordsView::LineCount(ride);
					UInt32 maximum = lineCount > kVisiblePadRows ? lineCount - kVisiblePadRows : 0;
					if (Hovered(list) && s_mouseWheel != 0) {
						SInt32 next = (SInt32)s_padScroll + (s_mouseWheel < 0 ? 1 : -1);
						s_padScroll = (UInt32)(next<0 ? 0 : next>(SInt32) maximum ? (SInt32)maximum : next);
					}
					if (s_padScroll > maximum) s_padScroll = maximum;
					RecordsView::Draw(draw, canvas, x + 12, 212, right, 38, kVisiblePadRows, ride, 255, nullptr, s_padScroll);
					Scrollbar(draw, canvas, right + 8, 210, 37.0f * kVisiblePadRows, s_padScroll, kVisiblePadRows, lineCount);
				}
				Prompt prompts[1] = { NavPrompt(MenuNav::Action::Back, "CLOSE") };
				int clicked = Prompts(draw, canvas, 1496, kPromptY, prompts, 1, s_zone == MenuNav::Zone::Prompts ? (int)s_promptFocus : -1);
				if (clicked >= 0) ControlsPrompt((UInt32)clicked, Via::Mouse);
				return;
			}
			if (s_padView == 1) {
				unsigned tips[kPadRowCapacity];
				unsigned tipCount = Hints::TipsFor(ride, tips, kPadRowCapacity);
				UInt32 maximum = tipCount > kVisiblePadRows ? tipCount - kVisiblePadRows : 0;
				if (Hovered(list) && s_mouseWheel != 0) {
					SInt32 next = (SInt32)s_padScroll + (s_mouseWheel < 0 ? 1 : -1);
					s_padScroll = (UInt32)(next < 0 ? 0 : next > (SInt32)maximum ? (SInt32)maximum : next);
				}
				if (s_padScroll > maximum) s_padScroll = maximum;
				for (UInt32 slot = 0; slot < kVisiblePadRows; slot++) {
					UInt32 index = s_padScroll + slot;
					if (index >= tipCount) break;
					float y = 214 + slot * 37.0f;
					bool learned = Hints::TipLearned(tips[index]);
					Rect box = canvas.Box(x + 12, y + 4, 20, 20);
					MenuDraw::Outline(draw, box, Hud(learned ? 0.9f : 0.4f), 0, 2 * canvas.scale);
					if (learned) MenuDraw::Filled(draw, canvas.Box(x + 17, y + 9, 10, 10), Hud(0.9f));
					char tip[512];
					Hints::TipText(tips[index], ride, tip, sizeof(tip), s_usingPad);
					TextFit(draw, canvas, kLarge, x + 46, y, 21, right - x - 60, Hud(learned ? 0.45f : 0.85f), tip);
				}
				if (!tipCount) Text(draw, canvas, kLarge, x + 12, 214, 22, Hud(0.5f), "NO TIPS FOR THIS RIDE");
				Scrollbar(draw, canvas, right + 8, 210, 37.0f * kVisiblePadRows, s_padScroll, kVisiblePadRows, tipCount);
				DrawStatus(draw, canvas, Hints::Enabled() ? "TIPS ARE ON" : "TIPS ARE OFF", false);
				Prompt prompts[3] = {
					{ "x", "T", Hints::Enabled() ? "TURN TIPS OFF" : "TURN TIPS ON" },
					{ "y", "R", "RESET TIPS" },
					NavPrompt(MenuNav::Action::Back, "CLOSE"),
				};
				int clicked = Prompts(draw, canvas, 1496, kPromptY, prompts, 3, s_zone == MenuNav::Zone::Prompts ? (int)s_promptFocus : -1);
				if (clicked >= 0) ControlsPrompt((UInt32)clicked, Via::Mouse);
				return;
			}
			RideControls::PadRow rows[kPadRowCapacity];
			UInt32 count = CurrentPadRows(rows);
			if (count > kVisiblePadRows && Hovered(list) && s_mouseWheel != 0 && s_padCapture < 0) {
				SInt32 next = (SInt32)s_padScroll + (s_mouseWheel < 0 ? 1 : -1);
				SInt32 maximum = (SInt32)count - (SInt32)kVisiblePadRows;
				s_padScroll = (UInt32)(next < 0 ? 0 : next > maximum ? maximum : next);
			}
			Text(draw, canvas, kLarge, x + 352, kRuleY - 22, 17, Hud(0.65f), "KEYBOARD");
			Text(draw, canvas, kLarge, right - 318, kRuleY - 22, 17, Hud(0.65f), "CONTROLLER");
			for (UInt32 slot = 0; slot < kVisiblePadRows; slot++) {
				UInt32 index = s_padScroll + slot;
				if (index >= count) break;
				const RideControls::PadRow& entry = rows[index];
				float y = 214 + slot * 37.0f;
				char keyboard[96], key[48], chord[64]{};
				SInt32 setting = RideKeyRow(entry.action);
				if (entry.action == RideControls::Action::UseSkateboard) {
					FormatKey(keyboard, sizeof(keyboard), BoardShortcut::Get().key);
					BoardShortcut::ChordLabel(chord, sizeof(chord));
					if ((SInt32)index == s_padCapture) {
						if (s_boardCapture.keyboard) strcpy_s(keyboard, "PRESS A KEY");
						else strcpy_s(chord, "HOLD TWO BUTTONS");
					}
				} else if (setting >= 0) {
					FormatKey(key, sizeof(key), (UInt32)s_globalAuthored[kKeysCategory][setting]);
					strcpy_s(keyboard, key);
				} else {
					Hints::KeyLabel(entry.action, key);
					sprintf_s(keyboard, RideControls::DefaultKey(entry.action).source == RideControls::Source::Control ? "%s  /  GAME CONTROLS" : "%s  /  FIXED", key);
				}
				auto cell = ControlsKeysPage::DrawRow(draw, canvas, x, y, right, ride, entry, keyboard,
					index == s_padRow, s_zone == MenuNav::Zone::Rows, (SInt32)index == s_padCapture, chord[0] ? chord : nullptr);
				if (s_padCapture < 0 && cell != ControlsKeysPage::Cell::None) {
					s_padRow = index;
					s_zone = MenuNav::Zone::Rows;
					if (cell != ControlsKeysPage::Cell::Action) {
						EditRideBinding(entry.action, cell == ControlsKeysPage::Cell::Pad, false);
						if (s_section != kSectionControls) return;
					}
				}
			}
			Scrollbar(draw, canvas, right + 8, 210, 37.0f * kVisiblePadRows, s_padScroll, kVisiblePadRows, count);
			DrawStatus(draw, canvas, "SELECT A KEY OR PAD BUTTON TO REBIND", s_padCapture >= 0);
			char resetLabel[40];
			sprintf_s(resetLabel, "RESET %s PAD", RideControls::kRideLabels[s_padRide]);
			Prompt prompts[4] = {
				NavPrompt(MenuNav::Action::Accept, PadGlyphs() ? "REBIND PAD" : "REBIND KEY", s_padCapture < 0 && s_padRow < count),
				{"x", "DEL", PadGlyphs() ? "UNBIND PAD" : "UNBIND KEY", s_padCapture < 0 && s_padRow < count},
				{"y", "R", resetLabel, s_padCapture < 0},
				NavPrompt(MenuNav::Action::Back, "CLOSE")};
			int clicked = Prompts(draw, canvas, 1496, kPromptY, prompts, 4, s_zone == MenuNav::Zone::Prompts ? (int)s_promptFocus : -1);
			if (clicked >= 0) ControlsPrompt((UInt32)clicked, Via::Mouse);
		}

		void HorseAction(UInt32 which)
		{
			const HorseOwnership::StableHorseInfo* selected = SelectedStableHorse();
			bool ready = s_pendingStableAction == kHorseStableNone && !s_horseNamePending;
			if (!ready) return;
			if (which == 0 && selected && selected->available && !selected->active && !selected->dead
				&& (!selected->ridden || selected->riddenByPlayer) && !selected->hostile)
				QueueHorseStableAction(kHorseStableActivate, selected->name.refID);
			else if (which == 1 && selected && selected->available && !selected->dead && !selected->stolen) BeginHorseName(selected->name);
			else if (which == 2 && selected && !selected->ridden) QueueHorseStableAction(kHorseStableRemove, selected->name.refID);
			else if (which == 3 && s_targetHorseValid && !s_targetHorseInfo.stabled && !s_targetHorseInfo.dead
				&& s_targetHorseInfo.riddenByPlayer && !s_targetHorseInfo.hostile)
				QueueHorseStableAction(kHorseStableAdd, s_targetHorseInfo.name.refID);
		}

		void DrawHorses(ImDrawList* draw, const Canvas& canvas)
		{
			char line[160];
			if (s_targetHorseValid) {
				const char* state = s_targetHorseInfo.stabled ? StableStatus(s_targetHorseInfo)
					: s_targetHorseInfo.dead ? "DEAD"
					: !s_targetHorseInfo.riddenByPlayer ? "NO LONGER RIDDEN"
					: s_targetHorseInfo.hostile ? "FRIGHTENED"
					: s_targetHorseInfo.requiresTheft ? "TAKING IT COUNTS AS THEFT"
					: "NOT IN YOUR STABLE YET";
				sprintf_s(line, "RIDING  %s", s_targetHorseInfo.name.displayName);
				float w = TextFit(draw, canvas, kGlowLarge, kLeft + 16, kSubTabY - 4, 27, 700, Hud(1), line);
				TextFit(draw, canvas, kLarge, kLeft + 16 + w + 24, kSubTabY + 1, 21, 1300 - w - 40,
					Hud(s_targetHorseInfo.requiresTheft ? 1.0f : 0.55f), state);
			} else Text(draw, canvas, kLarge, kLeft + 16, kSubTabY, 22, Hud(0.5f), "RIDE A MOUNT BEFORE OPENING THIS TO ADD IT");
			sprintf_s(line, "%u IN YOUR STABLE", (UInt32)s_stableRows.size());
			Text(draw, canvas, kLarge, kRight - 10, kSubTabY + 2, 20, Hud(0.5f), line, Align::Right);
			Rule(draw, canvas, kLeft, kRuleY, kRight - kLeft);

			constexpr float kStep = 44, kListW = 520;
			Rect list = canvas.Box(kLeft, 212, kListW, kStep * kVisibleStableRows);
			if (s_stableRows.size() > kVisibleStableRows && Hovered(list) && s_mouseWheel != 0) {
				SInt32 next = (SInt32)s_stableScroll + (s_mouseWheel < 0 ? 1 : -1);
				SInt32 maximum = (SInt32)s_stableRows.size() - kVisibleStableRows;
				s_stableScroll = (UInt32)(next < 0 ? 0 : next > maximum ? maximum : next);
			}
			for (UInt32 slot = 0; slot < kVisibleStableRows; slot++) {
				UInt32 index = s_stableScroll + slot;
				if (index >= s_stableRows.size()) break;
				const HorseOwnership::StableHorseInfo& info = s_stableRows[index];
				float y = 216 + slot * kStep;
				Rect row = canvas.Box(kLeft, y - 6, kListW, kStep - 4);
				bool chosen = info.name.refID == s_selectedStableRefID;
				if (chosen) Highlight(draw, canvas, kLeft, y - 6, kListW, kStep - 4);
				else if (Hovered(row)) MenuDraw::Filled(draw, row, Hud(0.05f));
				if (Clicked(row)) s_selectedStableRefID = info.name.refID;
				float w = TextFit(draw, canvas, kGlowLarge, kLeft + 16, y, 27, 300, Hud(chosen ? 1.0f : 0.7f), info.name.displayName);
				if (info.active) Text(draw, canvas, kLarge, kLeft + kListW - 12, y + 4, 19, Hud(0.8f), "ACTIVE", Align::Right);
				(void)w;
			}
			if (s_stableRows.empty()) {
				Text(draw, canvas, kLarge, kLeft + 16, 216, 23, Hud(0.55f), "NO MOUNTS IN YOUR STABLE");
				Text(draw, canvas, kLarge, kLeft + 16, 250, 20, Hud(0.4f), "RIDE ONE, OPEN THIS AND ADD IT");
			}
			Scrollbar(draw, canvas, kLeft + kListW + 16, 212, kStep * kVisibleStableRows - 4, s_stableScroll,
				kVisibleStableRows, (UInt32)s_stableRows.size());
			RuleVertical(draw, canvas, kLeft + kListW + 44, 208, 560);

			const HorseOwnership::StableHorseInfo* selected = SelectedStableHorse();
			float x = kLeft + kListW + 70, w = kRight - x - 10;
			if (selected) {
				TextFit(draw, canvas, kGlowLarge, x, 212, 40, w, Hud(1), selected->name.displayName);
				Text(draw, canvas, kLarge, x, 262, 21, Hud(0.6f), selected->name.baseName);
				Text(draw, canvas, kLarge, x, 296, 22, Hud(selected->active ? 1.0f : 0.8f), StableStatus(*selected));
				const auto& experience = selected->experience;
				TextFit(draw, canvas, kGlowLarge, x, 326, 23, w, Hud(1), selected->affinity.text);
				TextFit(draw, canvas, kLarge, x, 468, 23, w, Hud(.85f), selected->companion.personality);
				TextFit(draw, canvas, kLarge, x, 501, 21, w, Hud(.65f), selected->companion.condition);
				char values[3][16];
				sprintf_s(values[0], "%u / 5", experience.speed);
				sprintf_s(values[1], "%u / 5", experience.endurance);
				sprintf_s(values[2], "%u / 5", experience.nerve);
				const char* labels[3] = { "SPEED", "ENDURANCE", "NERVE" };
				float cell = (w - 20) / 3;
				for (int i = 0; i < 3; i++) {
					float cx = x + i * (cell + 10);
					MenuDraw::Filled(draw, canvas.Box(cx, 370, cell, 70), Hud(0.08f));
					MenuDraw::Filled(draw, canvas.Box(cx, 370, cell, 2), Hud(0.45f));
					TextFit(draw, canvas, kLarge, cx + 10, 378, 19, cell - 20, Hud(0.6f), labels[i]);
					Text(draw, canvas, kGlowLarge, cx + 10, 402, 27, Hud(1), values[i]);
				}
			} else Text(draw, canvas, kLarge, x, 216, 23, Hud(0.5f), "PICK A MOUNT");
			DrawStatus(draw, canvas, "", s_pendingStableAction != kHorseStableNone);
			bool ready = s_pendingStableAction == kHorseStableNone && !s_horseNamePending;
			bool canAdd = s_targetHorseValid && !s_targetHorseInfo.stabled && !s_targetHorseInfo.dead
				&& s_targetHorseInfo.riddenByPlayer && !s_targetHorseInfo.hostile;
			Prompt prompts[5] = {
				{"a", "ENTER", "MAKE ACTIVE", ready && selected && selected->available && !selected->active && !selected->dead && (!selected->ridden || selected->riddenByPlayer) && !selected->hostile},
				{"x", "N", "RENAME", ready && selected && selected->available && !selected->dead && !selected->stolen},
				{"back", "DEL", "REMOVE", ready && selected && !selected->ridden},
				{"y", "SPACE", "ADD RIDDEN MOUNT", ready && canAdd},
				{"b", "ESC", "CLOSE"},
			};
			int clicked = Prompts(draw, canvas, 1496, kPromptY, prompts, 5);
			if (clicked == 4) RequestClose(Via::Mouse);
			else if (clicked >= 0) HorseAction((UInt32)clicked);
		}

		void DrawHorseNameModal(ImDrawList* draw, const Canvas& canvas, const ImVec2& display)
		{
			if (!s_horseNameOpen) return;
			SetLive(true);
			Backdrop(draw, display, 0.6f);
			Panel(draw, canvas, 455, 250, 690, 400);
			Text(draw, canvas, kGlowFutura, 490, 268, 44, Hud(1), s_plateEdit ? "NUMBER PLATE" : "NAME YOUR MOUNT");
			Text(draw, canvas, kLarge, 492, 330, 21, Hud(0.6f), s_plateEdit ? "This car's plate" : s_horseBaseName[0] ? s_horseBaseName
																													  : "Mount");
			Rect input = canvas.Box(490, 380, 620, 64);
			MenuDraw::Filled(draw, input, Hud(0.08f));
			MenuDraw::Outline(draw, input, Hud(0.9f), 0, 2 * canvas.scale);
			float w = Text(draw, canvas, kGlowLarge, 510, 396, 30, Hud(s_horseNameInput[0] ? 1.0f : 0.4f),
				s_horseNameInput[0] ? s_horseNameInput : s_plateEdit ? "TYPE A PLATE"
																	 : "TYPE A NAME");
			if (!s_horseNameInput[0]) w = 0;
			if ((GetTickCount() / 500) % 2) MenuDraw::Filled(draw, canvas.Box(512 + w, 398, 3, 30), Hud(1));
			Text(draw, canvas, kLarge, 492, 456, 18, Hud(0.45f), s_plateEdit ? "UP TO 12 CHARACTERS. DELETE CLEARS IT. SAVE IT EMPTY FOR NO PLATE." : "LETTERS, NUMBERS, SPACES, APOSTROPHES, HYPHENS, FULL STOPS");
			//a plate needs no reset button, an empty one is the car with no plate
			Prompt prompts[3] = {
				{nullptr, nullptr, "USE BASE NAME", s_horseHadCustomName || s_horseNameInput[0]},
				{"b", "ESC", "CANCEL"},
				{"a", "ENTER", "SAVE", s_plateEdit || s_horseNameInput[0] != 0},
			};
			UInt32 first = s_plateEdit ? 1 : 0;
			int clicked = Prompts(draw, canvas, 1110, 590, prompts + first, 3 - first);
			switch (clicked < 0 ? clicked : clicked + (int)first) {
				case 0: QueueHorseName(""); break;
				case 1: CancelHorseName(); break;
				case 2: QueueHorseName(s_horseNameInput); break;
			}
		}

		void RaceCardAct(RaceCardPage::Action action)
		{
			bool done = false;
			switch (action) {
			case RaceCardPage::Action::Resume: done = true; break;
			case RaceCardPage::Action::Restart: done = RaceTravel::Restart(); break;
			case RaceCardPage::Action::Retire: Racing::QueueEnd(); done = true; break;
			case RaceCardPage::Action::Home: done = RaceTravel::CanReturn() && RaceTravel::Return(); break;
			default: return;
			}
			if (!done) return;
			s_blockMouseRelease = s_blockEscapeRelease = s_blockPadRelease = true;
			s_quietClose = action != RaceCardPage::Action::Resume;
			Close();
		}

		void DrawRacing(ImDrawList* draw, const Canvas& canvas)
		{
			Racing::LiveStatus live;
			if (Racing::GetLiveStatus(live)) {
				RaceCardAct(RaceCardPage::Draw(draw, canvas, live, RaceTravel::CanReturn()));
				return;
			}
			if (HordeChallenge::Active() || HordeChallenge::Results()) {
				Text(draw, canvas, kLarge, kLeft + 16, kSubTabY, 23, Hud(0.65f), "HORDE CHALLENGE");
				QueueHorde(HordeChallengePage::Draw(draw, canvas, HordeChallenge::Current()));
				return;
			}
			int page = Tabs(draw, canvas, kLarge, kLeft + 16, kSubTabY, 23, 1040, kRacePages, kRacePageTotal, s_racePage);
			if (page >= 0) RacePage((unsigned)page);
			if (s_racePage == kHordePage) {
				QueueHorde(HordeChallengePage::Draw(draw, canvas, HordeChallenge::Current()));
				return;
			}
			Rule(draw, canvas, kLeft, kRuleY, kRight - kLeft);
			if (!s_raceReady) {
				Text(draw, canvas, kLarge, kLeft + 16, 222, 24, Hud(0.6f), "RACE SETTINGS UNAVAILABLE");
				return;
			}
			Config config;
			for (unsigned row = 0; row < kRacePageCount[s_racePage]; ++row) {
				unsigned index = kRacePageStart[s_racePage] + row;
				const auto& def = RaceSettings::kDefinitions[index];
				RowView view;
				view.def = RaceSetting(index);
				float value = (float)s_racePreview.value[index];
				view.value = &value;
				view.authored = (float)s_raceSaved.value[index];
				DrawSettingRow(draw, canvas, kLeft, 222 + row * kSettingRowStep, 920, row, view, config);
				float before = (float)s_racePreview.value[index];
				if (!s_raceApplyPending && value != before) {
					float snapped = std::round(value / def.step) * def.step;
					//an arrow moves less than one step, push it to the next step that way
					if (snapped == before) snapped = before + (value > before ? 1.0f : -1.0f) * def.step;
					s_racePreview.value[index] = (unsigned)Clamp(snapped, (float)def.minimum, (float)def.maximum);
				}
			}
			if (!s_mouseDown[0]) s_dragSetting = -1;
			float notesX = kLeft + 960;
			RuleVertical(draw, canvas, notesX - 20, 208, 560);
			unsigned index = kRacePageStart[s_racePage] + s_activeSetting;
			const auto& def = RaceSettings::kDefinitions[index];
			TextFit(draw, canvas, kGlowLarge, notesX, 216, 27, kRight - notesX - 10, Hud(1), def.label);
			Rule(draw, canvas, notesX - 8, 260, kRight - notesX, 0.35f);
			TextWrapped(draw, canvas, kLarge, notesX, 276, 21, 28, kRight - notesX - 10, Hud(0.8f), def.description);
			char summary[96];
			sprintf_s(summary, "%u RACERS, %u LAPS", s_racePreview.value[RaceSettings::Opponents] + 1,
				s_racePreview.value[RaceSettings::Laps]);
			Text(draw, canvas, kLarge, notesX, 640, 19, Hud(0.55f), "NEXT RACE");
			Text(draw, canvas, kGlowLarge, notesX, 664, 27, Hud(1), summary);
			Text(draw, canvas, kLarge, notesX, 700, 21, Hud(0.8f), RaceSettings::kPlayerCarChoices[s_racePreview.value[RaceSettings::PlayerCar]]);
			bool modified = false;
			for (unsigned i = 0; i < RaceSettings::Count; ++i) modified |= s_racePreview.value[i] != s_raceSaved.value[i];
			bool canReturn = RaceTravel::CanReturn();
			DrawStatus(draw, canvas, modified ? "UNSAVED RACE SETTINGS" : canReturn ? "RETURN HOME TAKES YOU BACK WHERE YOU STARTED" : "SET UP A RACE FROM ANYWHERE", modified);
			bool canArena = !RaceTravel::Busy() && !Thunderdome::InArena() && Thunderdome::Available();
			Prompt prompts[6] = {
				{ "a", "S", "SET UP A RACE", !s_raceApplyPending },
				{ "back", "T", "THUNDERDOME", canArena },
				{ "x", "R", "RESTORE", modified && !s_raceApplyPending },
				{ "y", "ENTER", "APPLY", modified && !s_raceApplyPending },
				{ "lb", "H", "RETURN HOME", canReturn },
				{ "b", "ESC", "CLOSE" },
			};
			switch (Prompts(draw, canvas, 1496, kPromptY, prompts, 6)) {
			case 0: s_raceSetupRequested = true; break;
			case 1: s_arenaPending = true; break;
			case 2: s_racePreview = s_raceSaved; s_status[0] = 0; break;
			case 3: s_pendingRace = s_racePreview; s_raceApplyPending = true; strncpy_s(s_status, "SAVING RACE SETTINGS...", _TRUNCATE); break;
			case 4: if (RaceTravel::Return()) { s_blockMouseRelease = true; s_quietClose = true; Close(); } break;
			case 5: RequestClose(Via::Mouse); break;
			}
		}

		void DrawRaceSetup(ImDrawList* draw, const Canvas& canvas, const ImVec2& display)
		{
			Panel(draw, canvas, kPanelX, kPanelY, kPanelW, kPanelH);
			Text(draw, canvas, kGlowFutura, 106, 70, 54, Hud(1), "START A RACE");
			Text(draw, canvas, kLarge, kLeft + 16, kSubTabY, 21, Hud(0.55f), "THESE CHOICES APPLY TO THIS RACE ONLY. START TAKES YOU TO THE GRID. ON FOOT YOU BORROW A RIDE.");
			Rule(draw, canvas, kLeft, kRuleY, kRight - kLeft);
			constexpr const char* labels[kRaceSetupRows] = {"Course", "Your ride", "Opponent rides", "Laps", "Opponents", "Track debris", "Roadside raiders", "Weather", "Time of day"};
			Racing::CourseInfo course={};
			Racing::CourseAt(s_raceCourse,course);
			constexpr const char* modes[] = { "Random pool", "Same as yours", "Custom roster" };
			constexpr const char* density[] = { "Off", "Light", "Normal", "Heavy" };
			auto chooser = [&](float x, float y, float w, float h, unsigned row, const char* label, const char* value, bool enabled) {
				bool focused = s_raceSetupRow == row;
				Rect hit = canvas.Box(x, y - 6, w, h);
				if (focused) Highlight(draw, canvas, x, y - 6, w, h);
				else if (Hovered(hit)) MenuDraw::Filled(draw, hit, Hud(0.05f));
				Text(draw, canvas, kLarge, x + 14, y, 20, Hud(focused ? 0.9f : 0.5f), label);
				int step = enabled ? SliderArrows(draw, canvas, x + 58, y + 28, w - 116, focused) : 0;
				TextFit(draw, canvas, kGlowLarge, x + w * 0.5f, y + 24, 26, w - 140, Hud(enabled ? 1.0f : 0.4f), value, Align::Centre);
				if (Clicked(hit)) s_raceSetupRow = row;
				if (step) {
					s_raceSetupRow = row;
					EditRaceSetup(row, step);
				}
			};
			for (unsigned row = 0; row < kRaceSetupRows; ++row) {
				char number[24];
				const char* value = "";
				if (row == 0) value = course.name ? course.name : "";
				else if (row == 1) value = RaceVehicleName(s_raceSetup.playerBase);
				else if (row == 2) value = modes[s_raceMode];
				else if (row == 3 || row == 4) {
					sprintf_s(number, "%u", row == 3 ? s_raceSetup.laps : s_raceSetup.opponents);
					value = number;
				} else if (row == 5 || row == 6) value = density[row == 5 ? s_raceSetup.obstacles : s_raceSetup.raiders];
				else if (row == 7) value = RaceConditions::WeatherName(RaceConditions::WeatherIndex(s_raceSetup.weather));
				else value = RaceConditions::HourName(s_raceSetup.hour);
				chooser(kLeft, 218 + row * 62.0f, 640, 58, row, labels[row], value, !s_raceStartPending);
			}
			Text(draw, canvas, kLarge, kLeft + 626, 218, 18, Hud(0.55f), RaceLapRecords::Label(course.route, s_raceKind), Align::Right);
			constexpr const char* racers[] = { "Easy Pete", "Sunny Smiles", "Chet", "Trudy", "Doc Mitchell", "Boone", "Cass" };
			RuleVertical(draw, canvas, kLeft + 680, 208, 560);
			Text(draw, canvas, kGlowLarge, kLeft + 710, 212, 27, Hud(1), "THE FIELD");
			for (unsigned i = 0; i < s_raceSetup.opponents; ++i) {
				const char* value = s_raceMode == 0 ? "Random pool"
					: RaceVehicleName(s_raceMode == 1 ? s_raceSetup.playerBase : s_raceRoster[i]);
				chooser(kLeft + 710, 256 + i * 74.0f, 660, 64, i + kRaceSetupRows, racers[i], value, s_raceMode == 2 && !s_raceStartPending);
			}
			DrawStatus(draw, canvas, "", s_raceStartPending);
			Prompt prompts[2] = {
				{ "a", "ENTER", "START", s_raceSetup.playerBase && !s_raceStartPending },
				{ "b", "ESC", "CANCEL" },
			};
			switch (Prompts(draw, canvas, 1496, kPromptY, prompts, 2)) {
			case 0: QueueRaceStart(); break;
			case 1: RequestClose(Via::Mouse); break;
			}
		}

		void DrawRaceResults(ImDrawList* draw, const ImVec2& display)
		{
			Canvas c;
			c.scale = (std::min)(display.x / 1600.0f, display.y / 1000.0f);
			c.x = (display.x - 1240 * c.scale) * .5f;
			c.y = (display.y - 740 * c.scale) * .5f + RacePodiumDraw::BoardDrop() * c.scale;
			NativeUI::BeginFrame(s_raceResultsFade, NativeUI::Pointer(), s_usingPad);
			SetLive(false);
			RacePodiumDraw::Draw(draw, c);
			Panel(draw, c, 0, 0, 1240, 740);
			Text(draw, c, kGlowFutura, 32, 18, 48, Hud(1), s_raceResults.final ? "FINAL STANDINGS" : "LIVE STANDINGS");
			TextFit(draw, c, kGlowLarge, 1208, 22, 30, 520, Hud(1), s_raceResults.course, Align::Right);
			char format[48];
			sprintf_s(format, "%u RACERS, %u LAPS", s_raceResults.count, s_raceResults.laps);
			Text(draw, c, kLarge, 1208, 60, 20, Hud(0.55f), format, Align::Right);
			TextFit(draw, c, kLarge, 34, 84, 22, 1170, Hud(0.85f), s_raceResults.summary);
			Rule(draw, c, 28, 124, 1184);
			Text(draw, c, kLarge, 36, 136, 19, Hud(0.5f), "POS");
			Text(draw, c, kLarge, 114, 136, 19, Hud(0.5f), "RACER");
			Text(draw, c, kLarge, 560, 136, 19, Hud(0.5f), "STATUS");
			Text(draw, c, kLarge, 1000, 136, 19, Hud(0.5f), "TIME", Align::Right);
			Text(draw, c, kLarge, 1204, 136, 19, Hud(0.5f), "GAP", Align::Right);
			for (unsigned i = 0; i < s_raceResults.count && i < RaceCore::kRacers; ++i) {
				const auto& row = s_raceResults.rows[i];
				float y = 170 + i * 54.0f;
				if (row.player) Highlight(draw, c, 24, y - 4, 1192, 50);
				char place[12];
				if (row.dnf) strcpy_s(place, "--");
				else sprintf_s(place, "%u", i + 1);
				Text(draw, c, kGlowLarge, 36, y + 4, 28, Hud(1), place);
				TextFit(draw, c, kGlowLarge, 114, y - 2, 26, 430, Hud(row.player ? 1.0f : 0.85f), row.name);
				TextFit(draw, c, kLarge, 114, y + 24, 17, 430, Hud(0.5f), row.car);
				TextFit(draw, c, kLarge, 560, y + 8, 21, 300, Hud(row.estimated ? 1.0f : 0.6f), row.state);
				if (row.player) TextFit(draw, c, kLarge, 560, y + 30, 15, 300, Hud(0.5f), s_raceResults.bestLap);
				Text(draw, c, kGlowLarge, 1000, y + 4, 27, Hud(1), row.time, Align::Right);
				Text(draw, c, kLarge, 1204, y + 8, 21, Hud(row.estimated ? 1.0f : 0.6f), row.gap, Align::Right);
			}
			Rule(draw, c, 28, 620, 1184);
			TextWrapped(draw, c, kLarge, 34, 634, 19, 24, 1170, Hud(0.55f), s_raceResults.estimated
				? "Estimated from checkpoint progress and recorded pace. Actual finishes and DNFs are kept."
				: s_raceResults.final ? "All times are recorded race results."
				: "The race carries on while this board is open. Times with no finish are estimates.");
			TextFit(draw, c, kGlowLarge, 34, 686, 26, 1170, Hud(1), s_raceResults.prompt);
		}
		Rect s_choiceButtons[2] = {};

		void DrawChoice(ImDrawList* draw, const ImVec2& display)
		{
			float height = s_notice ? s_notice.height : 340.0f;
			Canvas c;
			c.scale = (std::min)(display.x / 1600.0f, display.y / 1000.0f);
			c.x = (display.x - 760 * c.scale) * 0.5f;
			c.y = (display.y - height * c.scale) * 0.5f;
			NativeUI::BeginFrame(Clamp(s_openAmount, 0, 1), { s_mouseX, s_mouseY, s_mouseDown[0], false }, s_usingPad);
			Panel(draw, c, 0, 0, 760, height);
			TextFit(draw, c, kGlowFutura, 32, 18, 44, 696, Hud(1), s_notice ? s_notice.title : s_choiceVehicle ? "DRIVABLES: SHOW TIPS?"
																											   : "TIPS AS YOU GO?");
			TextWrapped(draw, c, kLarge, 34, 84, 22, 29, 690, Hud(0.85f),
				s_notice ? s_notice.body : s_choiceVehicle ? "Found vehicles may need restoration, repairs or fuel. Inspect shows what this one needs and which supplies to bring. Show tips for a guided first inspection and help as you ride?"
														   : "Learn controls as you ride, including changing camera. Pad: tap Back for camera, hold 0.7s to recover. Recovery is also in F10 Garage. The settings menu has its own pad buttons under Keys. Review tips under Controls.");
			const char* labels[2] = {"SHOW ME TIPS", "NO TIPS"};
			for (unsigned i = 0; i < (s_notice ? 1u : 2u); i++) {
				float width = s_notice ? 692.0f : 332.0f;
				Rect button = c.Box(34 + i * 360.0f, height - 126, width, 58);
				s_choiceButtons[i] = button;
				if (!s_usingPad && button.Contains(s_mouseX, s_mouseY) && (s_mouseDown[0] || s_mouseX != s_choiceMouseX || s_mouseY != s_choiceMouseY))
					s_choiceSelected = i;
				NativeUI::Button(draw, c, 34 + i * 360.0f, height - 126, width, 58, s_notice ? "CONTINUE" : labels[i], true, s_choiceSelected == i);
			}
			s_choiceMouseX = s_mouseX;
			s_choiceMouseY = s_mouseY;
			TextFit(draw, c, kLarge, 34, height - 46, 18, 690, Hud(0.5f),
				s_notice ? s_notice.footer : s_choiceVehicle ? "Choose with mouse, stick or arrows. Confirm to continue. Esc cancels; inspect or board to ask again."
															 : "Mouse, stick or arrows to choose. Click, A, Enter or Activate to confirm. Esc asks again next ride.");
			Cursor(draw, s_mouseX, s_mouseY, c.scale);
		}

		const char* KitName()
		{
			for (const VehicleRow& row : s_vehicleRows)
				if (!row.global && row.formID == KitPage::Base()) return row.name;
			return nullptr;
		}

		void DrawKitPage(ImDrawList* draw, const Canvas& canvas)
		{
			KitPage::View view;
			view.mouseX = s_mouseX;
			view.mouseY = s_mouseY;
			view.mouseDown = s_mouseDown[0];
			view.mousePressed = s_mousePressed[0];
			view.wheel = s_mouseWheel;
			view.stickX = s_pad.sThumbRX / 32767.0f;
			view.stickY = s_pad.sThumbRY / 32767.0f;
			view.dt = ImGui::GetIO().DeltaTime;
			KitPage::Action action = KitPage::Draw(draw, canvas, view, s_status);
			if (action == KitPage::Action::Close) KitPage::Close();
			else if (action == KitPage::Action::Plate) OpenPlate();
		}

		void DrawShowroomPage(ImDrawList* draw, const Canvas& canvas, const ImVec2& display, float fade)
		{
			if (!ShowroomPage::IsOpen()) return;
			if (s_selectedVehicle >= s_vehicleRows.size() || s_vehicleRows[s_selectedVehicle].global) {
				ShowroomPage::Close();
				return;
			}
			const VehicleRow& row = s_vehicleRows[s_selectedVehicle];
			ShowroomPage::Input input;
			input.mouseX = s_mouseX;
			input.mouseY = s_mouseY;
			input.mouseDown = s_mouseDown[0];
			input.mousePressed = s_mousePressed[0];
			input.wheel = s_mouseWheel;
			input.stickX = s_pad.sThumbRX / 32767.0f;
			input.stickY = s_pad.sThumbRY / 32767.0f;
			input.dt = ImGui::GetIO().DeltaTime;
			ShowroomPage::Vehicle vehicle;
			vehicle.formID = row.formID;
			vehicle.name = row.name;
			vehicle.config = &row.authored;
			vehicle.canSpawn = !s_spawnPending && !s_applyPending && s_keyCaptureSetting < 0 && !SpawnRefusal(row.formID);
			SetLive(true);
			ShowroomPage::Action action = ShowroomPage::Draw(draw, canvas, display, fade, vehicle, input);
			if (action == ShowroomPage::Action::None) return;
			s_blockMouseRelease = true;
			if (action == ShowroomPage::Action::Spawn) QueueSpawn(s_selectedVehicle);
		}

		UInt32 HashBytes(UInt32 hash, const void* data, size_t size)
		{
			const UInt8* bytes = (const UInt8*)data;
			for (size_t i = 0; i < size; i++) hash = (hash ^ bytes[i]) * 16777619u;
			return hash;
		}

		FocusState CurrentFocus()
		{
			FocusState focus = {};
			focus.section = s_section;
			focus.family = s_family;
			focus.vehicle = s_selectedVehicle;
			focus.category = s_selectedCategory;
			focus.setting = s_activeSetting;
			focus.padView = s_padView;
			focus.padRide = s_padRide;
			focus.padRow = s_padRow;
			focus.stable = s_selectedStableRefID;
			focus.racePage = s_racePage;
			focus.raceRow = s_raceSetupRow;
			focus.choice = s_closePrompt.open ? 3 + (UInt32)s_closePrompt.focus
				: s_resetPrompt.open          ? 6 + (UInt32)s_resetPrompt.focus
				: s_insanePromptOpen          ? 9 + s_insanePromptFocus
				: GarageManage::IsOpen()      ? 11 + GarageManage::Focus()
											  : s_choiceSelected;
			focus.tuning = s_tuningOpen;
			focus.showroom = ShowroomPage::IsOpen();
			focus.nameModal = s_horseNameOpen;
			focus.closePrompt = s_closePrompt.open || s_resetPrompt.open || s_insanePromptOpen || GarageManage::IsOpen();
			focus.capture = s_keyCaptureSetting >= 0 || s_padCapture >= 0;
			focus.pending = s_applyPending || s_spawnPending || s_raceApplyPending || s_horseNamePending
				|| s_pendingStableAction != kHorseStableNone || s_raceSetupRequested || s_raceStartPending;
			UInt32 hash = 2166136261u;
			hash = HashBytes(hash, s_preview, sizeof(s_preview));
			hash = HashBytes(hash, s_globalPreview, sizeof(s_globalPreview));
			hash = HashBytes(hash, &s_racePreview, sizeof(s_racePreview));
			hash = HashBytes(hash, &s_raceSetup, sizeof(s_raceSetup));
			hash = HashBytes(hash, &s_raceMode, sizeof(s_raceMode));
			hash = HashBytes(hash, s_raceRoster, sizeof(s_raceRoster));
			focus.values = hash;
			return focus;
		}

		//one sound a frame, the strongest change wins: a confirm, a step back, a tab or value, a row
		void UpdateMenuSounds()
		{
			constexpr DWORD kValueSoundGapMs = 70;
			FocusState now = CurrentFocus();
			if (!s_focusValid) { s_focus = now; s_focusValid = true; return; }
			const FocusState& was = s_focus;
			bool confirm = (now.pending && !was.pending) || (now.capture && !was.capture) || (now.nameModal && !was.nameModal) || (now.closePrompt && !was.closePrompt)
				|| (now.showroom && !was.showroom) || (now.tuning && !was.tuning);
			bool back = (!now.showroom && was.showroom) || (!now.tuning && was.tuning && now.section == was.section)
				|| (!now.nameModal && was.nameModal && !now.pending) || (!now.closePrompt && was.closePrompt && !now.pending);
			bool tab = now.section != was.section || now.family != was.family || now.category != was.category
				|| now.padView != was.padView || now.padRide != was.padRide || now.racePage != was.racePage;
			bool row = now.vehicle != was.vehicle || now.setting != was.setting || now.padRow != was.padRow
				|| now.stable != was.stable || now.raceRow != was.raceRow || now.choice != was.choice;
			bool value = now.values != was.values && GetTickCount() - s_valueSoundAt >= kValueSoundGapMs;
			if (confirm) NativeUI::Play(NativeUI::Sound::Ok);
			else if (back) NativeUI::Play(NativeUI::Sound::Cancel);
			else if (tab) NativeUI::Play(NativeUI::Sound::PrevNext);
			else if (row) NativeUI::Play(NativeUI::Sound::Focus);
			else if (value) { NativeUI::Play(NativeUI::Sound::PrevNext); s_valueSoundAt = GetTickCount(); }
			//a value that moved inside the gap stays pending and clicks once the gap has passed
			else if (now.values != was.values) now.values = was.values;
			s_focus = now;
		}

		void DrawInterface(ImDrawList* draw, const ImVec2& display)
		{
			float widthScale = display.x / 1600.0f;
			float heightScale = display.y / 900.0f;
			float scale = (widthScale < heightScale ? widthScale : heightScale) * 0.98f;
			//power-on: a glow line across the middle, then the panel opens out from it
			constexpr float kLineSeconds = 0.09f, kRevealSeconds = 0.2f;
			float line = Clamp(s_openClock / kLineSeconds, 0, 1);
			float reveal = Clamp((s_openClock - kLineSeconds) / kRevealSeconds, 0, 1);
			float fade = Clamp(s_openAmount, 0, 1);
			if (reveal < 1 && fade > 0.35f + 0.65f * reveal) fade = 0.35f + 0.65f * reveal;
			bool modal = s_horseNameOpen || ShowroomPage::IsOpen() || s_closePrompt.open || s_resetPrompt.open || s_insanePromptOpen
				|| GarageManage::IsOpen();
			NativeUI::BeginFrame(fade, { s_mouseX, s_mouseY, s_mouseDown[0], s_mousePressed[0] }, s_usingPad);
			Canvas canvas;
			canvas.scale = scale;
			canvas.x = (display.x - kCanvasWidth * scale) * 0.5f;
			canvas.y = (display.y - kCanvasHeight * scale) * 0.5f;
			float middle = kPanelY + kPanelH * 0.5f;
			if (reveal <= 0) {
				Backdrop(draw, display, 0.55f * line);
				float half = kPanelW * 0.5f * line;
				Rule(draw, canvas, kPanelX + kPanelW * 0.5f - half, middle, half * 2, 1.0f);
				return;
			}
			Backdrop(draw, display, 0.55f);
			bool revealing = reveal < 1;
			if (revealing) {
				float eased = 1 - (1 - reveal) * (1 - reveal);
				float half = (kPanelH * 0.5f + 20) * eased;
				draw->PushClipRect(canvas.Point(kPanelX - 20, middle - half), canvas.Point(kPanelX + kPanelW + 20, middle + half), true);
			}
			if (s_raceSetupOpen) {
				DrawRaceSetup(draw, canvas, display);
				DrawClosePrompt(draw, canvas, display);
				if (revealing) draw->PopClipRect();
				Cursor(draw, s_mouseX, s_mouseY, scale);
				return;
			}
			if (s_horseRenameStandalone) {
				if (s_horseNameOpen) DrawHorseNameModal(draw, canvas, display);
				if (revealing) draw->PopClipRect();
				Cursor(draw, s_mouseX, s_mouseY, scale);
				return;
			}
			Panel(draw, canvas, kPanelX, kPanelY, kPanelW, kPanelH);
			SetLive(!modal && !Busy());
			if (s_vehicleRows.empty()) {
				DrawHeader(draw, canvas, "GARAGE", nullptr);
				Text(draw, canvas, kLarge, kLeft + 16, 222, 24, Hud(0.6f), "THE RIDE LIST ISN'T AVAILABLE YET");
			} else if (s_section == kSectionGarage && KitPage::IsOpen()) {
				DrawHeader(draw, canvas, "CUSTOMISE", KitName());
				SetLive(!modal);
				DrawKitPage(draw, canvas);
			} else if (s_section == kSectionGarage && s_tuningOpen) {
				DrawHeader(draw, canvas, "TUNING", s_vehicleRows[s_selectedVehicle].name);
				SetLive(!modal);
				DrawSettingsPage(draw, canvas);
			} else if (s_section == kSectionGarage) {
				DrawHeader(draw, canvas, "GARAGE", nullptr);
				SetLive(!modal);
				DrawGarage(draw, canvas);
			} else if (s_section == kSectionSettings) {
				DrawHeader(draw, canvas, "SETTINGS", GlobalSelected() && s_selectedCategory < kGlobalCategoryCount ? kGlobalCategories[s_selectedCategory] : nullptr);
				SetLive(!modal);
				DrawSettingsPage(draw, canvas);
			} else if (s_section == kSectionControls) {
				DrawHeader(draw, canvas, "CONTROLS", nullptr);
				SetLive(!modal);
				DrawControls(draw, canvas);
			} else if (s_section == kSectionHorses) {
				DrawHeader(draw, canvas, "MOUNTS", nullptr);
				SetLive(!modal);
				DrawHorses(draw, canvas);
			} else if (s_section == kSectionWorld) {
				DrawHeader(draw, canvas, "WORLD", nullptr);
				SetLive(!modal);
				WorldPage::Draw(draw, canvas, WorldHost());
			} else {
				DrawHeader(draw, canvas, "RACING", nullptr);
				SetLive(!modal);
				DrawRacing(draw, canvas);
			}
			DrawHorseNameModal(draw, canvas, display);
			DrawShowroomPage(draw, canvas, display, fade);
			DrawInsanePrompt(draw, canvas, display);
			DrawGarageManage(draw, canvas, display);
			DrawResetPrompt(draw, canvas, display);
			DrawClosePrompt(draw, canvas, display);
			if (revealing) {
				MenuDraw::Filled(draw, canvas.Box(kPanelX, kPanelY, kPanelW, kPanelH), Hud(0.22f * (1 - reveal)));
				draw->PopClipRect();
			}
			Cursor(draw, s_mouseX, s_mouseY, scale);
		}

		void GarageStep(int vertical)
		{
			if (!vertical || s_familyRows.empty()) return;
			SInt32 position = FamilyPosition(s_selectedVehicle);
			UInt32 count = (UInt32)s_familyRows.size();
			UInt32 next = position < 0 ? 0 : ((UInt32)position + count + vertical) % count;
			SelectVehicle(s_familyRows[next]);
			KeepGarageVisible();
		}

		void UpdateGarageInput(int family, int vertical)
		{
			if (family) GarageFamily(family);
			GarageStep(vertical);
			if (KeyPressed(kKeyR) || PadButtonPressed(kXboxMask_BACK)) QueueRecovery();
			else if (KeyPressed(kKeyEnter) || PadButtonPressed(kXboxMask_BUTTON_A)) QueueSpawn(s_selectedVehicle);
			else if (KeyPressed(kKeyT) || PadButtonPressed(kXboxMask_BUTTON_X)) OpenTuning();
			else if ((KeyPressed(kKeyV) || PadButtonPressed(kXboxMask_BUTTON_Y)) && !Busy()
				&& s_selectedVehicle < s_vehicleRows.size() && !s_vehicleRows[s_selectedVehicle].authored.livingMount)
				ShowroomPage::Open();
			else if (KeyPressed(kKeyC) || PadButtonPressed(kXboxMask_LS_BUTTON)) OpenKit();
			else if (KeyPressed(kKeyG) || PadButtonPressed(kXboxMask_RS_BUTTON)) OpenGarageManage();
			else if (KeyPressed(kKeySlash)) s_searchFocused = true;
		}

		void UpdateKitInput(int vertical)
		{
			KitPage::Keys keys;
			keys.vertical = vertical;
			keys.accept = KeyPressed(kKeyEnter) || PadButtonPressed(kXboxMask_BUTTON_A);
			keys.alter = KeyPressed(kKeyT) || PadButtonPressed(kXboxMask_BUTTON_X);
			keys.standard = KeyPressed(kKeyR) || PadButtonPressed(kXboxMask_BUTTON_Y);
			keys.review = KeyPressed(kKeySpace) || PadButtonPressed(kXboxMask_LS_BUTTON);
			if (KitPage::Step(keys) == KitPage::Action::Plate) OpenPlate();
		}

		constexpr MenuNav::Action kFocusActions[] = {
			MenuNav::Action::PrevZone, MenuNav::Action::NextZone, MenuNav::Action::Up, MenuNav::Action::Down,
			MenuNav::Action::Left, MenuNav::Action::Right, MenuNav::Action::Accept
		};

		void UpdateSettingsInput()
		{
			for (MenuNav::Action action : kFocusActions) {
				if (!Nav(action)) continue;
				uint32_t rows[kGlobalCategoryCount] = {};
				MenuNav::Shape shape = SettingsShape(rows);
				MenuNav::Focus focus;
				focus.zone = s_zone;
				focus.category = s_selectedCategory;
				focus.row = s_activeSetting;
				focus.prompt = s_promptFocus;
				MenuNav::Result result = MenuNav::Navigate(focus, shape, action);
				if (focus.category != s_selectedCategory) {
					SelectCategory(focus.category);
					s_dragSetting = -1;
				}
				s_activeSetting = focus.row;
				s_zone = focus.zone;
				s_promptFocus = focus.prompt;
				Via via = s_nav.FromPad(action) ? Via::Pad : Via::Keyboard;
				if (result.effect == MenuNav::Effect::Adjust) {
					Config config = PreviewConfig();
					RowView row;
					if (SettingRow(s_activeSetting, config, row)) AdjustRow(row, result.direction);
				}
				else if (result.effect == MenuNav::Effect::Activate) { ActivateRow(via == Via::Pad); return; }
				else if (result.effect == MenuNav::Effect::Prompt) { SettingsPrompt(s_promptFocus, via); return; }
			}
			if (KeyPressed(kKeyEnter) || PadButtonPressed(kXboxMask_BUTTON_Y)) ApplyCurrent();
			else if (KeyPressed(kKeyR) || PadButtonPressed(kXboxMask_BUTTON_X)) RestoreCurrent();
			else if (GlobalSelected() && s_keyCaptureSetting < 0 && (KeyPressed(kKeyDelete) || PadButtonPressed(kXboxMask_BACK)))
				OpenResetPrompt();
		}

		//rows in each ride's list: pad rows on KEYS, scroll stops on TIPS and RECORDS
		UInt32 ControlsRowsIn(UInt32 ride)
		{
			RideControls::Ride which = (RideControls::Ride)ride;
			UInt32 lines = 0;
			if (s_padView == 2) lines = RecordsView::LineCount(which);
			else if (s_padView == 1) {
				unsigned tips[kPadRowCapacity];
				lines = Hints::TipsFor(which, tips, kPadRowCapacity);
			}
			else {
				RideControls::PadRow rows[kPadRowCapacity];
				return ControlsKeysPage::Rows(which, rows, kPadRowCapacity);
			}
			return lines > kVisiblePadRows ? lines - kVisiblePadRows + 1 : 1;
		}

		void UpdateControlsInput()
		{
			if (s_padCapture >= 0) { UpdatePadCapture(); return; }
			for (MenuNav::Action action : kFocusActions) {
				if (!Nav(action)) continue;
				uint32_t rows[RideControls::kRideCount] = {};
				bool guides = s_padView == kGuideView;
				MenuNav::Shape shape;
				shape.tabs = _countof(kPadViews);
				shape.list = true;
				shape.categories = guides ? (UInt32)FeatureGuides::Count : RideControls::kRideCount;
				for (UInt32 i = 0; i < shape.categories; ++i) rows[i] = guides ? 1 : ControlsRowsIn(i);
				shape.rows = rows;
				shape.prompts = ControlsPromptCount();
				MenuNav::Focus focus;
				focus.zone = s_zone;
				focus.tab = s_padView;
				focus.category = guides ? s_guideIndex : s_padRide;
				focus.row = s_padView == 0 ? s_padRow : s_padScroll;
				focus.prompt = s_promptFocus;
				MenuNav::Result result = MenuNav::Navigate(focus, shape, action);
				s_zone = focus.zone;
				s_promptFocus = focus.prompt;
				if (focus.tab != s_padView) {
					s_padView = focus.tab;
					s_padRow = s_padScroll = 0;
					s_status[0] = 0;
					continue;
				}
				if (guides) s_guideIndex = focus.category;
				else s_padRide = focus.category;
				if (s_padView == 0) {
					s_padRow = focus.row;
					s_padScroll = MenuNav::KeepVisible(s_padScroll, s_padRow, kVisiblePadRows, rows[s_padRide]);
				}
				else s_padScroll = focus.row;
				Via via = s_nav.FromPad(action) ? Via::Pad : Via::Keyboard;
				if (result.effect == MenuNav::Effect::Activate && s_padView == 0) { ControlsPrompt(0, via); return; }
				if (result.effect == MenuNav::Effect::Prompt) { ControlsPrompt(s_promptFocus, via); return; }
			}
			if (s_padView == 1) {
				if (KeyPressed(kKeyT) || PadButtonPressed(kXboxMask_BUTTON_X)) ControlsPrompt(0, Via::Keyboard);
				else if (KeyPressed(kKeyR) || PadButtonPressed(kXboxMask_BUTTON_Y)) ControlsPrompt(1, Via::Keyboard);
			}
			else if (s_padView == 0) {
				if (KeyPressed(kKeyDelete)) ControlsPrompt(1, Via::Keyboard);
				else if (PadButtonPressed(kXboxMask_BUTTON_X)) ControlsPrompt(1, Via::Pad);
				else if (KeyPressed(kKeyR) || PadButtonPressed(kXboxMask_BUTTON_Y)) ControlsPrompt(2, Via::Keyboard);
			}
		}

		void UpdateHorsesInput(int vertical)
		{
			if (vertical && !s_stableRows.empty()) {
				SInt32 selected = StableRowIndex(s_selectedStableRefID);
				if (selected < 0) selected = 0;
				else selected = (selected + (SInt32)s_stableRows.size() + vertical) % (SInt32)s_stableRows.size();
				s_selectedStableRefID = s_stableRows[(UInt32)selected].name.refID;
				if ((UInt32)selected < s_stableScroll) s_stableScroll = (UInt32)selected;
				else if ((UInt32)selected >= s_stableScroll + kVisibleStableRows)
					s_stableScroll = (UInt32)selected - kVisibleStableRows + 1;
			}
			if (KeyPressed(kKeyEnter) || PadButtonPressed(kXboxMask_BUTTON_A)) HorseAction(0);
			else if (KeyPressed(kKeyN) || PadButtonPressed(kXboxMask_BUTTON_X)) HorseAction(1);
			else if (KeyPressed(kKeyDelete) || PadButtonPressed(kXboxMask_BACK)) HorseAction(2);
			else if (KeyPressed(kKeySpace) || PadButtonPressed(kXboxMask_BUTTON_Y)) HorseAction(3);
		}

		void UpdateRacingInput(int page, int vertical, int horizontal)
		{
			if (Racing::Active()) {
				if (KeyPressed(kKeyR) || PadButtonPressed(kXboxMask_BUTTON_X)) RaceCardAct(RaceCardPage::Action::Restart);
				else if (KeyPressed(kKeyT) || PadButtonPressed(kXboxMask_BUTTON_Y)) RaceCardAct(RaceCardPage::Action::Retire);
				else if (KeyPressed(kKeyH) || PadButtonPressed(kXboxMask_LB)) RaceCardAct(RaceCardPage::Action::Home);
				return;
			}
			if (page && !HordeChallenge::Active() && !HordeChallenge::Results()) RacePage(s_racePage + kRacePageTotal + page);
			if (HordeChallenge::Active() || HordeChallenge::Results() || s_racePage == kHordePage) {
				if (KeyPressed(kKeyS) || PadButtonPressed(kXboxMask_BUTTON_A)) QueueHorde(HordeChallenge::Action::Start);
				else if (KeyPressed(kKeyT) || PadButtonPressed(kXboxMask_BUTTON_Y)) HordeChallenge::Queue(HordeChallenge::Action::Retire);
				else if (KeyPressed(kKeyH) || PadButtonPressed(kXboxMask_LB)) HordeChallenge::Queue(HordeChallenge::Action::Home);
				return;
			}
			unsigned count = kRacePageCount[s_racePage];
			if (vertical) s_activeSetting = (s_activeSetting + count + vertical) % count;
			if (horizontal) EditRaceSetting(horizontal);
			bool modified = false;
			for (unsigned i = 0; i < RaceSettings::Count; ++i) modified |= s_racePreview.value[i] != s_raceSaved.value[i];
			if ((KeyPressed(kKeyS) || PadButtonPressed(kXboxMask_BUTTON_A)) && !s_raceApplyPending) s_raceSetupRequested = true;
			else if (KeyPressed(kKeyT) || PadButtonPressed(kXboxMask_BACK)) s_arenaPending = true;
			else if ((KeyPressed(kKeyH) || PadButtonPressed(kXboxMask_LB)) && RaceTravel::CanReturn()) {
				if (RaceTravel::Return()) { s_blockEscapeRelease = s_blockPadRelease = true; s_quietClose = true; Close(); }
			}
			else if ((KeyPressed(kKeyR) || PadButtonPressed(kXboxMask_BUTTON_X)) && modified && !s_raceApplyPending) {
				s_racePreview = s_raceSaved;
				s_status[0] = 0;
			}
			else if ((KeyPressed(kKeyEnter) || PadButtonPressed(kXboxMask_BUTTON_Y)) && modified && !s_raceApplyPending) {
				s_pendingRace = s_racePreview;
				s_raceApplyPending = true;
				strncpy_s(s_status, "SAVING RACE SETTINGS...", _TRUNCATE);
			}
		}

		void UpdateKeyCapture()
		{
			if (!GlobalSelected() || (UInt32)s_keyCaptureSetting >= kGlobalSettingCounts[s_selectedCategory]) {
				s_keyCaptureSetting = -1;
				return;
			}
			if (Nav(MenuNav::Action::Back)) {
				ConsumeBack();
				s_keyCaptureSetting = -1;
				strncpy_s(s_status, "KEY UNCHANGED", _TRUNCATE);
				return;
			}
			if (KeyPressed(kKeyBackspace)) {
				UnbindSetting(s_keyCaptureSetting);
				return;
			}
			for (UInt32 scanCode = 1; scanCode < 256; scanCode++)
				if (KeyPressed(scanCode)) {
					s_globalPreview[s_selectedCategory][s_keyCaptureSetting] = (float)scanCode;
					s_keyCaptureSetting = -1;
					strncpy_s(s_status, "KEY SET, APPLY TO SAVE", _TRUNCATE);
					return;
				}
		}

		void UpdateMenuInput(bool togglePressed)
		{
			bool back = Nav(MenuNav::Action::Back);
			if (s_horseNameOpen) { UpdateHorseNameInput(); return; }
			if (ShowroomPage::IsOpen()) {
				if (togglePressed) RequestClose(Via::Shortcut);
				else if (back) { ConsumeBack(); ShowroomPage::Close(); }
				else if (KeyPressed(kKeyEnter) || PadButtonPressed(kXboxMask_BUTTON_A)) {
					ShowroomPage::Close();
					QueueSpawn(s_selectedVehicle);
				}
				else if (s_nav.Zone()) ShowroomPage::CycleView(s_nav.Zone());
				return;
			}
			if (s_section == kSectionControls && s_padCapture >= 0) { UpdatePadCapture(); return; }
			if (s_keyCaptureSetting >= 0) { UpdateKeyCapture(); return; }
			if (togglePressed) {
				RequestClose(Via::Shortcut);
				return;
			}
			bool garageSearch = s_section == kSectionGarage && !s_tuningOpen && !KitPage::IsOpen();
			if (back) {
				ConsumeBack();
				if (garageSearch && (s_searchFocused || s_search[0])) ClearGarageSearch();
				else if (s_section == kSectionWorld && WorldPage::Back()) return;
				else if (s_section == kSectionGarage && KitPage::IsOpen()) KitPage::Back();
				else if (s_section == kSectionGarage && s_tuningOpen) {
					StoreCurrentDraft();
					s_tuningOpen = false;
					s_status[0] = 0;
				} else RequestClose(Via::Shortcut);
				return;
			}
			//while typing, letters belong to the search and never reach the shortcuts
			if (garageSearch && s_searchFocused) {
				UpdateSearchInput();
				if (KeyPressed(kKeyEnter)) s_searchFocused = false;
				GarageStep(s_nav.Vertical());
				return;
			}
			if (int section = s_nav.Page()) {
				EnterSection((s_section + kSectionCount + section) % kSectionCount);
				return;
			}
			int sub = s_nav.Zone();
			int vertical = s_nav.Vertical();
			int horizontal = s_nav.Horizontal();
			switch (s_section) {
			case kSectionGarage:
				if (KitPage::IsOpen()) UpdateKitInput(vertical);
				else if (s_tuningOpen) UpdateSettingsInput();
				else UpdateGarageInput(sub ? sub : horizontal, vertical);
				break;
			case kSectionSettings: UpdateSettingsInput(); break;
			case kSectionControls: UpdateControlsInput(); break;
			case kSectionHorses: UpdateHorsesInput(vertical); break;
			case kSectionRacing: UpdateRacingInput(sub, vertical, horizontal); break;
			case kSectionWorld:
				WorldPage::Input(WorldHost(), vertical, horizontal, KeyPressed(kKeyEnter) || PadButtonPressed(kXboxMask_BUTTON_A));
				ApplyWorldChanges();
				break;
			}
		}

		//InterfaceManager::Idle's console check, JIP and Stewie Tweaks rebind the key by replacing this call
		constexpr UInt32 kConsoleToggleCall = 0x70E5FE;
		constexpr UInt32 kConsoleControl = 29;

		//asks the game's own console check against the real previous keys, the wiped ones fake a fresh press
		bool ConsoleToggleRequested(OSInputGlobals* input)
		{
			const UInt8* call = (const UInt8*)kConsoleToggleCall;
			if (*call != 0xE8) return false;
			UInt32 target = kConsoleToggleCall + 5 + *(const SInt32*)(call + 1);
			UInt8 wiped[sizeof(input->lastKeyStates)];
			memcpy(wiped, input->lastKeyStates, sizeof(wiped));
			memcpy(input->lastKeyStates, s_prevKeys, sizeof(wiped));
			bool requested = ThisCall<UInt32>(target, input, kConsoleControl, (UInt32)1) != 0;
			if (!requested) memcpy(input->lastKeyStates, wiped, sizeof(wiped));
			return requested;
		}

		void ClearPadControls(XINPUT_GAMEPAD_EX* gamePad)
		{
			gamePad->wButtons = 0;
			gamePad->bLeftTrigger = 0;
			gamePad->bRightTrigger = 0;
			gamePad->sThumbLX = 0;
			gamePad->sThumbLY = 0;
			gamePad->sThumbRX = 0;
			gamePad->sThumbRY = 0;
		}

		void SuppressInput(OSInputGlobals* input)
		{
			RideControls::ConsumeMenuInput(true,true,true);
			if (!input) return;
			memset(input->currKeyStates, 0, sizeof(input->currKeyStates));
			memset(input->lastKeyStates, 0, sizeof(input->lastKeyStates));
			memset(input->currButtonStates, 0, sizeof(input->currButtonStates));
			memset(input->lastButtonStates, 0, sizeof(input->lastButtonStates));
			input->currMouseMovementX = 0;
			input->currMouseMovementY = 0;
			input->currMouseWheelScroll = 0;
			input->lastMouseMovementX = 0;
			input->lastMouseMovementY = 0;
			input->lastMouseWheelScroll = 0;
			ClearPadControls((XINPUT_GAMEPAD_EX*)kGameXInputState);
			ClearPadControls((XINPUT_GAMEPAD_EX*)kGameXInputPreviousState);
		}

		//the horse's steering guide comes before the arena's welcome, one card at a time
		void OpenNotice()
		{
			char menu[48];
			Hints::MenuLabel(menu, s_usingPad);
			if (const char* guide = HorseIntroduction::Open()) {
				static char steering[48];
				s_notice.title = MountNoun::Expand("{MOUNT} STEERING", MountNounOf(GetPlayerVehicle()), steering);
				s_notice.body = guide;
				s_notice.height = 440;
				snprintf(s_notice.footer, sizeof(s_notice.footer), "Click, A, Enter or Activate to continue. Review controls and tips in %s. Esc shows this again next ride.", menu);
				s_notice.active = HorseIntroduction::Active;
				s_notice.ended = [](NoticeEnd end) {
					HorseIntroduction::Dismiss(end == NoticeEnd::Acknowledged ? HorseIntroduction::Reason::Acknowledged
							: end == NoticeEnd::Postponed                     ? HorseIntroduction::Reason::Postponed
																			  : HorseIntroduction::Reason::Interrupted);
				};
			} else if (const char* welcome = Thunderdome::OpenWelcome(s_usingPad)) {
				s_notice.title = "WELCOME TO THE THUNDERDOME";
				s_notice.body = welcome;
				s_notice.height = 410;
				strcpy_s(s_notice.footer, "Click, A, Enter or Activate to continue. Esc shows this again next visit.");
				s_notice.active = Thunderdome::WelcomeActive;
				s_notice.ended = [](NoticeEnd end) {
					Thunderdome::WelcomeEnded(end == NoticeEnd::Acknowledged, end == NoticeEnd::Postponed);
				};
			} else FeatureNotice(false);
		}

		void CloseChoice()
		{
			bool returnToKit = s_notice.returnToKit;
			if (s_notice) s_notice.ended(NoticeEnd::Interrupted);
			s_notice = {};
			s_choiceOpen = false;
			s_choiceArmed = false;
			if (returnToKit) return;
			s_open = false;
			PadOwnership::SetClaimed(s_blockPadRelease);
			s_renderQueued = false;
			if (s_raceAfterChoice) s_raceStartPending = true;
			if (s_hordeAfterChoice) HordeChallenge::Queue(HordeChallenge::Action::Start);
			s_raceAfterChoice = s_hordeAfterChoice = false;
		}

		//a confirm fires on release, so the held key never reaches the ride once the box closes
		void UpdateChoiceInput(OSInputGlobals* input, bool togglePressed)
		{
			UInt8 activate = input->keyBinds[5];
			bool keyHeld = s_keys[kKeyEnter] || (activate != 0xFF && s_keys[activate]);
			bool padHeld = (s_pad.wButtons & kXboxMask_BUTTON_A) != 0;
			if (s_notice && !s_notice.active()) {
				if (!keyHeld && !padHeld && !s_mouseDown[0]) CloseChoice();
				return;
			}
			if (!s_notice) {
				if (int horizontal = s_nav.Horizontal()) s_choiceSelected = horizontal > 0 ? 1 : 0;
			}
			bool clicked = s_mousePressed[0] && s_choiceButtons[s_choiceSelected].Contains(s_mouseX, s_mouseY);
			if (KeyPressed(kKeyEnter) || (activate != 0xFF && KeyPressed(activate))
				|| PadButtonPressed(kXboxMask_BUTTON_A) || clicked)
				s_choiceArmed = true;
			if (s_choiceArmed && !keyHeld && !padHeld && !s_mouseDown[0]) {
				if (s_notice) s_notice.ended(NoticeEnd::Acknowledged);
				else Hints::Choose(s_choiceSelected == 0);
				CloseChoice();
				return;
			}
			if (togglePressed || Nav(MenuNav::Action::Back)) {
				ConsumeBack();
				if (s_notice) s_notice.ended(NoticeEnd::Postponed);
				else Hints::PostponeChoice();
				CloseChoice();
			}
		}

		void GuardCloseRelease(OSInputGlobals* input)
		{
			if (!input) return;
			bool keyboard = s_blockEscapeRelease || s_blockKeyRelease;
			if (keyboard || s_blockMouseRelease || s_blockPadRelease)
				RideControls::ConsumeMenuInput(keyboard,s_blockMouseRelease,s_blockPadRelease);
			if (s_blockEscapeRelease) {
				bool held = input->currKeyStates[kKeyEscape] != 0;
				input->currKeyStates[kKeyEscape] = 0;
				input->lastKeyStates[kKeyEscape] = 0;
				if (!held) s_blockEscapeRelease = false;
			}
			if (s_blockKeyRelease) {
				bool held = input->currKeyStates[s_blockKeyRelease] != 0;
				input->currKeyStates[s_blockKeyRelease] = 0;
				input->lastKeyStates[s_blockKeyRelease] = 0;
				if (!held) s_blockKeyRelease = 0;
			}
			if (s_blockMouseRelease) {
				bool held = false;
				for (UInt32 i = 0; i < 8; i++) {
					held |= input->currButtonStates[i] != 0;
					input->currButtonStates[i] = 0;
					input->lastButtonStates[i] = 0;
				}
				if (!held) s_blockMouseRelease = false;
			}
			if (s_blockPadRelease) {
				XINPUT_GAMEPAD_EX* gamePad = (XINPUT_GAMEPAD_EX*)kGameXInputState;
				bool held = PadCaptureHeld(*RideControls::MenuPad());
				ClearPadControls(gamePad);
				ClearPadControls((XINPUT_GAMEPAD_EX*)kGameXInputPreviousState);
				if (!held) {
					s_blockPadRelease = false;
					PadOwnership::SetClaimed(false);
				}
			}
		}
	}

	void ReloadOverrides()
	{
		s_overrides.clear();
		s_globalOverrides.clear();
		char path[MAX_PATH];
		WorkshopIniPath(path, sizeof(path));
		std::ifstream file(path);
		UInt32 ignored = 0;
		if (file.is_open()) {
			std::string line;
			SInt32 active = -1;
			while (std::getline(file, line)) {
				line = Trim(line);
				if (line.empty() || line[0] == ';') continue;
				if (line[0] == '[') {
					size_t close = line.find(']');
					std::string section = close == std::string::npos
						? "" : Trim(line.substr(1, close - 1));
					active = -1;
					if ((section.compare(0, 7, "Vehicle") == 0 && section.size() > 7)
						|| (section.size() < 96 && section.find(':') != std::string::npos)) {
						RawVehicleConfig* existing = FindOverride(s_overrides, section.c_str());
						if (existing)
							active = (SInt32)(existing - s_overrides.data());
						else {
							s_overrides.push_back(RawVehicleConfig());
							s_overrides.back().section = section;
							active = (SInt32)s_overrides.size() - 1;
						}
					}
					continue;
				}
				size_t equals = line.find('=');
				if (equals == std::string::npos || active < 0) continue;
				std::string key = Trim(line.substr(0, equals));
				std::string value = Trim(line.substr(equals + 1));
				if (!ManagedKey(key)) {
					ignored++;
					continue;
				}
				SetOverrideKey(s_overrides[(UInt32)active], key.c_str(), value.c_str());
			}
			Log("config ui: %u workshop overrides loaded%s", (UInt32)s_overrides.size(),
				ignored ? "; unknown fields ignored" : "");
		}

		VehicleSettingsIdentity::Migrate(s_overrides);
		SettingsIniPath(path, sizeof(path));
		std::ifstream settings(path);
		if (!settings.is_open()) return;
		std::string line, section;
		ignored = 0;
		while (std::getline(settings, line)) {
			line = Trim(line);
			if (line.empty() || line[0] == ';') continue;
			if (line[0] == '[') {
				size_t close = line.find(']');
				section = close == std::string::npos
					? "" : Trim(line.substr(1, close - 1));
				continue;
			}
			size_t equals = line.find('=');
			if (equals == std::string::npos || !_stricmp(section.c_str(), "Pad") || UserSettings::Owned(section.c_str())) continue;
			std::string key = Trim(line.substr(0, equals));
			std::string value = Trim(line.substr(equals + 1));
			if (!FindGlobalSetting(section.c_str(), key.c_str())) {
				ignored++;
				continue;
			}
			s_globalOverrides.push_back({ section, key, value });
		}
		Log("config ui: %u global overrides loaded%s", (UInt32)s_globalOverrides.size(),
			ignored ? "; unknown fields ignored" : "");
	}

	bool ApplyGlobalOverride(Config& config)
	{
		s_shippedGlobal = config;
		s_shippedGlobalKnown = true;
		UInt32 unknown = 0, invalid = 0, applied = 0;
		for (auto& raw : s_globalOverrides) {
			const GlobalSettingDef* def = FindGlobalSetting(raw.section.c_str(), raw.key.c_str());
			if (!def || !_stricmp(raw.section.c_str(), "Weapons")) continue;
			Config candidate = config;
			if (!ApplyLoadedKey(candidate, raw, false, unknown, invalid)) continue;
			float value = GlobalValue(candidate, *def);
			if (!std::isfinite(value) || value < def->setting.minimum
				|| value > def->setting.maximum) {
				Log("config: [%s] %s=%s is outside native settings range",
					raw.section.c_str(), raw.key.c_str(), raw.value.c_str());
				invalid++;
				continue;
			}
			config = candidate;
			applied++;
		}
		if (applied || invalid)
			Log("config ui: applied %u global fields%s", applied,
				invalid ? "; invalid fields retained shipped values" : "");
		return applied != 0;
	}

	bool ApplyOverride(const char* section, Config& config)
	{
		if (!section || !*section) return false;
		const RawVehicleConfig* profile = FindOverride(section);
		UInt32 unknown = 0, invalid = 0, applied = 0;
		if (UsesRotorcraftPresentation(config))
			for (const auto& raw : s_globalOverrides)
				if (!_stricmp(raw.section.c_str(), "Weapons") && FindWeaponSetting(raw.key.c_str()))
					if (ApplyLoadedKey(config, raw, true, unknown, invalid)) applied++;
		if (profile) for (auto& raw : profile->keys)
			if (ApplyLoadedKey(config, raw, true, unknown, invalid)) applied++;
		if (!profile && !applied) return false;
		Log("config ui: [%s] applied %u workshop fields%s", section, applied,
			invalid ? "; invalid fields retained shipped values" : "");
		return applied != 0;
	}

	void Init(UInt32 toggleKey, float stickDeadzone)
	{
		InitFrameHook();
		s_toggleKey = toggleKey < 256 ? toggleKey : kToggleDefault;
		s_stickDeadzone = stickDeadzone;
		Log("config ui: editor armed on scan code %02X, stick deadzone %.2f", s_toggleKey, s_stickDeadzone);
	}

	bool UpdateInput()
	{
		OSInputGlobals* input = OSInputGlobals::GetSingleton();
		if (!input) return s_open;
		bool openRequested = s_openRequested;
		s_openRequested = false;
		bool toggleDown = s_toggleKey < 256 && input->currKeyStates[s_toggleKey] != 0;
		bool togglePressed = toggleDown && !s_toggleDown;
		s_toggleDown = toggleDown;
		//mid-race the menu is the race card alone, with the world held still behind it
		bool racing = Racing::Active() || HordeChallenge::Active() || HordeChallenge::Results();
		RacePause::Update(s_open && racing);
		if (s_open && racing && (s_section != kSectionRacing || s_choiceOpen || s_raceSetupOpen || s_horseRenameStandalone)) {
			s_quietClose = true;
			Close();
		}

		if (!s_open) {
			GuardCloseRelease(input);
			bool choice = !racing && !togglePressed && !openRequested && (Hints::ChoicePending() || HorseIntroduction::Pending() || Thunderdome::WelcomePending() || FeatureGuides::Pending());
			if (!togglePressed && !openRequested && !choice) return false;
			if (!s_frameHookReady) {
				if (s_horseRenameStandalone) {
					s_horseNameOpen = false;
					s_horseRenameStandalone = false;
				}
				return false;
			}
			InterfaceManager* manager = InterfaceManager::GetSingleton();
			if (!manager || manager->currentMode != 1
				|| ConsoleIsOpen()) {
				if (s_horseRenameStandalone) {
					s_horseNameOpen = false;
					s_horseRenameStandalone = false;
				}
				return false;
			}
			s_horseTargetRefID = HorseOwnership::CurrentRiddenHorseRefID();
			s_open = true;
			s_padCaptureRelease = false;
			s_retryDevice = nullptr;
			s_openAmount = 0;
			s_openClock = 0;
			s_focusValid = false;
			NativeUI::Play(NativeUI::Sound::MenuMode);
			s_mouseX = s_displayWidth * 0.5f;
			s_mouseY = s_displayHeight * 0.5f;
			memcpy(s_prevKeys, input->currKeyStates, sizeof(s_prevKeys));
			memcpy(s_prevMouse, input->currButtonStates, sizeof(s_prevMouse));
			//the menu reads the pad raw and takes the whole pad away from everyone else while
			//it is up, the game's copies are zeroed below and script mods read through the
			//same xinput export the ownership layer filters
			s_prevPad = *RideControls::MenuPad();
			PadOwnership::SetClaimed(true);
			if (choice) {
				bool tips = Hints::ChoicePending() || FeatureGuides::AskFirst();
				s_notice = {};
				if (!tips) OpenNotice();
				if (!tips && !s_notice) {
					CloseChoice();
					return true;
				}
				s_choiceVehicle = Hints::VehicleChoiceWaiting();
				s_choiceOpen = true;
				s_choiceArmed = false;
				s_choiceSelected = 0;
				Log("hints: %s shown", s_notice ? s_notice.title : "first ride choice");
			} else if (!s_horseRenameStandalone) {
				BuildVehicleRows();
				SelectRiddenVehicle();
				OpenInContext();
				Hints::Used("any.menu");
			}
			togglePressed = false;
		}

		memcpy(s_keys, input->currKeyStates, sizeof(s_keys));
		for (UInt32 i = 0; i < 3; i++) {
			s_mouseDown[i] = input->currButtonStates[i] != 0;
			s_mousePressed[i] = s_mouseDown[i] && !s_prevMouse[i];
		}
		s_mouseWheel = input->currMouseWheelScroll > 0 ? 1.0f
			: input->currMouseWheelScroll < 0 ? -1.0f : 0;
		s_pad = *RideControls::MenuPad();
		ReadNav();
		s_usingPad = RideControls::PadUsedLast();

		InterfaceManager* manager = InterfaceManager::GetSingleton();
		bool console = ConsoleVisible();
		if (!manager || (manager->currentMode != 1 && !console)) { s_quietClose = true; Close(); }

		//keys pass untouched to the console or a menu that took over, zeroing last states under a held key re-fires it
		if ((s_open && (console || ConsoleToggleRequested(input))) || !manager || manager->currentMode != 1) {
			memcpy(s_prevKeys, s_keys, sizeof(s_prevKeys));
			for (UInt32 i = 0; i < 3; i++) s_prevMouse[i] = s_mouseDown[i] ? 1 : 0;
			s_prevPad = s_pad;
			return s_open;
		}

		if (s_open) {
			s_mouseX = Clamp(s_mouseX + input->currMouseMovementX * 1.25f,
				0, s_displayWidth - 1);
			s_mouseY = Clamp(s_mouseY + input->currMouseMovementY * 1.25f,
				0, s_displayHeight - 1);
			if (KeyPressed(kKeyPrintScreen)) MenuCapture::Request();
			if (s_closePrompt.Active()) UpdateClosePromptInput(togglePressed);
			else if (s_resetPrompt.open) UpdateResetPromptInput(togglePressed);
			else if (s_choiceOpen) UpdateChoiceInput(input, togglePressed);
			else if (s_insanePromptOpen) UpdateInsanePromptInput(togglePressed);
			else if (GarageManage::IsOpen()) UpdateGarageManageInput(togglePressed);
			else if (s_raceSetupOpen) {
				if (togglePressed || Nav(MenuNav::Action::Back)) {
					ConsumeBack();
					RequestClose(Via::Shortcut);
				}
				else {
					unsigned count = s_raceMode == 2 ? kRaceSetupRows + s_raceSetup.opponents : kRaceSetupRows;
					if (s_raceSetupRow>=count) s_raceSetupRow=0;
					if (int vertical=s_nav.Vertical()) s_raceSetupRow=(s_raceSetupRow+count+vertical)%count;
					if (int horizontal=s_nav.Horizontal()) EditRaceSetup(s_raceSetupRow,horizontal);
					if (KeyPressed(kKeyEnter) || PadButtonPressed(kXboxMask_BUTTON_A)) QueueRaceStart();
				}
			}
			else UpdateMenuInput(togglePressed);
		}

		SuppressInput(input);
		memcpy(s_prevKeys, s_keys, sizeof(s_prevKeys));
		for (UInt32 i = 0; i < 3; i++) s_prevMouse[i] = s_mouseDown[i] ? 1 : 0;
		s_prevPad = s_pad;
		return true;
	}

	void RequestOpen()
	{
		if (Racing::Active() || HordeChallenge::Active()) { CornerMessage("Vehicle tuning is unavailable during an event."); return; }
		if (!s_open) s_openRequested = true;
	}

	void RequestRaceSetup()
	{
		if (!Racing::Active() && !HordeChallenge::Active()) s_raceSetupRequested=true;
	}

	void RequestHorseRename(UInt32 refID)
	{
		if (!refID || Racing::Active() || HordeChallenge::Active()) return;
		s_horseRenameRequested = refID;
	}

	void ProcessPending()
	{
		Showroom::Update();
		KitPage::Apply();
#if DRIVABLES_RAIL
		TrainPage::ApplyPending();
#endif
		MountedTravellers::ProcessSettings();
		if (s_insanePending) {
			bool enable = s_insanePending == 1;
			s_insanePending = 0;
			InsaneMode::SetActive(enable);
		}
		if (HordeChallenge::ProcessPending()) {
			s_blockMouseRelease = s_blockEscapeRelease = s_blockPadRelease = true;
			s_quietClose = true; Close(); return;
		}
		if (Racing::Active() || HordeChallenge::Active()) { s_applyPending=false; s_raceApplyPending=false; s_openRequested=false;
			s_raceSetupRequested = s_raceStartPending = s_raceKindPending = s_spawnPending = false;
			s_recoverPending = 0;
			s_horseRenameRequested = 0;
			return;
		}
		if (s_recoverPending) {
			UInt32 vehicle = s_recoverPending;
			s_recoverPending = 0;
			s_blockMouseRelease = s_blockEscapeRelease = s_blockPadRelease = true;
			s_quietClose = true;
			Close();
			RequestPlayerRecovery(vehicle);
			return;
		}
		if (s_spawnPending) {
			s_spawnPending = false;
			if (!s_pendingSpawnRefID && AlienRecovery::IsCraft(s_pendingSpawnFormID) && !GarageAccess::Debug()) {
				s_blockMouseRelease = s_blockEscapeRelease = s_blockPadRelease = true;
				s_quietClose = true;
				Close();
				AlienRecovery::Request();
				return;
			}
			if (s_pendingSpawnRefID && !VehicleGarage::Parked(s_pendingSpawnRefID)
				&& GarageManage::OfferDelivery(s_pendingSpawnRefID, s_pendingSpawnFormID, s_pendingSpawnName, s_pendingDeliveryFee)) {
				s_status[0] = 0;
				return;
			}
			char message[96];
			if (GarageAccess::Locate(s_pendingSpawnRefID)) sprintf_s(message, "%s marked on screen.", s_pendingSpawnName);
			else {
				const char* failure = nullptr;
				bool prize = !s_pendingSpawnRefID && !GarageAccess::Debug() && RaceRewards::IsFormula(s_pendingSpawnFormID);
				UInt32 delivered = GarageManage::Deliver(s_pendingSpawnFormID, s_pendingSpawnRefID, s_pendingDeliveryFee, &failure);
				if (!delivered) {
					sprintf_s(s_status, "SPAWN REFUSED - %s", failure ? failure : "UNKNOWN");
					return;
				}
				sprintf_s(message, prize ? "%s prize claimed." : "%s delivered.", s_pendingSpawnName);
			}
			CornerMessage(message);
			s_blockMouseRelease = s_blockEscapeRelease = s_blockPadRelease = true;
			s_quietClose = true;
			Close();
			return;
		}
		if (s_raceKindPending) {
			s_raceKindPending=false;
			//a kind with its own course row brings that route's field and lap count
			if (s_raceSetupOpen && Racing::SelectCourseForKind(s_raceKind)) {
				Racing::StartRequest defaults;
				if (Racing::GetStartDefaults(defaults)) {
					s_raceSetup.laps=defaults.laps; s_raceSetup.opponents=defaults.opponents;
					if (Racing::VehicleForBase(defaults.playerBase)==s_raceKind) s_raceSetup.playerBase=defaults.playerBase;
					for (auto& base:s_raceRoster) base=s_raceSetup.playerBase;
				}
			}
		}
		if (s_horseRenameRequested) {
			UInt32 refID = s_horseRenameRequested;
			s_horseRenameRequested = 0;
			HorseOwnership::StableHorseInfo info;
			if (!HorseOwnership::GetHorseInfo(refID, info) || !info.stabled
				|| !info.available || info.dead || info.stolen) {
				CornerMessage("That mount cannot be renamed right now.");
				return;
			}
			BeginHorseName(info.name);
			s_horseRenameStandalone = !s_open;
			s_section = kSectionHorses;
			if (!s_open) s_openRequested = true;
			return;
		}
		if (s_raceSetupRequested) {
			s_raceSetupRequested=false;
			if (RaceTravel::Busy()) { CornerMessage("Already on the way to a race."); return; }
			//inside a race world the loaded row leads, elsewhere the last chosen course or the first installed one
			bool here=Racing::GetStartDefaults(s_raceSetup);
			if (here) s_raceCourse=Racing::CurrentCourse();
			else {
				unsigned count=Racing::CourseCount();
				for (unsigned i=0;i<count && !Racing::CourseWorld(s_raceCourse);++i) s_raceCourse=(s_raceCourse+1)%count;
				if (!RaceTravel::CourseDefaults(s_raceCourse,s_raceSetup)) { CornerMessage("No race world is installed."); return; }
			}
			RaceConditions::Choice conditions = RaceConditions::Last();
			s_raceSetup.weather = RaceConditions::WeatherForm(RaceConditions::WeatherIndex(conditions.weather));
			s_raceSetup.hour = conditions.hour;
			s_raceChoiceCount=0;
			VehicleProfile profile;
			for (unsigned i=0;i<GetProfileCount() && s_raceChoiceCount<kRaceChoices;++i) {
				if (!GetProfile(i,profile)) continue;
				auto kind=Racing::VehicleForBase(profile.formID);
				if (kind==Racing::InvalidVehicle) continue;
				auto& choice=s_raceChoices[s_raceChoiceCount++]; choice.base=profile.formID; choice.kind=kind;
				strncpy_s(choice.name,profile.name,_TRUNCATE);
			}
			s_raceKind=Racing::VehicleForBase(s_raceSetup.playerBase);
			if (s_raceKind==Racing::InvalidVehicle) s_raceKind=Racing::Cars;
			for (unsigned i=0;i<7;++i) s_raceRoster[i]=s_raceSetup.count
				? s_raceSetup.vehicles[i%s_raceSetup.count] : s_raceSetup.playerBase;
			s_raceMode=s_raceSetup.count ? s_raceSetup.count==1 && s_raceSetup.vehicles[0]==s_raceSetup.playerBase ? 1 : 2
				: s_raceKind!=Racing::Cars ? 1 : 0;
			s_raceSetupRow=0;
			s_raceSetupOpen=true; s_section=kSectionRacing; s_raceStartPending=false;
			if (!s_open) s_openRequested=true;
			s_status[0]=0; return;
		}
		if (s_arenaPending) {
			s_arenaPending=false;
			if (RaceTravel::Busy() || Thunderdome::InArena() || !Thunderdome::Go()) return;
			s_blockMouseRelease=s_blockEscapeRelease=s_blockPadRelease=true; s_quietClose=true; Close(); return;
		}
		if (s_raceStartPending) {
			Racing::StartRequest request=s_pendingStart; s_raceStartPending=false;
			bool here=Racing::CurrentCourse()<Racing::CourseCount() && Racing::CourseWorld(Racing::CurrentCourse())==Racing::CourseWorld(s_raceCourse);
			if (here ? !Racing::CanOpenSetup() || !Racing::QueueSetup(request) : !RaceTravel::Begin(s_raceCourse,request)) {
				strncpy_s(s_status,"RACE UNAVAILABLE - CHECK VEHICLES AND LOCATION",_TRUNCATE); return;
			}
			s_blockMouseRelease=s_blockEscapeRelease=s_blockPadRelease=true; s_quietClose=true; Close(); return;
		}
		if (s_raceApplyPending) {
			RaceSettings::Values values = s_pendingRace;
			s_raceApplyPending = false;
			if (!Racing::SaveSettings(values))
				strncpy_s(s_status, "SAVE FAILED - SEE DRIVABLES LOG", _TRUNCATE);
			else {
				s_raceSaved = values;
				strncpy_s(s_status, "SAVED - READY FOR THE NEXT RACE", _TRUNCATE);
			}
			return;
		}
		if (s_pendingStableAction != kHorseStableNone) {
			HorseStableAction action = s_pendingStableAction;
			UInt32 refID = s_pendingStableRefID;
			s_pendingStableAction = kHorseStableNone;
			s_pendingStableRefID = 0;
			HorseOwnership::StableHorseInfo before;
			bool haveBefore = HorseOwnership::GetHorseInfo(refID, before);
			if (action == kHorseStableAdd) {
				if (haveBefore && before.requiresTheft) Close();
				HorseOwnership::StableResult result = HorseOwnership::AddHorseToStable(refID);
				if (result == HorseOwnership::kStableAdded) {
					s_selectedStableRefID = refID;
					sprintf_s(s_status, "%s ADDED TO YOUR STABLE",
						haveBefore ? before.name.displayName : "MOUNT");
				}
				else if (result == HorseOwnership::kStableAlreadyRegistered) {
					s_selectedStableRefID = refID;
					strncpy_s(s_status, "MOUNT IS ALREADY IN YOUR STABLE", _TRUNCATE);
				}
				else if (result == HorseOwnership::kStableTheftPrompt)
					s_status[0] = 0;
				else if (result == HorseOwnership::kStableDead)
					strncpy_s(s_status, "DEAD MOUNTS CANNOT BE REGISTERED", _TRUNCATE);
				else if (result == HorseOwnership::kStableNotRiding)
					strncpy_s(s_status, "YOU MUST BE RIDING THAT MOUNT TO REGISTER IT", _TRUNCATE);
				else if (result == HorseOwnership::kStableHostile)
					strncpy_s(s_status, "A FRIGHTENED MOUNT CANNOT BE REGISTERED", _TRUNCATE);
				else if (result == HorseOwnership::kStableFull)
					strncpy_s(s_status, "THE STABLE REGISTRY IS FULL", _TRUNCATE);
				else strncpy_s(s_status, "MOUNT REGISTRATION FAILED", _TRUNCATE);
			}
			else if (action == kHorseStableActivate) {
				if (HorseOwnership::SetActiveHorse(refID))
					sprintf_s(s_status, "%s IS NOW YOUR ACTIVE MOUNT",
						haveBefore ? before.name.displayName : "MOUNT");
				else strncpy_s(s_status, "ACTIVE MOUNT CHANGE FAILED", _TRUNCATE);
			}
			else if (action == kHorseStableRemove) {
				if (HorseOwnership::RemoveHorseFromStable(refID)) {
					sprintf_s(s_status, "%s REMOVED FROM YOUR STABLE",
						haveBefore ? before.name.displayName : "MOUNT");
					s_selectedStableRefID = 0;
				}
				else strncpy_s(s_status, "STABLE REMOVAL FAILED", _TRUNCATE);
			}
			RefreshHorseStableInfo();
		}
		if (s_horseNamePending) {
			UInt32 refID = s_pendingHorseNameRefID;
			char name[sizeof(s_pendingHorseName)];
			strcpy_s(name, s_pendingHorseName);
			s_horseNamePending = false;
			s_pendingHorseNameRefID = 0;
			s_pendingHorseName[0] = 0;
			if (s_platePending) {
				s_platePending = false;
				if (KitPage::IsOpen() && refID == KitPage::Vehicle()) KitPage::Letter(name);
				s_status[0] = 0;
			} else if (!HorseOwnership::SetCustomName(refID, name))
				strncpy_s(s_status, "NAME FAILED - SELECT AN OWNED STABLED MOUNT", _TRUNCATE);
			else if (name[0]) {
				sprintf_s(s_status, "MOUNT NAMED %s", name);
				Hints::Used("horse.name");
				if (s_horseRenameStandalone) {
					char msg[96];
					snprintf(msg, sizeof(msg), "Mount named %s.", name);
					CornerMessage(msg);
				}
			} else {
				strncpy_s(s_status, "BASE NAME RESTORED", _TRUNCATE);
				if (s_horseRenameStandalone) CornerMessage("Mount name cleared.");
			}
			RefreshHorseStableInfo();
			if (s_horseRenameStandalone) {
				s_horseRenameStandalone = false;
				s_blockMouseRelease = s_blockEscapeRelease = s_blockPadRelease = true;
				s_quietClose = true;
				Close();
				return;
			}
		}
		StepCloseApply();
		if (!s_applyPending) return;
		bool global = s_pendingGlobal;
		UInt32 formID = s_pendingFormID;
		Config config = s_pendingConfig;
		char section[sizeof(s_pendingSection)];
		strcpy_s(section, s_pendingSection);
		s_applyPending = false;
		s_pendingGlobal = false;
		if (global) {
			if (!SaveGlobalOverride(config)) {
				strncpy_s(s_status, "SAVE FAILED - SEE DRIVABLES LOG", _TRUNCATE);
				return;
			}
			ReloadGlobalConfig();
			BuildVehicleRows();
			strncpy_s(s_status, "SAVED - LIVE SETTINGS RELOADED", _TRUNCATE);
			return;
		}
		if (!SaveProfileOverride(section, config)) {
			strncpy_s(s_status, "SAVE FAILED - SEE DRIVABLES LOG", _TRUNCATE);
			return;
		}
		if (!CommitProfileOverride(formID, config)) {
			strncpy_s(s_status, "SAVED - RELOAD REQUIRED", _TRUNCATE);
			return;
		}
		Config previous = config;
		bool hadPrevious = false;
		for (UInt32 index = 0; index < s_vehicleRows.size(); index++) {
			VehicleRow& row = s_vehicleRows[index];
			if (row.formID != formID) continue;
			previous = row.authored;
			hadPrevious = true;
			bool editedAfterQueue = ValuesDiffer(row.draft, config) && ValuesDiffer(row.draft, row.authored);
			row.authored = config;
			if (!editedAfterQueue) ConfigToValues(config, row.draft);
			if (index == s_selectedVehicle) LoadVehiclePreview(row);
		}
		bool ridingThis = hadPrevious && formID && GetRiddenProfile() == formID;
		strncpy_s(s_status, ProfileSaveStatus(ridingThis, previous, config), _TRUNCATE);
	}

	void SetRaceResults(const RaceFinish::Board& board, bool visible)
	{
		if (visible && !s_raceResultsVisible) s_raceResultsFade=0;
		s_raceResults=board;
		s_raceResultsVisible=visible && board.count>0;
	}
	void QueueRender(bool loadingScreen)
	{
		InterfaceManager* ui=InterfaceManager::GetSingleton();
		bool gameplay=ui && ui->currentMode==1 && !ConsoleIsOpen();
		bool results=s_raceResultsVisible && gameplay;
#if DRIVABLES_RAIL
		bool hint = gameplay && (Hints::HasCard() || Showtime::HasCard() || HorseAffinityFeedback::HasCard() || AwardNotification::HasCard() || SightView::Current() != SightView::Mode::None || Racing::Active() || HordeChallenge::Active() || SeatGauge::Visible() || Balloon::GaugeVisible() || HangGlider::GaugeVisible() || TrafficDraw::Enabled() || TrainHud::Visible());
#else
		bool hint = gameplay && (Hints::HasCard() || Showtime::HasCard() || HorseAffinityFeedback::HasCard() || AwardNotification::HasCard() || SightView::Current() != SightView::Mode::None || Racing::Active() || HordeChallenge::Active() || SeatGauge::Visible() || Balloon::GaugeVisible() || HangGlider::GaugeVisible() || TrafficDraw::Enabled());
#endif
		//F10 draws after the game's own UI, so it steps aside while the console is up rather than cover it
		bool menu = s_open && !ConsoleVisible();
		s_renderQueued = s_frameHookReady && (menu || results || hint) && !loadingScreen;
		if (HordeChallenge::Active()) HordeHudTrace::Queue(true, (!s_frameHookReady ? HordeHudTrace::NoHook : 0u)
			| (!gameplay ? HordeHudTrace::NoGameplay : 0u) | (loadingScreen ? HordeHudTrace::Loading : 0u)
			| (s_open ? HordeHudTrace::Menu : 0u) | (ConsoleVisible() ? HordeHudTrace::Console : 0u));
		else HordeHudTrace::Queue(false, 0);
	}

	void DrawQueued()
	{
		HordeHudTrace::Render(HordeHudTrace::Draw::Entered);
		if (!s_renderQueued) { HordeHudTrace::Render(HordeHudTrace::Draw::NoQueue); return; }
		s_renderQueued = false;
		Overlays::Frame overlays;
		if (!s_open) overlays = Overlays::Collect();
		if (s_raceResultsVisible) overlays.affinityShown = overlays.awardShown = false;
		if (!s_open && !s_raceResultsVisible && !overlays.Any()) { HordeHudTrace::Render(HordeHudTrace::Draw::NoOverlay); return; }
		auto* renderer = NiDX9Renderer::GetSingleton();
		void* device = renderer ? renderer->device : nullptr;
		if (!device) {
			HordeHudTrace::Render(HordeHudTrace::Draw::NoDevice);
			if (!s_rendererWarning) {
				s_rendererWarning = true;
				Log("config ui: renderer device unavailable");
			}
			return;
		}
		if (!InitRenderer(renderer)) {
			HordeHudTrace::Render(HordeHudTrace::Draw::NoRenderer);
			return;
		}
		ImGui::SetCurrentContext(s_context);
		if (!ConfigMenuRenderer::GetDisplaySize(device, s_displayWidth, s_displayHeight)) {
			HordeHudTrace::Render(HordeHudTrace::Draw::NoViewport); return;
		}
		s_mouseX = Clamp(s_mouseX, 0, s_displayWidth - 1);
		s_mouseY = Clamp(s_mouseY, 0, s_displayHeight - 1);

		LARGE_INTEGER now;
		QueryPerformanceCounter(&now);
		float delta = s_clockFrequency.QuadPart
			? (float)((double)(now.QuadPart - s_lastFrame.QuadPart)
				/ (double)s_clockFrequency.QuadPart) : 1.0f / 60.0f;
		s_lastFrame = now;
		delta = Clamp(delta, 1.0f / 240.0f, 0.1f);
		s_openAmount += (1.0f - s_openAmount) * Clamp(delta * 14.0f, 0, 1);
		if (s_open) s_openClock += delta;

		ImGuiIO& io = ImGui::GetIO();
		io.DisplaySize = ImVec2(s_displayWidth, s_displayHeight);
		io.DisplayFramebufferScale = ImVec2(1, 1);
		io.DeltaTime = delta;
		io.AddMousePosEvent(s_mouseX, s_mouseY);
		for (UInt32 i = 0; i < 3; i++) io.AddMouseButtonEvent(i, s_mouseDown[i]);
		if (s_mouseWheel) io.AddMouseWheelEvent(0, s_mouseWheel);
		ImGui::NewFrame();
		if (s_open && s_choiceOpen) DrawChoice(ImGui::GetBackgroundDrawList(), io.DisplaySize);
		else if (s_open) DrawInterface(ImGui::GetBackgroundDrawList(), io.DisplaySize);
		if (s_open) UpdateMenuSounds();
		else {
			if (s_raceResultsVisible) {
				s_raceResultsFade=(std::min)(1.0f,s_raceResultsFade+delta*5);
				DrawRaceResults(ImGui::GetBackgroundDrawList(),io.DisplaySize);
			}
			Overlays::Draw(ImGui::GetBackgroundDrawList(), io.DisplaySize, overlays, s_usingPad);
		}
		ImGui::Render();
		bool rendered = ConfigMenuRenderer::Render(ImGui::GetDrawData(), device);
		if (overlays.hordeShown) HordeHudTrace::Render(rendered ? HordeHudTrace::Draw::Submitted : HordeHudTrace::Draw::Failed,
			(unsigned)s_displayWidth, (unsigned)s_displayHeight);
		if (rendered && overlays.affinityShown) HorseAffinityFeedback::Rendered(overlays.affinity.serial);
		if (s_open) MenuCapture::AfterDraw(device);
		Showroom::EndFrame();
	}

	void Close()
	{
		s_closePrompt.Reset();
		s_resetPrompt.Reset();
		s_insanePromptOpen = false;
		s_insanePromptFocus = 0;
		s_insanePending = 0;
		GarageManage::Close();
		if (s_notice) s_notice.ended(NoticeEnd::Interrupted);
		s_notice = {};
		s_recoverPending = 0;
		s_choiceOpen = false;
		s_choiceArmed = false;
		s_openRequested = false;
		s_raceSetupOpen=s_raceSetupRequested=s_raceStartPending=s_spawnPending=false;
		s_raceAfterChoice = s_hordeAfterChoice = false;
		KitPage::Close();
		//the load, new game and main menu paths close with the menu already shut and drop the models too
		if (s_open) Showroom::Hide();
		else Showroom::Release();
		ShowroomPage::Close();
		bool quiet = s_quietClose;
		s_quietClose = false;
		if (!s_open) {
			s_blockPadRelease = false;
			PadOwnership::SetClaimed(false);
			return;
		}
		for (bool down : s_mouseDown) s_blockMouseRelease |= down;
		RideControls::ConsumeMenuInput(true,true,true);
		if (!quiet) NativeUI::Play(NativeUI::Sound::Cancel);
		s_activeSetting = 0;
		s_open = false;
		PadOwnership::SetClaimed(s_blockPadRelease);
		s_renderQueued = false;
		s_dragSetting = -1;
		s_keyCaptureSetting = -1;
		s_searchFocused = false;
		s_padCapture = -1;
		s_padCaptureRelease = false;
		s_horseTargetRefID = 0;
		s_horseNameOpen = false;
		s_horseRenameStandalone = false;
		s_horseRenameRequested = 0;
		s_plateEdit = false;
		s_horseNameRefID = 0;
		s_horseNameInput[0] = 0;
		s_horseBaseName[0] = 0;
		s_horseHadCustomName = false;
		Log("config ui: editor closed");
	}

	bool IsOpen()
	{
		return s_open;
	}

	UInt32 ToggleKey() { return s_toggleKey; }
}
