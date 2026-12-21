#pragma once

#include "../dynamics/DynamicsCore.h"
#include "../dynamics/FlatTyre.h"
#include "../dynamics/HoverBikeDodge.h"
#include "../dynamics/BalloonDynamics.h"
#include "../dynamics/GliderDynamics.h"
#include "MenuNavPolicy.h"
#include "PopulationRules.h"

//same spelling as internal/base_defs.h, so both may be included in either order.
//declared here so the config can be built and tested without the game headers
typedef unsigned char UInt8;
typedef unsigned short UInt16;
typedef unsigned long UInt32;
typedef signed long SInt32;

namespace Drivables
{
	constexpr UInt32 kPassengerCapacity = 3;

	struct PassengerSeatConfig
	{
		UInt32 idleLow = 0;
		char skeleton[128] = "";
		float sideOffset = 0;
		float capsuleSideOffset = 0;
		float fwdOffset = 0;
		float zOffset = 0;
		float yawOffset = 0;
		bool enclosed = false;
		//an open seat at the door of an enclosed cabin
		bool door = false;
		//a pedalling seat on a cycle, taken only by someone who could ride the cycle, who pedals its second crank
		bool pedals = false;
		//the node of the ride's model that shuts that door, hidden while the seat is taken
		char doorNode[32] = "";
		//the player's view is held in first person on this seat
		bool firstPerson = false;
		//a weapon of the ride's own plugin the player is handed on this seat and cannot put away
		UInt32 weaponLow = 0;
		//a second such weapon the player may change to and back from
		UInt32 secondWeaponLow = 0;
		//degrees to each side of the way the seat faces that the player's look is held within, 0 leaves it free
		float lookArc = 0;
		//the share of the rounds that reach the player on this seat that the hull takes in the player's place
		float hullCover = 0;
		bool capsuleSideSet = false;
		bool positionSet = false;
	};

	struct Config
	{
		bool qualifiedForms = false;
		char driverPack[96] = "";
		char transitionPack[96] = "";
		char partsProfile[96] = "";
		char impactProfile[96] = "";
		unsigned impactProfileIndex = 0xFFFFFFFF;
		UInt32 handlingPreset = DrivingDynamics::kHandlingBalanced;
		UInt32 jumpAssist = 2;
		bool easyRoads = false;
		UInt32 speedUnits = 0;
		UInt32 roadDashboardMode = 0;
		UInt32 keyConfigMenu = 0x44;
		UInt32 padConfigMenu = 0; //which of RideControls::kMenuChords opens the settings menu on a pad
		float menuStickDeadzone = MenuNav::kDefaultStickDeadzone;
		UInt32 keyHorseWhistle = 0x23;
		bool worldPlacements = true;
		bool worldStreetCleaner = true, worldBucketLoader = true;
		bool industrialMachine = false;
		UInt32 keyWork = 0x31;
		UInt32 keyThermal = 0x17;
		bool worldVehicleSpawning = true;
		bool spawnDebug = false;
		bool encounterHitSquadNCR = true, encounterHitSquadLegion = true, encounterHitSquadNCRAir = true, encounterDogfightAlien = true;
		bool encounterHitSquadTalon = true, encounterHitSquadRegulator = true;
		bool encounterBossNCRArmour = true, encounterBossFiendWarlord = true, encounterBossLegionChariot = true, encounterBossRaiderRam = true;
		bool worldBicycle = true;
		bool worldMotorbike = true;
		bool worldPlane = true;
		bool worldSkateboardNorth = true;
		bool worldSkateboardEast = true;
		bool worldSkateboardNellis = true;
		bool worldPogo = true;
		bool worldUnicycle = true;
		bool worldOldRustyCar = true;
		bool worldPatrolCar = true;
		bool worldWheelchairClinic = true;
		bool worldWheelchairMcCarran = true;
		bool worldBicycleMcCarran = true;
		bool worldBoat = true;
		bool worldGolfCart = true;
		bool worldPatrolCarHighway = true;
		bool worldVertibird = true;
		bool worldCorvega = true;
		bool worldB29 = true;
		bool worldApocalypticBuggy = true;
		bool worldType736 = true;
		bool worldHighwayman = true;
		bool worldHopperVault21 = true;
		bool worldHopperNovac = true;
		bool worldHoverBike = true;
		bool worldHotrod = true;
		bool worldTruckJunction = true;
		bool worldTruckPowder = true;
		bool worldArmyTrucks = true;
		bool worldFireTrucks = true;
		bool worldDeathCar = true;
		bool worldInterceptor = true;
		bool worldDeSoto = true;
		bool worldPershing = true;
		bool worldCommonwealthTank = true;
		bool worldMarineAPC = true;
		bool worldMotorChariot = true;
		bool worldKhanScramblers = true;
		bool worldFighterJet = true;
		bool worldAlienCraft = true;
		bool worldWoodenCart188 = true;
		bool worldWoodenCartGrub = true;
		bool worldTrailerForlornHope = true;
		bool worldTrailerCampGolf = true;
		bool worldHovercraft = true;
		bool worldTandem188 = true;
		bool worldFusionFlea = true;
		bool worldMountsOnly = false;
		bool worldSites = true; //vehicles created at another master's worldspace sites, NewVegasDrivables.ini [WorldSites]
		bool horseFeedDrops = true;			//1 to 3 bags beside each hitching post, back after the cell respawn
		bool wildHorses = true; //the wild herds, a tamed horse stays its owner's when they are off
		bool vendorJerryCans = true; //jerry cans per restock at mojave fuel vendors
		bool vendorCoolant = true; //reactor coolant cans per restock at tech and military vendors
		bool coolantLoot = true;			//reactor coolant entry in the vanilla toolbox, factory, military and fire house clutter lists
		float coolantLootChance = 40.0f;	//percent of drawn coolant slots that hold a can, drives the DrvCoolantLootChance global
		bool jerrycanLoot = true; //jerry can entry in the vanilla toolbox, factory, military and fire house clutter lists
		float jerrycanLootChance = 60.0f; //percent of drawn jerry can slots that hold a can, drives the DrvJerrycanLootChance global
		float jerrycanValue = 100.0f; //caps, written over DrvJerrycan's value form
		float fuelUse = 50.0f; //percent of each profile's authored burn, damage leaks and coolant excluded
		bool autoStoreParked = false;
		bool freeDelivery = false;
		float deliveryFeeMultiplier = 1.0f;
		bool freeCustomisation = false;
		float kitPriceMultiplier = 1.0f;
		bool horseMapMarker = true;
		bool crashMarker = true;	//locate marker on the ride a thrown player left, requires jip ln
		float deliveryMarkerSeconds = 120.0f; //the same marker over a delivered vehicle until it is mounted, 0 for none
		float crashMarkerRange = 5000.0f; //units beyond which the marker hides, the map marker covers the rest, 0 for no limit
		float crashMarkerEdge = 32.0f; //hud units the marker keeps from the screen edge when its ride is off screen
		bool flightPathMarker = true;	//hud symbol where a hand-flown plane is heading
		bool courseMarker = true;	//hud symbol on the hoop or pylon a running course wants next
		bool vehicleDeformation = true;	//master gate for dents, torn panels, lamps, glass and tyres
		bool horseGreetings = true;
		bool riderLanterns = true; //npc riders hang a lit lantern from the saddle after dark
		bool horseLantern = true; //the player's saddled horses do too
		bool horseSaddleGuns = true; //a mounted rider's holstered long gun rides at the saddle
		bool horseSocialInteractions = true;
		bool horseAffinity = true;
		bool horseAffinityMilestones = true;
		UInt32 horseAffinityFeedback = 2;
		float horseAffinityVolume = .8f;
		bool horseAffinityReducedMotion = false;
		float horseAffinityGain = 1.0f;
		float horseDroppingsMinSeconds = 240;
		float horseDroppingsMaxSeconds = 480;
		bool horseRecoverySounds = true;
		bool horseGaitLadder = true;
		bool horseHoofDust = true;
		float horseWaterStepGain = 0.6f; //wading and wet hoof step volume, 0 silent
		float horseSwimLoopGain = 1.0f; //swim churn loop volume, 0 silent
		float horseWetHoofSeconds = 10.0f; //seconds a hoof drips after leaving the water
		bool horseCoats = true;
		float lassoQuestBreakFreeSeconds = 75.0f;
		float lassoBreakFreeSeconds = 75.0f; //seconds before a ground hogtied captive works loose, 0 for permanent
		bool riderLoad = true;	//carried weight slows the rides that struggle with it
		bool riderLimbs = true;	//crippled rider and horse legs and arms slow the ride
		float loadReference = 1000.0f;	//pounds where a ride with no lockout reaches its full loss
		float minRideDrive = 0.25f;	//limb drive below this refuses the ride
		float loadNoticeLoss = 0.05f;	//top speed a load must cost before mounting mentions it
		float carLoadSpeedLoss = 0.15f;	//car top speed lost per load mass over car mass
		float carLoadSpeedLossMax = 0.25f;
		UInt32 keyLandingGear = 0x31;
		UInt32 keyCruise = 0x4C;
		UInt32 keyPayload = 0x10;
		UInt32 keyTrimToggle = 0x37, keyTrimUp = 0x48, keyTrimDown = 0x50;
		UInt32 keyTrimIn = 0x4B, keyTrimOut = 0x4D, keyTrimReset = 0x4C;
		float missileCameraChance = 1.0f;
		float nukeMinHeight = 36.0f;	//metres of ground clearance a mini-nuke release needs
		UInt32 vertibirdGun = 0;
		UInt32 vertibirdPayload = 0;
		UInt32 cameraMotion = 1;
		UInt32 rememberVehiclePOV = 0;
		UInt32 cameraDirectorEnabled = 1;
		UInt32 cameraRoadShakeEnabled = 0;
		UInt32 cameraImpactEffectsEnabled = 1;
		UInt32 cameraDynamicFovEnabled = 1;
		UInt32 cameraRollEnabled = 1;
		UInt32 cameraJumpSlowmoEnabled = 1;
		UInt32 stingers = 1;
		UInt32 ridePopups = 1;
		UInt32 stuntXP = 1;
		bool deckTrickBanners = false; //a banner for every skateboard trick, landing and lost combo
		UInt32 vehicleDust = 1;
		UInt32 glassRain = 1;
		UInt32 seatedPipBoyInstant = 0;
		UInt32 drivingHeadingStrip = 1;
		UInt32 drivingNativeCompass = 0;
		bool fitShortDriver = false;
		float stingerVolume = 0.8f;
		UInt32 raceFlyby = 1;
		float topSpeed = 900.0f;
		float reverseMax = 300.0f;
		float boatSideGrip = 1.0f;
		float boatSlipRoll = 0;
		float boatCushion = 0;
		float boatCushionHeight = 60.0f;
		UInt32 boatAirFan = 0;
		float boatSpray = 0;
		float animSpeedBase = 450.0f;
		float wheelSteerScale = 1.0f;
		float speedFov = 12.0f;
		float camAccelStretch = 0.25f;
		float camBrakeDive = 0.12f;
		float camSpeedShake = 1.0f;
		float camRoadShake = 1.0f; //share of the bump shake this ride passes to the camera
		float camSurgeFov = 4.0f;
		float camSwingSpeed = 1.2f;
		float camLookCorner = 4.0f;
		float camRollSteer = 3.5f;
		float camRollBank = 0.25f;
		float camRollMax = 5.0f;
		bool camDirector = true;
		float camDirectorMaxDist = 2000.0f;
		float camDirectorOrbit = 20.0f;
		float slowmoJump = 0.5f;
		float slowmoMinAir = 0.55f;
		float slowmoMaxTime = 1.0f;
		float slowmoMinVz = 4.0f;
		float slowmoMinFlight = 1.2f;
		//0 whole flight, 1 launch to apex, 2 apex to landing
		UInt32 slowmoTiming = 0;
		float impactBlur = 1.0f;
		float takeControlMassMax = 150.0f;
		float takeControlSpeedMax = 2.0f; //m/s, any coasting ride this slow can be caught
		float coastMaxSeconds = 20.0f; //a riderless coast ends here, a legacy actor vehicle only once slow
		float walkerPushRate = 80.0f; //kg of live hull that take a walker's full shove each second, 0 keeps the engine's rule
		float walkerPushFullMass = 95.0f; //hulls up to this take all of that share
		float walkerPushStopMass = 400.0f; //hulls from this up take none
		bool damageFx = true;
		UInt32 keyHandbrake = 56;	//lalt
		UInt32 keyAirLeanForward = 42;
		UInt32 keyAirLeanBack = 29;
		UInt32 keyBoost = 42;	//lshift
		float gripSoft = 0.90f;
		float gripHard = 1.00f;
		float gripMetal = 0.92f;
		float gripWood = 0.86f;
		float lateralGripScale = 1.0f;
		UInt32 sndRoll = 1, sndPitch = 1, sndIdle = 1;
		UInt32 sndRollCap = 1, sndPitchCap = 1, sndIdleCap = 1;
		UInt32 profileAudio = 1;			//data-driven engine banks when the vehicle names a profile
		UInt32 profileExhaust = 0;			//stage two, enabled after the stage one runtime pass
		char audioProfile[96] = "";
		char hudStyle[16] = "bakelite";
		//per-vehicle one-shots, value "none" silences the slot
		char sndDoorEnter[96] = "Data\\Sound\\fx\\drivables\\door_enter.wav";
		float sndDoorEnterGain = 1.0f;
		char sndDoorExit[96] = "Data\\Sound\\fx\\drivables\\door_exit.wav";
		char sndDoorLayer[96] = "none";
		char sndIgnition[96] = "none";
		UInt32 ignitionOverridesProfile = 0;
		char sndDisengage[96] = "none";
		char sndClutch[96] = "none";
		char sndHorn[96] = "none";
		char sndHornLoop[96] = "none";
		char sndSirenLoop[96] = "none";
		char sndTurretGun[96] = "Data\\Sound\\fx\\fx\\explosion\\artillery\\near\\";
		char sndTurretReload[96] = "none";
		char sndTurretTraverse[96] = "none";
		char sndRepulsor[96] = "Data\\Sound\\fx\\drivables\\hoverbike\\repulsor.wav";
		char sndLightsOn[96] = "none";
		char sndLightsOff[96] = "none";
		char sndSuspension[96] = "Data\\Sound\\fx\\drivables\\suspension\\";
		char sndBump[96] = "none";
		char sndRailTick[96] = "Data\\Sound\\fx\\drivables\\foley\\rail\\tick\\";
		char sndHardBump[96] = "none";
		char sndTyrePop[96] = "Data\\Sound\\fx\\drivables\\foley\\tyre_puncture\\";
		char sndGlass[96] = "Data\\Sound\\fx\\drivables\\foley\\glass\\windows\\";
		char sndHeadlamp[96] = "Data\\Sound\\fx\\drivables\\foley\\glass\\headlamps\\";
		char sndBodyKnock[96] = "none";
		char sndChassisCrash[96] = "none";
		char sndHoodTear[96] = "Data\\Sound\\fx\\drivables\\foley\\knocks\\corvega\\";
		char sndDoorTear[96] = "none";
		char sndLanding[96] = "none";
		char sndJump[96] = "none";
		char sndCrash[96] = "none";
		char sndRollHard[96] = "none";
		char sndRollSoft[96] = "none";
		char sndSkidHard[96] = "none";
		char sndSkidSoft[96] = "none";
		char sndPedal[96] = "none";
		char sndFreewheel[96] = "none";
		char sndBrake[96] = "none";
		char sndGrind[96] = "none";
		char sndGrindLand[96] = "none";
		char sndGrindExit[96] = "none";
		char sndHoverStrain[96] = "none";
		char sndGearTravel[96] = "Data\\Sound\\fx\\drivables\\vertibird\\gear\\travel_lp.wav";
		char sndGearLock[96] = "Data\\Sound\\fx\\drivables\\vertibird\\gear\\lock.wav";
		char sndGunLoop[96] = "Data\\Sound\\fx\\drivables\\vertibird\\gun_fire_lp.wav";
		char sndGunShot[96] = "none";
		float gunInterval = 0.12f;	//s between mounted gun rounds
		char sndTractorBeam[96] = "none";
		char sndAbduct[96] = "none";
		char sndBoostStart[96] = "none";
		char sndBoostEnd[96] = "none";
		char sndBoostLoop[96] = "none";
		char sndBoostSpent[96] = "none";
		char sndBoostReady[96] = "none";
		float seatZOffset = 210.0f;
		float seatFwdOffset = -250.0f;
		float exitSideOffset = 130.0f;
		UInt32 numCompanions = 0;
		float cargoLimit = 0;
		PassengerSeatConfig passengerSeats[kPassengerCapacity];
		PassengerSeatConfig passengerCreatureSeats[kPassengerCapacity];
		//creatures with these skeletons hover in any humanoid seat on their own idle, raised by the offset
		char floatingPassengerSkeletons[256] = "Creatures\\Eyebot\\Skeleton.nif,NVDLC04\\Creatures\\NVDLC04EdeClone\\skeleton.nif,NVDLC04\\Creatures\\NVDLC04EdeClone\\skeleton_Low.nif";
		float floatingPassengerZOffset = 0;
		float runOverMinSpeed = 210.0f;
		float runOverDamageMinSpeed = 420.0f;
		float runOverDamageMult = 0.12f;	//dmg = speed * mult
		float runOverForcePerMS = 2.5f; //ragdoll push force per m/s a struck body is launched at
		float runOverCooldown = 0.75f;
		bool runOverInteraction = true;
		bool pedestrianAvoidance = true;
		UInt32 pedestrianAvoidanceMaxActive = 4;
		float pedestrianScareDistance = 1400.0f;
		float crashMinSpeed = 400.0f;
		float crashDamageMult = 0.03f;		//vehicle dmg = speed * mult
		bool driveByWeapons = true;			//lmb fires the equipped weapon while driving
		bool driveByAllWeapons = false;		//lift the one-handed gate
		bool tyrePop = true;				//tyres blow out from crashes and gunfire
		float tyreCollapse = 0.82f;			//flat tyre, shares of the sidewall: rim drop over the patch
		float tyreSag = 0.14f;				//shrink all round
		float tyreBulge = 0.34f;			//swell at the patch
		float tyrePinch = 0.25f;			//extra swell where the patch ends
		float tyreFlop = 0.12f;				//sideways wander as it rolls
		float flatPullG = 0.13f;			//lateral g a front flat pulls with at speed
		float flatGrip = 0.8f; //grip share a popped tyre keeps, a tandem pair loses the square root per flat
		float flatClearanceShare = 0.5f;	//share of the hull's clearance a flat may lower it by, 0 uncapped
		float hullClearance = 0;			//one-body hull above its tyre bottoms, measured at mount, 0 unmeasured
		float flatDrag = 1.6f;				//rolling resistance added per flat
		float flatLoopDb = -12.0f;			//flap loop level at speed, decibels
		float sirenLoopDb = -8.0f; //siren loop level, decibels
		float hornDb = -6.0f; //horn level, the held loop and the single blast alike, decibels
		float missileWarnDb = -10.0f; //missile lock warning tone level, decibels
		float blowoutChance = 0.25f;		//chance a hard crash or landing pops a tyre
		float tyreLeakDamage = 0;			//shots below this damage leak instead of bursting, 0 means every hit bursts
		char sndFlatLoop[96] = "Data\\Sound\\fx\\drivables\\foley\\tyres\\flat_lp.wav";
		bool detonatesOnShot = false;		//one direct combat hit destroys this vehicle
		bool combatDamage = true;			//direct combat hits wear down hull health
		float combatDamageMult = 1.0f;
		float hullHealth = 1600.0f;
		float hullBurnRate = 0.03f;
		float climbLift = 0;				//tank climb allowance in weights, 0 keeps fCarCrushClimbLift, monster tyres lift with their drive
		float climbEntrySpeed = 0;			//car climb upward speed cap m/s, 0 keeps fCarCrushEntrySpeed
		float climbForwardSpeed = 0;		//tank climb forward speed cap m/s, 0 keeps fCarCrushClimbSpeed
		float climbPitch = 0;				//car climb pitch limit degrees, 0 keeps fCarCrushEntryPitch
		float climbRoll = 0;				//car climb roll limit degrees, 0 keeps fCarCrushEntryRoll
		float climbRate = 0;				//car climb turn rate limit degrees per second, 0 keeps fCarCrushEntryAngularRate
		float climbGrip = 0;				//monster tyre friction against a car face it is pressed into, 0 keeps fGripMetal
		float crushPress = 1;				//how hard this ride's tyres press cars flat, a multiple of their load
		bool parkedBump = true;				//moving vehicles wake parked ones into real physics
		float looseBodyMassRatio = 0.05f;	//a body under this share of the hull's havok mass is batted aside, 0 meets everything as solid
		bool combatTarget = true;			//hostile npcs fight the occupied car via a glued surrogate
		bool thermalFireFlash = false;		//the thermal picture washes white on each shot
		bool aiCombatTarget = true;		//npc-driven cars get the same surrogate
		bool carCrush = true;				//tracked hulls flatten vanilla cars by rewriting their geometry
		int carCrushDebugNudge = 0;		//units every bound car's upper body drops on sight, a milestone check
		float carCrushMinMass = 20000;
		float carCrushRate = 120;
		float carCrushTrackHalfWidth = 20;
		float carCrushContactSlack = 35;
		bool carCrushCollision = true;
		float carCrushGripMult = 2.0f;
		float carCrushClimbReach = 60;
		float carCrushClimbSpeed = 3;
		float carCrushClimbLift = 2;
		float carCrushCollisionStep = 24;
		float carCrushEntrySpeed = 1;
		float carCrushEntryResponse = .25f;
		float carCrushEntryPitch = 25;
		float carCrushEntryRoll = 15;
		float carCrushEntryAngularRate = 20;
		bool beachedAssist = true;
		float beachedAbsentSupport = 0.05f;
		float beachedReachExcess = 0.5f;
		UInt32 beachedMinWheels = 2;
		float beachedTouchAge = 0.25f;
		float beachedThrottle = 0.65f;
		float beachedSpeed = 1.0f;
		float beachedStallTime = 1.5f;
		float beachedMinUp = 0.65f;
		float beachedLiftSpeed = 0.38f;
		float beachedSlideSpeed = 0.6f;
		float beachedAcceleration = 3.0f;
		float beachedAssistTime = 0.6f;
		float beachedRetryDelay = 1.0f;
		float beachedProbeDistance = 60.0f;
		float beachedLateralBias = 0.5f;
		UInt32 combatTargetForm = 0x0015AD16;	//legacy selector for the esp-owned combat target
		float combatTargetZ = 40.0f;		//surrogate glue height above the hull datum
		float combatRadiusMult = 1.0f;		//scales how close melee must get to connect
		float combatLeadScale = 1.0f; //how far npcs lead a moving ride's occupants, 1 the engine's lead for a walker, 0 none
		bool glassShatter = true;			//windows hide with a crash of glass when shot
		bool hoodDamage = true;				//hood pops, flutters and tears off
		bool doorDamage = true;				//authored front doors tear off under gunfire
		bool bumperDamage = true;
		bool trailers = true;				//towed trailers
		UInt32 trailerLog = 0; //0 events, 1 once-a-second telemetry, 2 per-frame traces
		bool trailer = false;				//this profile is a towed trailer hull, never driven
		bool trailerShafts = false;			//the coupling is a pair of shafts for a draught animal, not a lunette
		float trailerTipX = 0;				//shaft tips, the parked trailer rests on them when set
		float trailerTipY = 0;
		float trailerTipZ = 0;
		bool towHitch = false;				//this profile can tow a trailer from fHitchX/fHitchZ
		float hitchX = 0;					//coupling point behind the hull origin
		float hitchZ = 0;
		float trailerCouplerX = 0;			//trailer coupler ahead of its axle origin
		float trailerCouplerZ = 0;
		float trailerCoMX = 0;				//authored centre of mass of the trailer hull
		float trailerCoMZ = 0;
		float trailerHalfTrack = 0;
		float trailerWheelRadius = 0;
		float trailerGrip = 0.9f;			//axle friction coefficient
		float trailerRollingResistance = 0.02f;	//share of weight
		float trailerBrake = 0.6f;			//share of the axle grip applied when the tug brakes
		float trailerCatch = 45.0f;			//coupler within this of the hitch latches, hulls meet at 35
		float trailerCatchAngle = 80.0f;	//degrees between headings, the yaw travel
		float trailerCatchHeight = 45.0f;	//coupler this far above or below the hitch still latches
		float trailerCatchSpeed = 2.5f;		//m/s closing
		float hitchStiffness = 900.0f;		//joint spring, 1/s^2
		float hitchBreak = 30000.0f;		//newtons
		float hitchMassRatio = 1.0f;		//reaction on the tug as a share of the real pull
		float trailerYawLimit = 80.0f;		//degrees of travel before the soft stop
		float trailerYawBreak = 25.0f;		//degrees past the limit that tear the coupling off, 0 never
		float trailerPitchLimit = 40.0f;
		float trailerRollLimit = 20.0f;
		float trailerUpright = 0.5f;		//roll spring gain, 0 off
		UInt32 maxAiDrivers = 16; //concurrent ai sessions, 1..16
		float aiCruise = 12.0f;				//ai cruise speed, m/s
		float chaseLeash = 3000.0f;			//game units before a chaser loses the target
		UInt32 keyFlare = 0x4F;				//numpad1 while flying, dump flares
		float flareCooldown = 6.0f;
		float flareDecoyChance = 1.0f;		//share of guided missiles a flare takes, every one while the flare burns
		bool inboundSlow = true;			//game time slows the moment a guided missile is fired at the player
		float inboundSlowScale = 0.08f;	//the deepest the clock goes
		float inboundSlowSeconds = 1.5f;	//real seconds the missile's flight is stretched to fill
		float aiAirSpeedScale = 1.15f;		//ai rotorcraft chase at the profile top speed times this
		float aiAirLeash = 8000.0f;			//game units before an airborne chaser loses the target
		bool aiAirCombat = true;			//ai rotorcraft hold height, manoeuvre and shoot on a chase
		float aiFlightHeight = 600.0f;		//game units above the target
		float aiFlightMinGap = 300.0f;		//game units the ai keeps above the ground
		float aiFlightClimbRate = 12.0f;	//m/s
		float aiGunRange = 4500.0f;			//game units
		float aiGunCone = 18.0f;			//degrees off the nose
		float aiGunBurst = 1.2f;			//s
		float aiGunPause = 1.6f;			//s between bursts
		float aiGunSpread = 0.10f;			//radians at the start of a burst
		float aiGunProjectileSpeed = 9000.0f;//game units/s assumed for the lead
		float aiMissileRange = 6500.0f;
		float aiMissileMinRange = 1500.0f;
		float shipMissileSpeed = 6000.0f;	//game units per second every ship missile launches at, 0 keeps the projectile's own
		float airMissileHit = 450.0f;		//hull damage a guided missile deals an aircraft it strikes, on top of the blast
		float aiBreakRange = 1500.0f;		//nose-on inside this range and the ai breaks off
		float aiRetreatDamage = 0.35f;		//hull share lost before the ai climbs away
		float aiGunneryDamage = 0.4f; //share of its own damage an ai round deals the player's hull
		UInt32 aiAircraftMax = 2; //ai aircraft aloft at once, retreating ones included
		UInt32 groupSpawnsPerFrame = 1; //riders of an encounter group placed a frame, 0 places the whole group at once
		PopulationRules::Tunables population; //[Encounters] night, repeat, group caps and the ai driver reserve
		float aiFireInterval = 0; //s between ai shots from this vehicle's gun, 0 picks 4 for a turret and 0.15 otherwise
		char chaseDriverRef[64] = "";		//editor id: npc base spawns, actor ref seats
		char aiTestRoute[32] = "recorded";
		char aiDriverRef[64] = "XFollowerRef";	//editor id of the npc seated as driver
		UInt32 aiDriverIdle = 0x00003BCB;	//ChairDynamicIdle, the same kf the player body uses
		bool aiDriverSitState = false;		//engine sit-state 3, may double-blend a slump
		bool aiDriverClearHeadTrack = true;	//null the head-track slots while seated
		bool mountClearHeadTrack = true;	//a ridden horse never head-tracks, the neck stays with the clip
		bool mountFromRight = false;		//play the pack's right side mount take instead of the left
		bool driverDeathEndsRide = true;	//a lost driver ends the ride, the car careens on
		float seatBodyClearSeconds = 1.5f; //a dead rider still touching the hull after this is moved beside it
		bool npcPassengers = true; //npcs seated as real bodies in ai-driven open cabs, off turns the path off
		//kick propulsion for rigid decks, dynamics/DeckDynamics.h owns the longitudinal
		UInt32 deckPropulsion = 0;
		UInt32 deckAnimPack = 0;	//full-body kf state machine replaces the procedural rider
		UInt32 bicycleAnimPack = 0;	//cyclist kf state machine drives the body, ik keeps limbs on the bike
		float bicycleAnimYaw = 0;	//degrees, the pack clips carry their own facing, this only trims
		float bicycleAnimZ = 14.0f;	//saddle 68, pack pelvis 68 over a root seated at -8, so 14 lands it
		float bicycleAnimLean = 0;	//degrees about the seat side axis, positive sits the pack torso up
		UInt32 bicycleClavicleReach = 1;	//shoulders roll toward grips beyond arm reach
		float bicycleAnimHeadUp = 0;	//degrees the neck and head come back from the pack's tuck, split between them
		UInt32 bicycleWristGrips = 0; //grip sockets are wrists carrying the hand's rotation, as the motorcycle's are
		UInt32 bicycleBarPosture = 0; //the chest squares to the bars, both collar bones share the reach, the elbows fold on their hinge
		bool bicycleGroundFit = false; //the drawn bike pitches and lifts so a tyre its springs have sunk stands on the ground
		bool stokerCrank = false; //a second crank, StokerCrank, turns with the rider's
		float stokerAnimLean = 0; //degrees the pedalling passenger's torso folds forward from its clip toward the stoker grips
		float bicycleStandRise = 0;	//above 0 the pack rider stands to ride, lifted this far off the seat height while moving
		float bicycleStandForward = 0;	//and this far ahead of the seat, over the cranks
		UInt32 deckAnimCarveLean = 1;	//procedural lateral-g lean layered over the pack
		float deckAnimZOff = 0;		//pack seat trim, game units
		float deckAnimCalm = 1.0f; //scales how far the pack's upper body is drawn back to the riding stance, 0 plays the clips as made
		float deckPushRate = 1.0f; //playback rate of the pack's push clip, its stroke lasts as much longer
		float deckSwitchTurn = 1.0f; //share of the turn that brings a rider riding switch to face down the travel, 0 keeps the clip's facing
		float deckAnimFwdOff = 0;
		float riddenMass = 95.0f;
		float kickForce = 620.0f;
		float kickTopSpeed = 11.0f;
		float kickReverseSpeed = 2.0f; //m/s a backward push reaches from a standstill
		float kickDriveTime = 0.30f;
		float kickCadence = 0.85f;
		float kickSprintScale = 1.6f;
		float deckDrag = 0.46f;
		float deckRollingHard = 12.0f;
		float deckRollingSoft = 60.0f;
		float deckBrake = 320.0f;
		float steadySpreadMult = 0.6f;		//weapon spread scale while the aim button is held
		UInt32 keySpawn = 0x58;	//F12 debug spawn
		UInt32 keyHorn = 19;
		bool hornNpcReactions = true;
		float hornNpcReactionRadius = 2000.0f;
		float hornNpcReactionCooldown = 8.0f;
		UInt32 keyWeaponToggle = 34;	//G, drive-by drawn mode toggle
		UInt32 keyLights = 38;
		bool autoHeadlights = true;
		UInt32 keyRadioToggle = 36;
		UInt32 keyRadioNext = 37;
		UInt32 keyLookBack = 46;
		float seat1stFwd = 50.0f;
		float seat1stZ = 100.0f;
		float seat1stCameraZOffset = 0;
		//driver periscope in model space and gunner sight in gun space, a zero point means none
		float periscopeX = 0, periscopeY = 0, periscopeZ = 0;
		float periscopeArc = 35.0f, periscopeUp = 10.0f, periscopeDown = 20.0f;
		float gunSightX = 0, gunSightY = 0, gunSightZ = 0;
		UInt32 debugSpawnRefID = 0;			//persistent ref moved to the player on spawn key
		char promptText[32] = "Drive";
		char rideClass[48] = "";
		char trafficGroup[32] = "";
		UInt32 routeClass = 0;
		bool monsterTruck = false;
		bool nativeTyreCollision = false;
		char tagline[160] = "";
		//per-vehicle drivetrain and presentation values, overridable per [VehicleN]
		UInt32 gears = 2;
		UInt32 directDrive = 0;
		float finalDrive = 3.55f;
		float gearRatio[DrivingDynamics::kMaxGears] = { 6.8f, 4.2f, 2.8f, 2.1f, 1.6f, 1.3f };
		float reverseRatio = 7.2f;
		float engineIdleRPM = 800.0f;
		float engineRedlineRPM = 6300.0f;
		float shiftUpLightRPM = 3600.0f;
		float shiftUpFullRPM = 5700.0f;
		float shiftDownRPM = 2400.0f;
		float shiftUpTime = 0.30f;
		float shiftDownTime = 0.20f;
		float shiftCooldown = 0.30f;
		float limiterShiftDwell = 0.20f;
		float reverseGovernorGain = 5.0f;
		float power = 0.63f;				//accel authority, force = (gearTop-v)*power/ratio^2
		float boostPower = 4.0f;
		UInt32 boostOn = 0;
		float boostRatioCap = 1.5f;		//highest multiple of the top speed a boost reaches
		float boostDrain = 18.0f;		//charge per second while boosting, of 100
		float boostRecharge = 6.0f;		//charge per second at rest
		float boostResume = 15.0f;		//charge a spent boost needs before it engages again
		float boostFov = 0;				//degrees the view widens while boosting
		float boostShake = 0;			//camera kick on engage
		float boostBlur = 0;			//screen radial blur strength while boosting
		UInt32 flightHud = 1;
		UInt32 nodeWheels = 0;
		UInt32 animatedDoors = 0;
		UInt32 doorLeftLow = 0;
		UInt32 doorRightLow = 0;
		float doorHealth = 45.0f;
		UInt32 creatureAnims = 1;
		UInt32 livingMount = 0;
		UInt32 horseAppearance = 0;
		UInt32 horseTacklessDefault = 0;
		UInt32 mountRiderAnim = 0;
		bool mountContinuousCanter = false;
		bool mountLife = false;
		bool mountRiderInertia = false;
		//a ghoul mount takes no fright
		bool mountGhoul = false;
		char mountVoice[96] = "Data\\Sound\\fx\\drivables\\hap_horse\\";
		//voice cues play the creature's own sound slots, no horse recording
		bool mountOwnVoice = false;
		char mountNoun[24] = "horse";
		//the horn key plays this clip from the meshes root in place of the horse's kicks, a blow lands at fMountHornStrikeAt unless it is 0
		char mountHornClip[128] = "";
		float mountHornSeconds = 0;
		float mountHornStrikeAt = 0;
		bool mountHornStrikeFront = true;
		//the horn key plays this clip above a walk and the mount keeps its stride, the gait takes the body back after fMountHornRunSeconds
		char mountHornRunClip[128] = "";
		float mountHornRunSeconds = 0;
		float mountHornRunStrikeAt = 0;
		char mountHornLabel[24] = "";
		UInt32 mountSlopeAlignment = 0;
		char mountNode[32] = "Saddle";
		float mountVisualYaw = 0;
		float mountRiderYaw = 0;
		//where the rider's feet stand beside and below the saddle bone
		float mountStandSide = 37.0f;
		float mountStandDown = 106.0f;
		//where a bound body rides behind the saddle: back and up from the pelvis bone along the hindquarters' own axes
		static constexpr float kMountStowBack = 6.0f;
		static constexpr float kMountStowUp = 9.5f;
		float mountStowBack = kMountStowBack;
		float mountStowUp = kMountStowUp;
		//kg of itself a mount throws into a hull it sprints at, a mount without it pulls up
		float mountRamMass = 0;
		bool mountLowSeat = false;
		float mountRiderTilt = 1.0f;
		float mountAccel = 220.0f;
		float mountTurnRate = 75.0f;
		float mountRunAnimSpeed = 0;
		float mountRunThreshold = 0;
		float mountSprintAnimSpeed = 0;
		float mountSprintThreshold = 0;
		float mountCanterAnimSpeed = 0;
		float mountCanterThreshold = 0;
		float mountGallopAnimSpeed = 0;	//gallop clip root speed, zero leaves the canter running to the sprint
		float mountGallopThreshold = 0;
		float mountPivotRate = 0;
		float mountTurnAttack = 0.8f;		//seconds for the yaw rate to reach the steer command
		float mountTurnRelease = 0.5f;		//seconds for it to fade when the steer lets go
		float mountGallopTurnScale = 0.55f;	//turn rate at top speed as a fraction of the walk rate
		float mountTurnClipEnter = 0.5f;	//share of the turn rate where the curve clips switch in
		float mountTurnClipExit = 0.3f;		//they let go below this, the canter bend's dead zone
		UInt32 mountStamina = 1;
		float mountStaminaDrainLow = 0.02f;
		float mountStaminaDrainHigh = 0.08f;
		float mountStaminaRegenIdle = 0.06f;
		float mountStaminaRegenMoving = 0.03f;
		float mountStaminaRegenDelay = 1.5f;
		float mountStaminaResume = 0.25f;
		bool mountRiderPhaseCarry = true;	//a rider gait clip starts at the horse's stride phase
		bool mountViewSteer = true;		//steer relative to mouse or right-stick view
		float mountViewSteerCone = 35.0f;	//degrees of view error for a full steer
		bool mountTransitions = true;		//first and last stride clips and the 135 and 180 degree turns
		bool mountFallClips = true;		//fall loop in the air and a landing clip from height
		float mountMeleeReachMult = 1.5f;	//saddle height stretches the swing
		float mountKickDamage = 30.0f;		//health a horse kick takes on top of the rider's unarmed hit
		float mountSwimSpeed = 120.0f;		//units per second a swimming horse makes
		bool mountBlockedResponse = false;
		float mountBlockedSeconds = 0.25f;
		float mountBlockedCooldown = 2.0f;
		bool mountSurfaceJumpSounds = false;
		bool mountSwimSprint = false;
		float mountSwimSprintMult = 1.5f;
		float mountSwimStaminaDrain = 0.03f;
		bool mountMeleeBuffer = false;
		bool mountRearJump = false;
		float mountRearJumpHeightMult = 1.6f;
		float mountMeleeCone = 45.0f;		//half angle around the aim
		UInt32 bicycle = 0;
		UInt32 motorcycle = 0;
		SInt32 headlamps = -1; //lamps the model carries, -1 takes two for a car and one for a motorcycle
		UInt32 balanceSteering = 0;
		float balanceSpeed = 5.0f;	//speed where full balance control arrives, m/s
		float balanceFloor = 1.5f;	//speed where balance control begins, kickturns want low
		float dabEnterSpeed = 0; //m/s, a slow turn puts the inside foot down below this, 0 keeps both feet on the pegs
		float dabExitSpeed = 0; //m/s, the planted foot lifts above this
		float dabPivot = 0; //0..1, a planted foot opens the crawl steering lock toward SteerMax
		float dabFootOut = 16.0f; //units the planted foot lands out from the hip
		float dabLegOutSpeed = 0; //m/s, a committed corner throws the inside leg out below this, 0 disables
		float dabGrip = 0; //lateral g share the leg out adds to the steering envelope
		UInt32 hotPipe = 0; //the exhaust header glows after a hard run and ticks as it cools
		float hotPipeHeatTime = 12.0f; //s at full load for the header to reach full glow
		UInt32 kickstart = 0; //a bike's first start in the session is a kick stroke on the first throttle
		float kickstartStall = 0.4f; //s of throttle against the brake at a standstill before the engine dies, 0 never stalls
		UInt32 paddleReverse = 0; //no reverse gear, the rider backs the bike up on both feet
		float paddleSpeed = 1.2f; //m/s walking pace the feet can push the bike back at
		float paddleAccel = 1.6f; //m/s^2 the push from the feet
		float roost = 0; //scale of the clods and dust a spinning rear tyre throws on loose ground, 0 none
		UInt32 whip = 0; //the bars throw the tail out in the air, a crooked landing shakes them
		UInt32 humanPowered = 0;
		UInt32 noPowerArmor = 0;	//power armour riders are refused
		float loadFree = 0;		//pounds carried with no effect
		float maxRiderLoad = 0;	//pounds that refuse the ride, 0 never
		float loadSpeedLoss = 0;	//top speed lost just under the lockout
		float loadHandlingLoss = 0;	//acceleration and steering lost just under the lockout
		float cartFree = 0;		//gross pounds of a drawn cart a mount pulls at full speed
		float cartStall = 0;	//gross pounds a mount cannot move, speed falls linearly to it, 0 never
		float driveLegs = 0, driveArms = 0, steerArms = 0, mountLegs = 0;
		UInt32 openCab = 0;
		UInt32 differentialSteering = 0;
		UInt32 hasRadio = 0;
		UInt32 repulsor = 0;	//the horn key fires a knockdown pulse instead
		float repulsorRadius = 600.0f;
		float repulsorForce = 14.0f;
		float repulsorCooldown = 4.0f;
		UInt32 siren = 0;	//the horn key toggles the roof beacons and siren loop instead
		UInt32 riderProxy = 0;
		UInt32 riderViewModel = 1;
		UInt32 steadyRider = 2; //the bicycle-type rider stands on the steadied frame, not the deck's own. 2 follows its ride class
		UInt32 steadyCamera = 2; //the chase camera follows the steadied frame and its travel line. 2 follows its ride class
		UInt32 steadyRiderRides = 0, steadyCameraRides = 0; //[Camera] lists of the ride classes a profile set to 2 follows, a bit per ride
		UInt32 camMountBehind = 0; //the ride's camera starts behind it at its rest pitch, not on the look the player mounted with
		UInt32 camExitKeepsLook = 0; //leaving the ride keeps its camera's heading, levelled, not the look saved at the mount
		UInt32 rigidDeck = 0;
		UInt32 hopper = 0;
		float bodyRestitution = 0;	//authored bounce, engine multiplies both bodies
		float idleRock = 0;	//stationary balance rock amplitude, radians
		float speedWobble = 0;	//visual sway that grows with speed, radians
		float hopVelocity = 5.0f;
		float hopCooldown = 0.18f;
		float hopYawRate = 0.9f;
		float hopYawAccel = 3.0f;
		float hopGravityScale = 1.0f;
		float hopLaunchGain = 0.6f;
		float hopGroundFriction = 25.0f;
		float hopTouchdownGrip = 0.35f;
		UInt32 hoverBike = 0;
		UInt32 boat = 0;
		UInt32 fixedWing = 0;
		UInt32 standingRider = 0;	//exposed rider stands at the driver seat in the default idle
		UInt32 bodyIdleLeftLow = 0, bodyIdleRightLow = 0;	//steer-pull variants of the body idle
		UInt32 driverSeatSet = 0;
		float driverSeatFwd = 0, driverSeatSide = 0, driverSeatZ = 0;
		UInt32 rotorcraftPresentation = 0;
		float hoverBankScale = 1.0f;	//flight lean: coordinated-turn bank multiplier
		float hoverBankCap = 45.0f;	//deg, reached from 600 units above hover height
		float hoverPitchScale = 1.0f;	//nose-down under acceleration multiplier
		float hoverWobble = 0;	//rad of hover sway aloft, fading with speed
		UInt32 vtol = 0;	//aircraft class without rotors: altitude flight, aircraft hud, ai, weapons, gear
		UInt32 balloon = 0; //a vtol lifted by envelope heat: the balloon model owns the shell velocity
		BalloonDynamics::Params balloonParams;
		UInt32 hangGlider = 0; //a weight-shift vtol soaring on airspeed and desert thermals
		GliderDynamics::Params gliderParams;
		UInt32 thermalSight = 0;	//a tap of the ready control toggles the thermal view
		UInt32 tractorBeam = 0;	//the horn control holds a lifting beam under the hull
		float tractorBeamRadius = 260.0f;
		float tractorBeamReach = 1600.0f;
		float tractorBeamHang = 4.0f;	//s carried under the hull before the pull aboard
		float tractorBeamMaxSpeed = 6.0f;	//m/s, the beam only opens below this and holds station while out
		float tractorBeamHoldAuthority = 0.2f;	//stick authority left while the beam holds station
		float tractorBeamViewBack = 560.0f;	//beam view: camera behind and above the hull, look point below it
		float tractorBeamViewHeight = 420.0f;
		float tractorBeamViewDrop = 220.0f;
		float tractorBeamViewPitchGain = 0.35f;	//how much of the look pitch tilts the beam view
		float hoverHeight = 32.0f;
		float hoverHopHangTime = .65f;
		float hoverObstacleSpeed = .75f;
		float hoverDodgeDistance = HoverBikeDodge::kDefaultDistance;
		float hoverDodgeCooldown = HoverBikeDodge::kDefaultCooldown;
		float ascendMax = 500.0f;
		UInt32 ascendHold = 0;
		UInt32 parachuteSupply = 0;
		UInt32 flightAvoidance = 1;	//0 = fly by pilot authority alone, crash into things
		SInt32 flightSupportChild = -1; //list shape child the ground is measured under, -1 the whole hull
		float crashDetonateSpeed = 0;	//m/s of impact that detonates the hull, 0 = never
		float hoverSpring = 45.0f;
		float hoverDamping = 13.0f;
		float hoverBobAmplitude = 1.5f;
		float hoverBobFrequency = 1.2f;
		float hoverLateralDamping = 1.5f;
		float hoverYawRateLow = 68.0f;
		float hoverYawRateHigh = 34.0f;
		float hoverYawFadeSpeed = 18.0f;
		float hoverYawResponse = 5.0f;
		UInt32 hoverFlightShadow = 1;
		UInt32 hoverRigidFlight = 0;
		//one persistent visible hull is the whole vehicle, the creature is an
		//invisible session anchor and nothing ever swaps
		UInt32 oneBody = 0;
		UInt32 rolloverSupportHull = 0;
		UInt32 riderIdleLow = 0x000AE7;
		UInt32 bodyIdleLow = 0x000AE8;
		UInt32 driverIdleLow = 0;
		UInt32 driverIdleLeftLow = 0, driverIdleRightLow = 0;
		float helmTurn = 0; //degrees the BoatHelm node turns with each steer pose
		float crankRatio = 0.40f;
		float riderFwdOffset = -17.0f;
		float riderSideOffset = 0;
		float riderZOffset = -45.0f;
		float fuelCap = 60.0f;
		float fuelBase = 3.174f;
		UInt32 fuelOn = 1;
		UInt32 fuelCells = 0;
		UInt32 reactorCoolant = 0;
		UInt32 flamerFuel = 0; //the tank holds flamer fuel rounds, fuelBase is the pilot light's rounds per minute
		float ramDPS = 50.0f;
		//vehicle dynamics and carrier geometry; lengths are game units, velocities m/s
		float mass = 1500.0f;
		float dynamicsFrontDistance = 120.0f;
		float dynamicsRearDistance = 90.0f;
		float dynamicsHalfTrack = 70.0f;
		float suspensionHalfTrackF = -1.0f;
		float suspensionHalfTrackR = -1.0f;
		float dynamicsCGHeight = 42.0f;
		float dynamicsInertiaScale = 1.45f;
		float suspensionLoadBlend = 0.20f;
		UInt32 conservePartialTireLoad = 0;
		UInt32 partialSupportRecovery = 0;
		float engineTorque = 0;
		float engineInertia = 0; //kg m^2, zero uses the engine estimate
		float brakeTorque = 0;
		float handbrakeLock = 0;			//handbrake as a share of the torque that locks the rear axle at rest, 0 keeps the default
		float coastBrakeSpeed = 0;
		float coastBrakeGain = 0;
		float maxForceX = 12.0f;
		float maxForceY = 15.5f;
		float rackInputRate = 42.48f;
		float rackCenterRate = 83.78f;
		float steerLateralG = 0.72f;
		float steerHighSpeedG = 0.85f;
		float steerBlendStart = 8.0f;
		float steerBlendEnd = 25.0f;
		float steerHighSpeedRate = 0.22f;
		float steerMax = 24.0f;
		float steerMin = 1.5f;
		float riderBalanceLimitG = 0;
		float riderBalanceHoldTime = 0.30f;
		float riderBalanceMinSpeed = 3.0f;
		float differentialYawRateLow = 66.0f;
		float differentialYawRateHigh = 28.0f;
		float differentialYawFadeSpeed = 8.0f;
		float differentialYawResponse = 3.5f;
		float differentialYawAcceleration = 85.0f;
		float camYawFollowRate = 4.0f;
		float chassisPitchFrequency = 2.663f;
		float chassisPitchDamping = 0.117f;
		float chassisPitchBumpScale = 1.0f;
		float rideFrequencyHz = 0;
		float rideDampingRatio = 0.32f;
		float sprungLoadAuthority = 0.35f;
		float rollCentreDrop = 0.30f;
		bool tractionControl = false;	//slip governor for car and single-track drives, motorcycles use the preset rider assist
		bool allWheelDrive = false;
		float kYung = 3.5f;
		float carWidth = 3.65f;
		float carHeight = 16.0f;
		float ampRoll = 11.3f;
		float ampPitch = 5.0f;
		float wheelRadF = 30.5f;
		float wheelRadR = 34.5f;
		float wheelHalfWidthF = 0;
		float wheelHalfWidthR = 0;
		float wheelPresentationCap = 12.0f;
		float restLenF = 37.7f;
		float restLenR = 37.7f;
		float travelF = 14.0f;
		float travelR = 14.0f;
		float springCompressionF = -1.0f;
		float springCompressionR = -1.0f;
		float springDroopF = -1.0f;
		float springDroopR = -1.0f;
		float stiffF = 4300.0f;
		float stiffR = 4300.0f;
		float dampF = 300.0f;
		float dampR = 300.0f;
		float wheelUpF = -19.8f;
		float wheelUpR = -19.8f;
		float wheelTravelUpF = 14.0f;
		float wheelTravelUpR = 14.0f;
		float wheelTravelDownF = -1.0f;
		float wheelTravelDownR = -1.0f;
		float wheelBumpStartF = -1.0f;
		float wheelBumpStartR = -1.0f;
		float overshoot = 45.0f;
		float lagHorizontal = 0.25f;
		float lagVertical = 1.0f;
		float camVelMin = 8.6f;
		float camVelMax = 14.4f;
		float camDistMin = 475.0f;
		float camDistFar = 0; //an aircraft's boom in its far view, one boom unless longer than camDistMin
		float camOffsetZ = -50.0f;
		float probeFwdX = 70.0f, probeFwdZ = 58.0f;
		float probeRearX = -30.0f, probeRearZ = 55.0f;
		float probeRear2X = -30.0f;
		float probeHalfWidth = 35.0f;
		float probeHeight = 45.0f;
		float probeDepthTolerance = 42.0f;
		float rigDrop = 0;					//fallback only, the real drop is measured from the wheel nodes
		float baseRest = -999.0f;			//fBaseRest, pins the Base bounce channel rest, unset = capture live
		float extraGravity = 200.0f;		//units/s^2 added while airborne, the mass feel knob
		float camPullback = 0.2f;			//camera distance gain at speed, 0 disables
		float roadFollow = 1.35f;
		float roadGapTime = 0.22f;
		float roadGapMax = 3.0f;
		float railWheelJiggle = 25.6f;
		float railSleeperSpacing = 128.0f;
		float railBodyJiggle = 0.12f;
		float railTickVolume = 1.0f;		//sleeper clack volume, 0 silent
		float tireLoadSensitivity = 0.82f;
		float tireCornerStiffnessF = 60000.0f;
		float tireCornerStiffnessR = 65000.0f;
		float diffLock = 0.68f;
		float clutchEngage = 5.0f;
		float shiftClutchTorque = 0.5f; //rated torques an upshift's clutch adds to the engine's drive while the revs fall
		float shiftClutchRelease = 0.2f; //share of a shift the clutch takes to let go of the old gear before the revs move
		float tripMinSpeed = 18.0f;
		float tripThreshold = 0.92f;
		float wallFriction = 0.45f;
		float wallSpeedRetain = 0;
		float rolloverRecoveryChance = 0.72f;
		float rolloverRecoveryDelay = 1.35f;
		float idleBase = 0, lowBase = -6.8f, highBase = -5.0f, roadBase = -10.2f;
		float windBase = 0, skidBase = 0;
		UInt32 hulkLow = 0x000ADC;
		UInt32 liveryLows[4] = {};		//alternate texture containers that share this profile
		UInt32 liveryCount = 0;
		UInt32 proxyLow = 0;			//collision-only dynamic hull for havok drive
		UInt32 parkedProxyLow = 0;		//optional full-envelope hull used only while parked
		UInt32 gearCollisionLow = 0;	//static collision stood in for the gear while parked
		float proxyMaxLinearVelocity = 0;	//authored havok limit, 0 leaves custom proxy assets untouched
		UInt32 havokDrive = 0;
		UInt32 parkedHull = 0;
		UInt32 parkedPoseRestore = 1;	//0 observes displacement without correcting or adopting it
		UInt32 canonicalParked = 0;	//canonical parked-pose lifecycle development switch
		UInt32 autoProxyRespawn = 0;	//replace a driven body that will not gain speed under demand
		float hkLeverScale = 1.0f;		//suspension torque calibration
		float hkPitchTrim = 0;			//degrees, positive lifts the nose via preload shift
		float hkTravelGain = 1.6f;		//visible wheel travel amplification, physics untouched
		UInt32 hkTravelFromWheelUp = 0;	//apply travel around the authored wheel floor
		float hkHeaveGain = 2.2f;		//visible body heave amplification, physics untouched
		float hkRoughness = 1.0f;		//flat-cruise micro-texture, surface and speed scaled
		float hkSuspCapG = 4.0f;		//per-corner suspension impulse ceiling at speed
		UInt32 rollingTyreSupport = 0;
		UInt32 compliantSuspension = 0;
		UInt32 supportRide = 0;			//springs and tyres stand on the surface under the body, any way up
		float supportSteepTravel = 0;	//compression the bump stop allows on steep support, 0 keeps full travel
		float hkSuspAngularAccel = 0;	//suspension roll/pitch acceleration ceiling, degrees/s^2
		float hkSuspAngularSpeed = 0;	//suspension-driven roll/pitch speed ceiling, degrees/s
		float hkGroundKickMaxDelta = 1.75f;	//m/s gained in one supported ground-contact frame
		float hkGroundKickMaxUpSpeed = 2.25f;	//m/s above the measured rising-road carrier
		UInt32 hkPatchSamples = 3; //ground rays per wheel, 1 is a single point probe
		float hkPatchFraction = 0.35f;	//contact patch half length as a fraction of wheel radius
		UInt32 suspensionRenderShadow = 0;
		UInt32 suspensionContactAuthority = 0;
		UInt32 suspensionBumpStop = 0;
		UInt32 suspensionCoupledBody = 0;
		UInt32 suspensionWrenchLimit = 0;
		UInt32 hkBipedContacts = 1;		//ContactFilter::Mode for hull vs actor colliders
		UInt32 weaponLow = 0;
		UInt32 missileLow = 0;
		UInt32 flamerLow = 0;
		UInt32 nukeBay = 0;				//q drops a mini-nuke from the belly
		UInt32 nukeCapacity = 0;
		UInt32 weaponTier = 2;				//upgrade tier that arms the weapon
		UInt32 tracked = 0;					//skid-steered running gear, belts and wheels on the Trk bones
		float trackBeltThickness = 0; //link centre to the belt's running face, measured on the drawn belt
		bool requireCompanionGunner = false;
		UInt32 turret = 0;					//Turret and Gun bones aim the mounted weapon at the crosshair
		float turretYawMax = 180.0f;		//deg either side of forward, 180 permits full rotation
		float turretYawRate = 24.0f;		//deg/s
		float gunPitchRate = 12.0f;			//deg/s
		float gunElevationMax = 20.0f;		//deg above the turret ring
		float gunDepressionMax = 10.0f;		//deg below it
		float turretReloadTime = 4.0f;		//s between main gun rounds
		UInt32 camHeadingFollow = 1;		//the chase camera turns with the hull, off when a turret follows the camera
		float camRecentreDelay = 2.0f;		//s of idle look input before the view springs back behind
		float camRecentreRate = 1.5f;		//1/s, spring rate of the return
		float camRecentreMaxRate = 90.0f;	//deg/s
		float camRecentreSpeedMin = 35.0f;	//units/s, the return stops at or below it
		float camRecentreSpeedFull = 350.0f;	//units/s, full return rate at or above it
		float camOrbitLowBoom = 0.65f; //boom share at the low end of the orbit
		float camOrbitHighBoom = 1.1f; //boom share at the high end
		float camOrbitLowDrop = 35.0f; //units the camera sinks at the low end
		float camOrbitFloor = 30.0f; //units over the ground the camera never goes below, 0 off
		float camOrbitLowAngle = 35.0f; //deg below the pivot where the low shape is complete
		float camOrbitHighAngle = 65.0f; //deg above it where the high shape is complete
		float camOrbitTopAngle = 80.0f; //deg over the pivot, counted from behind, the orbit stops at short of passing over it, 0 off
		float camFrameGap = 200.0f; //units behind the hull's rear, 0 keeps the legacy camDistMin boom
		float camFrameSpeedGap = 100.0f; //units added by top speed, eased in
		float camFramePivotAbove = 30.0f; //units over the higher of the hull top and the rider's head
		float camFrameAimHeight = 0.5f; //share of the ride's height, bottom to the higher of top and head, the chase view looks at
		float camFrameTallFrom = 110.0f; //hull height past which the extra height adds to the gap
		float camFrameSize = 423.0f; //ride size the gaps are written for, smaller rides scale them down, the diagonal of hull length and height up to the rider's head
		float camFrameSizeFloor = 0.6f; //smallest share of the written gaps a small ride scales down to
		float camFrameGapNear = 140.0f; //units behind the hull's rear in the near chase view, camFrameGap is mid
		float camFrameGapFar = 280.0f; //and in the far chase view
		float camPitchNear = 2.6f; //deg the near view rests below level
		float camPitchMid = 2.6f;
		float camPitchFar = 7.0f;
		float padLookDeadzone = 0.15f;		//right stick share that counts as look input
		float padLookRelease = 0.10f;		//and the share it must fall below to stop counting
		float differentialRearCasterSpeed = 0;	//m/s, below it the rear contacts caster too and the hull pivots about its centre
		float tireLongitudinalStiffness = 0; //N per unit slip ratio at the reference load, 0 sizes the tyre for the vehicle's weight
		float wheelInertia = 0; //kg m2 per contact patch of spinning running gear, 0 sizes the wheel for the vehicle's weight
		float tireLowSpeedStiffness = 0; //N per m/s of slip at crawl, before the ratio law blends in, 0 sizes it for the weight
		UInt32 requireKey = 0;
		UInt32 keyLow = 0x000AE1;
		UInt32 keyIgnition = 47;			//v
		float jumpVelocity = 4.5f;	//native action-jump launch, m/s, height = v*v/2g
		float airGravity = 1.0f; //gravity's share a support ride falls at with its tyres off the surface
		UInt32 actionJump = 0;				//jump control hops the ride
		UInt32 actionWheelie = 0;			//action key rears the nose without an anim pack
		float wheelieMax = 0.384f;			//radians, fWheelieDeg in the ini
		float wheelieRiderPull = 0.80f;		//share of the weight moment the lean-back supplies at full throttle
		float stoppieRiderPush = 0.72f;
		float wheelieYank = 0.9f;			//rad/s handed to the pitch body when the lean-back starts
		UInt32 keyReset = 20;				//t, recover to nearby flat ground
		float recoveryCooldown = 3.0f;
		UInt32 dynamicsTrace = 0;
		float dynamicsTraceHz = 10.0f;
		bool brakeGlow = false;			//rotor glow map lit from brake heat
		float brakeGlowPreview = 0;		//hold every disc at this heat to look at the glow parked
		UInt32 tandemRear = 0;
	};

	inline bool IsPedalBike(const Config& c) { return c.humanPowered || (c.bicycle && !c.motorcycle); }
	inline bool IsMotorized(const Config& c) { return !c.livingMount && !IsPedalBike(c) && !c.hangGlider; }
	inline bool UsesHullWaterDamage(const Config& c)
	{
		return !c.livingMount;
	}
	inline float EffectiveDynamicsFrontDistance(const Config& c)
	{
		return c.dynamicsFrontDistance > 0 ? c.dynamicsFrontDistance : 120.0f;
	}
	inline float EffectiveDynamicsRearDistance(const Config& c)
	{
		return c.dynamicsRearDistance > 0 ? c.dynamicsRearDistance : 90.0f;
	}
	inline float EffectiveDynamicsHalfTrack(const Config& c, float fallback = 70.0f)
	{
		return c.dynamicsHalfTrack >= 0 ? c.dynamicsHalfTrack : fallback;
	}
	struct VehicleTorqueLimits
	{
		float minimum;
		float maximum;
	};
	inline VehicleTorqueLimits GetVehicleTorqueLimits(const Config& c)
	{
		if (IsPedalBike(c)) return { 1.0f, c.directDrive ? 300.0f : 80.0f };
		//add-on road profiles author their own engine size; keep the legacy fleet floor
		if ((c.qualifiedForms || c.industrialMachine) && !c.bicycle && !c.tracked && !c.monsterTruck)
			return { 1.0f, 1000.0f };
		//heavy tracks and monster tyres need more wheel torque than the road-car ceiling
		return c.bicycle ? VehicleTorqueLimits{ 25.0f, 180.0f }
			: (c.tracked || c.monsterTruck) ? VehicleTorqueLimits{ 110.0f, 4000.0f }
			: VehicleTorqueLimits{ 110.0f, 1000.0f };
	}
	//a livery is the same vehicle under another base form, its id lives in the profile's mod
	inline UInt32 ProfileFormID(const Config& c, UInt32 profileForm, UInt32 configured)
	{
		return !configured ? 0 : c.qualifiedForms ? configured
			: (profileForm & 0xFF000000) | configured;
	}
	inline bool IsLiveryOf(const Config& c, UInt32 profileForm, UInt32 form)
	{
		for (UInt32 i = 0; i < c.liveryCount; i++)
			if (ProfileFormID(c, profileForm, c.liveryLows[i]) == form) return true;
		return false;
	}
	inline bool HasExposedRider(const Config& c) { return c.livingMount || c.bicycle || c.humanPowered || c.hoverBike || c.standingRider; }
	inline bool HasExposedOccupants(const Config& c) { return c.openCab || HasExposedRider(c); }
	//an open cab holds its visible driver in the seat as an exposed rider does, a boat parks its driver over the deck
	inline bool SeatsOpenCabDriver(const Config& c) { return c.openCab && !c.boat && !HasExposedRider(c); }
	//the player rides as the live combat target, native combat skips a player with movement disabled (0x8A04B2)
	//so the ride captures its input instead
	inline bool CapturesRideInput(const Config& c) { return HasExposedRider(c) || SeatsOpenCabDriver(c); }
	//a standing driver rides an exposed seat on a motorised rig that keeps the rig's boot, dash and lamps
	inline bool HasCarStorage(const Config& c) { return !HasExposedRider(c) || c.standingRider; }
	inline bool HasRoadDashboard(const Config& c) { return HasCarStorage(c) || c.motorcycle; }
	inline bool RollSoundEnabled(const Config& c) { return c.sndRoll && c.sndRollCap; }
	inline bool PitchSoundEnabled(const Config& c) { return c.sndPitch && c.sndPitchCap; }
	inline bool IdleSoundEnabled(const Config& c) { return c.sndIdle && c.sndIdleCap; }
	inline UInt32 Headlamps(const Config& c)
	{
		if (c.headlamps >= 0) return c.headlamps < 2 ? c.headlamps : 2;
		if (!IsMotorized(c)) return 0;
		if (c.motorcycle) return 1;
		return HasCarStorage(c) ? 2 : 0;
	}
	inline bool HasHeadlights(const Config& c) { return Headlamps(c) > 0; }
	inline bool RightsOnEntry(const Config& c) { return c.havokDrive && !c.livingMount; }
	inline bool UsesRiderAirEnvelope(const Config& c)
	{
		return c.oneBody && HasExposedRider(c) && !c.motorcycle && !c.hoverBike;
	}
	inline bool AllowsJumpSlowmo(const Config& c) { return !c.hopper && !c.boat && !c.fixedWing; }
	inline bool AllowsFatalFallDamage(const Config& c) { return !c.hopper && !c.fixedWing; }
	inline bool UsesTyreContact(const Config& c) { return !c.hopper && !c.hoverBike && !c.boat && !c.fixedWing; }
	//road cars, whose model origin sits on the ground under the unloaded wheels
	inline bool UsesAuthoredComHeight(const Config& c)
	{
		return c.havokDrive && UsesTyreContact(c) && !HasExposedRider(c) && !c.motorcycle
			&& !c.differentialSteering && !c.ascendHold && !c.rotorcraftPresentation
			&& c.dynamicsCGHeight > 5.0f;
	}
	inline bool UsesWheelWidthGuard(const Config& c)
	{
		return c.nodeWheels && !c.bicycle && !c.motorcycle && !c.humanPowered
			&& !c.differentialSteering && !c.hopper && !c.hoverBike
			&& !c.hoverRigidFlight && c.wheelHalfWidthF > 0 && c.wheelHalfWidthR > 0
			&& c.wheelHalfWidthF <= c.wheelRadF && c.wheelHalfWidthR <= c.wheelRadR;
	}
	inline float FlatStanceLimit(const Config& c)
	{
		return FlatTyre::StanceLimit(c.flatClearanceShare, c.hullClearance);
	}
	inline bool UsesSuspensionContactAuthority(const Config& c)
	{
		return c.suspensionContactAuthority == 1 && c.suspensionRenderShadow == 1
			&& c.havokDrive == 1 && c.oneBody == 1 && UsesWheelWidthGuard(c)
			&& c.suspensionWrenchLimit == 1
			&& c.hkSuspAngularAccel > 0 && c.hkSuspAngularSpeed > 0
			&& c.restLenF > 0 && c.restLenR > 0
			&& c.springCompressionF >= 0 && c.springCompressionR >= 0
			&& c.springDroopF >= 0 && c.springDroopR >= 0
			&& c.wheelTravelUpF >= 0 && c.wheelTravelUpR >= 0
			&& c.wheelTravelDownF >= 0 && c.wheelTravelDownR >= 0;
	}
	inline bool UsesPartialTireLoadConservation(const Config& c)
	{
		return c.conservePartialTireLoad == 1 && UsesSuspensionContactAuthority(c);
	}
	inline bool UsesPartialSupportRecovery(const Config& c)
	{
		return c.partialSupportRecovery == 1 && UsesPartialTireLoadConservation(c);
	}
	inline bool UsesSuspensionBumpStop(const Config& c)
	{
		return c.suspensionBumpStop == 1 && UsesSuspensionContactAuthority(c)
			&& c.wheelBumpStartF >= 0 && c.wheelBumpStartR >= 0
			&& c.wheelBumpStartF <= c.wheelTravelUpF
			&& c.wheelBumpStartR <= c.wheelTravelUpR
			&& c.springCompressionF >= c.wheelTravelUpF
			&& c.springCompressionR >= c.wheelTravelUpR
			&& c.springCompressionF > c.wheelBumpStartF
			&& c.springCompressionR > c.wheelBumpStartR;
	}
	inline bool UsesSuspensionCoupledBody(const Config& c)
	{
		return c.suspensionCoupledBody == 1 && UsesSuspensionBumpStop(c);
	}
	inline bool UsesCoupledRideDatum(const Config& c)
	{
		return c.bicycle || c.rigidDeck || c.tandemRear
			|| (c.oneBody && c.havokDrive);
	}
	inline bool UsesTyreSurfaceFx(const Config& c) { return UsesTyreContact(c) && (!HasExposedRider(c) || c.motorcycle); }
	inline bool AllowsSyntheticRollover(const Config& c) { return !c.hoverBike && !c.boat && !c.fixedWing; }
	inline bool UsesSelfRightingAttitude(const Config& c) { return c.hopper || c.hoverBike; }
	inline bool UsesStabilizedAttitude(const Config& c) { return c.hoverBike != 0; }
	inline bool UsesRotorcraftPresentation(const Config& c)
	{
		return c.hoverBike == 1 && c.hoverRigidFlight == 1
			&& c.rotorcraftPresentation == 1;
	}
	//rotors are one way to lift an aircraft that flies the rigid hover shell to altitude
	inline bool IsVtolAircraft(const Config& c)
	{
		return c.hoverBike == 1 && c.hoverRigidFlight == 1
			&& (c.rotorcraftPresentation == 1 || c.vtol == 1);
	}
	//an aircraft cabin encloses its crew even though the flight model is the hover bike's
	inline bool HasEnclosedCabin(const Config& c) { return IsVtolAircraft(c) && !c.openCab; }
	//a closed cab, its seated driver's hits land on the hull
	inline bool SealsCabDriver(const Config& c)
	{
		return (!HasExposedOccupants(c) || HasEnclosedCabin(c)) && !HasExposedRider(c) && !c.livingMount;
	}
	inline bool UsesHoverBikeThrusters(const Config& c)
	{
		return c.hoverBike && c.motorcycle && !c.rotorcraftPresentation && !c.vtol && !c.fixedWing;
	}
	inline bool IsBalloon(const Config& c) { return c.balloon == 1 && IsVtolAircraft(c); }
	inline bool IsHangGlider(const Config& c) { return c.hangGlider == 1 && IsVtolAircraft(c); }
	inline bool BoostsInFlight(const Config& c) { return UsesHoverBikeThrusters(c) || IsVtolAircraft(c); }
	inline bool UsesTankTurret(const Config& c) { return c.turret != 0 && c.weaponLow != 0; }
	inline bool HasVehicleStorage(const Config& c)
	{
		return HasCarStorage(c) || IsVtolAircraft(c)
			|| (c.motorcycle && !c.hoverBike && c.cargoLimit > 0);
	}
	inline bool SupportsRiderGunPose(const Config& c)
	{
		return c.driveByWeapons && HasExposedRider(c)
			&& !IsVtolAircraft(c);
	}
}
