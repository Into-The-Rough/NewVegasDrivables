//characterises the ini key parsing so the extraction out of Drivables.cpp can be
//shown to preserve behaviour
#include "../drivables/ConfigKeys.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace Drivables;

static int failures = 0;

//the validator reports by logging, so counting the calls is how it is observed
int g_logCount = 0;

void Log(const char*, ...) { g_logCount++; }

static void Check(bool ok, const char* name)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static bool Near(float a, float b, float tol = 0.0001f)
{
	float d = a - b;
	return (d < 0 ? -d : d) <= tol;
}

int main()
{
	Config global, ride;
	Check(!ride.engineInertia && !ApplyKey(global, "fEngineInertia", "0.16", false)
			&& ConfigValueValid("fEngineInertia", "0.16") && ApplyKey(ride, "fEngineInertia", "0.16", true)
			&& Near(ride.engineInertia, 0.16f),
		"flywheel inertia is a profile override");
	for (const char* invalid : {"-1", "0.009", "10.1", "nan", "inf", "0.16kg", ""}) {
		Check(!ConfigValueValid("fEngineInertia", invalid) && !ApplyKey(ride, "fEngineInertia", invalid, true)
				&& Near(ride.engineInertia, 0.16f),
			"invalid inertia preserves the configured flywheel");
	}
	Check(ConfigValueValid("fEngineInertia", "0") && ApplyKey(ride, "fEngineInertia", "0", true)
			&& !ride.engineInertia,
		"zero restores automatic engine inertia");
	Check(Near(global.lassoQuestBreakFreeSeconds, 75) && ApplyKey(global, "fLassoBreakFreeSeconds", "0", false)
			&& ApplyKey(global, "fLassoQuestBreakFreeSeconds", "45", false) && Near(global.lassoQuestBreakFreeSeconds, 45)
			&& !ApplyKey(global, "fLassoQuestBreakFreeSeconds", "0", false) && !ApplyKey(global, "fLassoQuestBreakFreeSeconds", "3601", false)
			&& !ApplyKey(ride, "fLassoQuestBreakFreeSeconds", "45", true) && Near(global.lassoBreakFreeSeconds, 0),
		"quest escape remains independent of ordinary break-free");
	Check(Near(ride.hullBurnRate, 0.03f) && ConfigValueValid("fHullBurnRate", "0.005")
			&& ApplyKey(ride, "fHullBurnRate", "0.005", true) && Near(ride.hullBurnRate, 0.005f),
		"armoured hulls override the standard fire drain");
	for (const char* invalid : {"-0.01", "0", "0.0", "-0", "1.01", "nan", "0.005oops"}) {
		Check(!ConfigValueValid("fHullBurnRate", invalid) && !ApplyKey(ride, "fHullBurnRate", invalid, true)
				&& Near(ride.hullBurnRate, 0.005f),
			"invalid fire drain preserves the configured rate");
	}
	{
		Config edge;
		Check(ConfigValueValid("fHullBurnRate", "0.0001") && ApplyKey(edge, "fHullBurnRate", "0.0001", true)
				&& Near(edge.hullBurnRate, 0.0001f, 1e-7f) && ConfigValueValid("fHullBurnRate", "1")
				&& ApplyKey(edge, "fHullBurnRate", "1", true) && Near(edge.hullBurnRate, 1.0f),
			"any fire drain above zero up to the whole hull is accepted");
	}
	Check(global.ridePopups == 1 && ApplyKey(global, "bRidePopups", "0", false)
			&& global.ridePopups == 0 && global.stuntXP == 1, "ride popups default on and rewards have their own switch");
	Check(!ApplyKey(global, "bRidePopups", "2", false) && !ApplyKey(global, "bRidePopups", "on", false)
			&& !ApplyKey(global, "bRidePopups", "1", true) && global.ridePopups == 0,
		"invalid and per-vehicle settings preserve the global popup preference");
	ApplyLivePresentationConfig(ride, global);
	Check(ride.ridePopups == 0 && ride.stuntXP == 1, "a current rider can hide popups and keep stunt rewards");
	Check(ApplyKey(global, "bRidePopups", "1", false), "ride popups can be enabled again");
	ApplyLivePresentationConfig(ride, global);
	Check(ride.ridePopups == 1, "enabling popups takes effect during the ride");
	Check(!global.fitShortDriver && ApplyKey(global, "bFitShortDriver", "1", false)
			&& global.fitShortDriver,
		"short driver fit is opt-in");
	Check(!ApplyKey(global, "bFitShortDriver", "0", true)
			&& !ApplyKey(global, "bFitShortDriver", "2", false) && global.fitShortDriver,
		"vehicle overrides and invalid values preserve the driver preference");
	ApplyLivePresentationConfig(ride, global);
	Check(ride.fitShortDriver, "an active driver can turn seat fitting on");
	Check(ApplyKey(global, "bFitShortDriver", "0", false), "short driver fit accepts off");
	ApplyLivePresentationConfig(ride, global);
	Check(!ride.fitShortDriver, "an active driver can restore normal height");
	Config nuclear;
	Check(nuclear.nukeCapacity == 0, "nuclear rack is opt-in");
	Check(ApplyKey(nuclear, "bNukeBay", "1", true) && ApplyKey(nuclear, "iNukeCapacity", "12", true)
			&& nuclear.nukeBay && nuclear.nukeCapacity == 12,
		"fighter profile accepts twelve-round rack");
	Check(!ApplyKey(nuclear, "iNukeCapacity", "13", true) && !ApplyKey(nuclear, "iNukeCapacity", "-1", true)
			&& !ApplyKey(nuclear, "iNukeCapacity", "oops", true) && nuclear.nukeCapacity == 12,
		"invalid rack sizes preserve capacity");
	Check(ApplyKey(nuclear, "fNukeMinHeight", "36", true) && Near(nuclear.nukeMinHeight, 36)
			&& !ApplyKey(nuclear, "fNukeMinHeight", "nan", true),
		"fighter clearance accepts a finite vehicle override");
	Config ghoul;
	Check(!ghoul.mountGhoul && ApplyKey(ghoul, "bMountGhoul", "1", true) && ghoul.mountGhoul
			&& ApplyKey(ghoul, "bMountGhoul", "0", true) && !ghoul.mountGhoul,
		"a ride profile declares a ghoul mount, off by default");
	Config placement;
	Check(!placement.spawnDebug, "release debug spawning defaults off");
	Check(ApplyKey(placement, "bSpawnDebug", "1", false) && placement.spawnDebug,
		"debug spawning can be enabled globally");
	Check(!ApplyKey(placement, "bSpawnDebug", "2", false)
			&& !ApplyKey(placement, "bSpawnDebug", "1", true) && placement.spawnDebug,
		"debug spawning rejects invalid values and profile overrides");
	Check(ApplyKey(placement, "bSpawnDebug", "0", false) && !placement.spawnDebug,
		"debug spawning can be disabled independently");
	Check(placement.worldMarineAPC && placement.worldMotorChariot, "quarry and cove discoveries default on");
	Check(ApplyKey(placement, "bWorldMarineAPC", "0", false) && !placement.worldMarineAPC && placement.worldMotorChariot, "APC switch is independent");
	Check(ApplyKey(placement, "bWorldMotorChariot", "0", false) && !placement.worldMotorChariot, "chariot switch works");
	Check(!ApplyKey(placement, "bWorldMarineAPC", "2", false) && !ApplyKey(placement, "bWorldMotorChariot", "1", true), "discovery keys reject invalid booleans and vehicle sections");
	Check(placement.worldKhanScramblers && placement.worldFighterJet && placement.worldMotorbike, "scrambler and jet placements default on");
	Check(ApplyKey(placement, "bWorldKhanScramblers", "0", false) && !placement.worldKhanScramblers && placement.worldMotorbike && placement.worldFighterJet, "scrambler switch is its own");
	Check(ApplyKey(placement, "bWorldFighterJet", "0", false) && !placement.worldFighterJet && placement.worldB29, "jet switch is its own");
	Check(!ApplyKey(placement, "bWorldKhanScramblers", "2", false) && !ApplyKey(placement, "bWorldFighterJet", "1", true), "scrambler and jet keys reject invalid booleans and vehicle sections");
	Check(ApplyKey(placement, "bWorldHovercraft", "0", false) && !placement.worldHovercraft && placement.worldBoat && !ApplyKey(placement, "bWorldHovercraft", "1", true), "hovercraft switch is its own and global only");
	Check(placement.worldFusionFlea && ApplyKey(placement, "bWorldFusionFlea", "0", false) && !placement.worldFusionFlea
			&& !ApplyKey(placement, "bWorldFusionFlea", "1", true) && placement.worldTandem188,
		"REPCONN Flea is an independent global find");
	Check(!placement.worldMountsOnly && ApplyKey(placement, "bWorldMountsOnly", "1", false) && placement.worldMountsOnly
			&& !ApplyKey(placement, "bWorldMountsOnly", "0", true),
		"the mounts override is global and off by default");
	Check(ApplyKey(placement, "bWorldTandem188", "0", false) && !placement.worldTandem188 && placement.worldBicycle && placement.worldBicycleMcCarran && !ApplyKey(placement, "bWorldTandem188", "1", true), "188 tandem switch is its own and global only");
	Check(placement.worldVehicleSpawning, "world spawning defaults on");
	Check(ApplyKey(placement, "bWorldVehicleSpawning", "0", false) && !placement.worldVehicleSpawning
		&& placement.worldPlacements, "world spawning is independent of discoveries");
	Check(!ApplyKey(placement, "bWorldVehicleSpawning", "2", false)
		&& !ApplyKey(placement, "bWorldVehicleSpawning", "1", true), "spawn permission rejects invalid values and vehicle overrides");
	Check(placement.worldAlienCraft, "Alien recovery defaults on");
	Check(ApplyKey(placement, "bWorldAlienCraft", "0", false) && !placement.worldAlienCraft && placement.worldPershing, "Alien recovery toggles independently");
	Check(!ApplyKey(placement, "bWorldAlienCraft", "2", false), "Alien recovery rejects invalid boolean");
	Check(ApplyKey(placement, "bWorldCommonwealthTank", "0", false) && !placement.worldCommonwealthTank && placement.worldPershing, "Commonwealth discovery toggles independently");
	Check(!ApplyKey(placement, "bWorldCommonwealthTank", "2", false), "Commonwealth rejects invalid boolean");
	Check(placement.worldPershing, "Pershing defaults on");
	Check(ApplyKey(placement, "bWorldPershing", "0", false) && !placement.worldPershing && placement.worldDeSoto, "Pershing toggles independently");
	Check(!ApplyKey(placement, "bWorldPershing", "2", false), "Pershing rejects invalid boolean");
	Check(placement.worldDeSoto, "DeSoto defaults on");
	Check(ApplyKey(placement, "bWorldDeSoto", "0", false) && !placement.worldDeSoto && placement.worldInterceptor, "DeSoto toggles independently");
	Check(!ApplyKey(placement, "bWorldDeSoto", "2", false), "DeSoto rejects invalid boolean");
	Check(placement.worldInterceptor, "Interceptor defaults on");
	Check(ApplyKey(placement, "bWorldInterceptor", "0", false) && !placement.worldInterceptor, "Interceptor toggles independently");
	Check(!ApplyKey(placement, "bWorldInterceptor", "2", false), "Interceptor rejects invalid boolean");
	Check(placement.worldDeathCar, "Death Car defaults on");
	Check(ApplyKey(placement, "bWorldDeathCar", "0", false) && !placement.worldDeathCar
		&& placement.worldTruckPowder && placement.worldHotrod, "Death Car switch is independent");
	Check(!ApplyKey(placement, "bWorldDeathCar", "2", false), "Death Car rejects invalid boolean");
	Check(placement.worldHotrod, "Hotrod placement defaults on");
	Check(ApplyKey(placement, "bWorldHotrod", "0", false) && !placement.worldHotrod
		&& placement.worldHoverBike && placement.worldType736, "Hotrod has its own placement switch");
	Check(!ApplyKey(placement, "bWorldHotrod", "2", false), "Hotrod switch rejects invalid boolean");
	Check(placement.worldTruckJunction && placement.worldTruckPowder, "both truck placements default on");
	Check(ApplyKey(placement, "bWorldTruckJunction", "0", false) && !placement.worldTruckJunction
		&& placement.worldTruckPowder, "junction truck has an independent switch");
	Check(ApplyKey(placement, "bWorldTruckPowder", "0", false) && !placement.worldTruckPowder,
		"powder truck has an independent switch");
	Check(!ApplyKey(placement, "bWorldTruckJunction", "2", false)
		&& !ApplyKey(placement, "bWorldTruckPowder", "-1", false), "truck switches reject invalid booleans");

	Check(placement.worldHoverBike, "OWB reward defaults on");
	Check(ApplyKey(placement, "bWorldHoverBike", "0", false) && !placement.worldHoverBike
		&& placement.worldHopperNovac && placement.worldB29, "OWB reward switch is independent");
	Check(!ApplyKey(placement, "bWorldHoverBike", "2", false), "OWB switch rejects invalid boolean");
	Check(placement.worldHopperVault21 && placement.worldHopperNovac, "both outdoor Hoppers default on");
	Check(ApplyKey(placement, "bWorldHopperVault21", "0", false) && !placement.worldHopperVault21
		&& placement.worldHopperNovac && placement.worldHighwayman, "Vault 21 Hopper has an independent switch");
	Check(ApplyKey(placement, "bWorldHopperNovac", "0", false) && !placement.worldHopperNovac
		&& !placement.worldHopperVault21 && placement.worldB29, "Novac Hopper has an independent switch");
	Check(!ApplyKey(placement, "bWorldHopperNovac", "2", false)
		&& !ApplyKey(placement, "bWorldHopperVault21", "-1", false), "Hopper switches reject invalid booleans");
	Check(placement.worldHighwayman, "Highwayman defaults on");
	Check(ApplyKey(placement, "bWorldHighwayman", "0", false) && !placement.worldHighwayman
		&& placement.worldB29 && placement.worldType736, "Highwayman has its own placement switch");
	Check(!ApplyKey(placement, "bWorldHighwayman", "2", false) && !placement.worldHighwayman,
		"Highwayman switch rejects invalid boolean");
	Check(placement.worldType736, "Brooks buggy defaults on");
	Check(ApplyKey(placement, "bWorldType736", "0", false) && !placement.worldType736
		&& placement.worldApocalypticBuggy && placement.worldB29 && placement.worldPlacements, "Brooks preference is independent");
	Check(!ApplyKey(placement, "bWorldType736", "2", false) && !placement.worldType736,
		"invalid Brooks preference is rejected");
	Check(placement.worldApocalypticBuggy, "bonnie buggy defaults on");
	Check(ApplyKey(placement, "bWorldApocalypticBuggy", "0", false) && !placement.worldApocalypticBuggy
		&& placement.worldB29 && placement.worldPlacements, "bonnie preference is independent");
	Check(!ApplyKey(placement, "bWorldApocalypticBuggy", "2", false) && !placement.worldApocalypticBuggy,
		"invalid bonnie preference is rejected");
	Check(placement.worldB29, "b29 placement defaults on");
	Check(ApplyKey(placement, "bWorldB29", "0", false) && !placement.worldB29
		&& placement.worldVertibird && placement.worldPlacements, "b29 preference is independent");
	Check(!ApplyKey(placement, "bWorldB29", "2", false) && !placement.worldB29,
		"invalid b29 preference is rejected");
	Check(placement.worldCorvega, "corvega placement defaults on");
	Check(ApplyKey(placement, "bWorldCorvega", "0", false) && !placement.worldCorvega
		&& placement.worldVertibird && placement.worldPlacements, "corvega preference is independent");
	Check(!ApplyKey(placement, "bWorldCorvega", "2", false) && !placement.worldCorvega,
		"invalid corvega preference leaves the setting unchanged");
	Config affinity;
	Check(affinity.horseCoats, "horse coats default on");
	Check(ApplyKey(affinity, "bHorseCoats", "0", false) && !affinity.horseCoats
		&& affinity.horseHoofDust, "coats can be disabled independently of hoof particles");
	Check(affinity.horseAffinity && affinity.horseAffinityMilestones && Near(affinity.horseAffinityGain, 1), "affinity preserves the default earning pace");
	Check(ApplyKey(affinity, "bHorseAffinity", "0", false) && !affinity.horseAffinity, "affinity can be frozen globally");
	Check(ApplyKey(affinity, "bHorseAffinityMilestones", "0", false) && !affinity.horseAffinityMilestones, "affinity milestone messages can be disabled");
	Check(affinity.horseAffinityFeedback == 2 && Near(affinity.horseAffinityVolume, .8f), "affinity feedback defaults to full at the requested louder volume");
	Check(ApplyKey(affinity, "iHorseAffinityFeedback", "1", false) && affinity.horseAffinityFeedback == 1, "milestones-only feedback parses");
	Check(ApplyKey(affinity, "fHorseAffinityVolume", "0", false) && affinity.horseAffinityVolume == 0, "feedback can be muted independently");
	Check(ApplyKey(affinity, "bHorseAffinityReducedMotion", "1", false) && affinity.horseAffinityReducedMotion, "feedback reduced motion parses");
	for (const char* value : { "-1", "3", "nan", "1junk" })
		Check(!ApplyKey(affinity, "iHorseAffinityFeedback", value, false) && affinity.horseAffinityFeedback == 1, "invalid notification mode preserves configuration");
	for (const char* value : { "-0.1", "1.1", "nan", "inf", "1junk" })
		Check(!ApplyKey(affinity, "fHorseAffinityVolume", value, false) && affinity.horseAffinityVolume == 0, "invalid feedback volume preserves configuration");
	Check(!ApplyKey(affinity, "iHorseAffinityFeedback", "2", true)
		&& !ApplyKey(affinity, "fHorseAffinityVolume", "0.5", true), "feedback options are global");
	Check(ApplyKey(affinity, "fHorseAffinityGainMult", "0.25", false) && Near(affinity.horseAffinityGain, .25f), "affinity accepts the lower gain bound");
	Check(ApplyKey(affinity, "fHorseAffinityGainMult", "2", false) && Near(affinity.horseAffinityGain, 2), "affinity accepts the upper gain bound");
	for (const char* value : { "0", "2.1", "nan", "inf", "1junk" })
		Check(!ApplyKey(affinity, "fHorseAffinityGainMult", value, false) && Near(affinity.horseAffinityGain, 2), "invalid affinity gain preserves configuration");
	Check(!ApplyKey(affinity, "bHorseAffinity", "1", true)
		&& !ApplyKey(affinity, "fHorseAffinityGainMult", "1", true), "vehicle profiles cannot override global affinity settings");
	Config hoof;
	Check(hoof.horseHoofDust, "horse hoof dust defaults on");
	Check(ApplyKey(hoof, "bHorseHoofDust", "0", false) && !hoof.horseHoofDust, "horse hoof dust can be disabled globally");
	Check(!ApplyKey(hoof, "bHorseHoofDust", "2", false), "horse hoof dust rejects invalid boolean");
	Check(!ApplyKey(hoof, "bHorseHoofDust", "1", true), "vehicle profile cannot override global hoof dust");
	Config dust;
	Check(dust.vehicleDust, "vehicle dust defaults on");
	Check(ApplyKey(dust, "bVehicleDust", "0", false) && !dust.vehicleDust, "vehicle dust can be switched off globally");
	Check(!ApplyKey(dust, "bVehicleDust", "1", true) && !dust.vehicleDust, "vehicle profile cannot switch dust back on");
	Check(dust.glassRain, "glass rain defaults on");
	Check(ApplyKey(dust, "bGlassRain", "0", false) && !dust.glassRain, "glass rain can be switched off globally");
	Check(!ApplyKey(dust, "bGlassRain", "1", true) && !dust.glassRain, "vehicle profile cannot switch glass rain back on");
	Config pipBoy;
	Check(!pipBoy.seatedPipBoyInstant, "seated pip-boy skip defaults off");
	Check(ApplyKey(pipBoy, "bSeatedPipBoyInstant", "1", false) && pipBoy.seatedPipBoyInstant, "seated pip-boy skip can be switched on globally");
	Check(!ApplyKey(pipBoy, "bSeatedPipBoyInstant", "0", true) && pipBoy.seatedPipBoyInstant, "vehicle profile cannot switch the pip-boy skip");
	Config strip;
	Check(strip.drivingHeadingStrip, "heading strip defaults on");
	Check(ApplyKey(strip, "bDrivingHeadingStrip", "0", false) && !strip.drivingHeadingStrip, "heading strip can be switched off globally");
	Check(!ApplyKey(strip, "bDrivingHeadingStrip", "1", true) && !strip.drivingHeadingStrip, "vehicle profile cannot switch the heading strip back on");
	Config stripRide;
	ApplyLivePresentationConfig(stripRide, strip);
	Check(!stripRide.drivingHeadingStrip, "heading strip hot reloads into a mounted vehicle");
	Config compass;
	Check(!compass.drivingNativeCompass, "native compass defaults off");
	Check(ApplyKey(compass, "bDrivingNativeCompass", "1", false) && compass.drivingNativeCompass, "native compass can be switched on globally");
	Check(!ApplyKey(compass, "bDrivingNativeCompass", "0", true) && compass.drivingNativeCompass, "vehicle profile cannot switch native compass back off");
	Config compassRide;
	ApplyLivePresentationConfig(compassRide, compass);
	Check(compassRide.drivingNativeCompass, "native compass hot reloads into a mounted vehicle");
	{
		Config steer;
		Check(steer.mountViewSteer, "horse view steering defaults on");
		Check(ApplyKey(steer, "bMountViewSteer", "0", false) && !steer.mountViewSteer, "horse view steering can be switched off");
		Config mountedHorse;
		ApplyLivePresentationConfig(mountedHorse, steer);
		Check(!mountedHorse.mountViewSteer, "horse view steering applies to the horse being ridden");
		steer.mountViewSteer = true;
		ApplyLivePresentationConfig(mountedHorse, steer);
		Check(mountedHorse.mountViewSteer, "horse view steering switches back on while riding");
	}
	{
		Config c;
		Check(c.keyAirLeanForward == 42 && c.keyAirLeanBack == 29, "motorcycle air lean defaults to left shift and left ctrl");
		Check(ApplyKey(c, "iKeyAirLeanBack", "47", false) && ApplyKey(c, "iKeyAirLeanForward", "0", false)
				&& c.keyAirLeanBack == 47 && c.keyAirLeanForward == 0,
			"air lean keys can be rebound and unbound independently");
		Check(!ApplyKey(c, "iKeyAirLeanBack", "25x", false) && !ApplyKey(c, "iKeyAirLeanBack", "256", false)
				&& !ApplyKey(c, "iKeyAirLeanForward", "25", true) && c.keyAirLeanBack == 47 && c.keyAirLeanForward == 0,
			"invalid or per-vehicle air bindings preserve the global settings");
		Check(c.keyBoost == 42, "boost defaults to left shift without a game Run binding");
		Check(ApplyKey(c, "iKeyBoost", "42", false) && c.keyBoost == 42, "saved boost key loads");
		Check(ApplyKey(c, "iKeyBoost", "0x36", false) && c.keyBoost == 54, "boost key can be rebound");
		for (const char* bad : {"-1", "256", "42junk", "", "nan"})
			Check(!ApplyKey(c, "iKeyBoost", bad, false) && c.keyBoost == 54, "invalid boost key preserves binding");
		Check(ApplyKey(c, "iKeyBoost", "0", false) && c.keyBoost == 0, "boost key can be explicitly unbound");
		Check(!c.autoStoreParked, "auto-store parked vehicles defaults off");
		Check(ApplyKey(c, "bAutoStoreParked", "1", false) && c.autoStoreParked, "auto-store parked vehicles parses globally");
		Check(!ApplyKey(c, "bAutoStoreParked", "2", false) && c.autoStoreParked, "invalid auto-store value preserves setting");
		Check(!ApplyKey(c, "bAutoStoreParked", "0", true) && c.autoStoreParked, "vehicle profile cannot override auto-store");
	}
	{
		Config c;
		Check(Near(c.hoverDodgeDistance, 2.16f) && Near(c.hoverDodgeCooldown, 2), "dodge defaults retain longer distance");
		Check(ApplyKey(c, "fHoverDodgeDistance", "3.25", true)
			&& ApplyKey(c, "fHoverDodgeCooldown", "0.75", true)
			&& Near(c.hoverDodgeDistance, 3.25f) && Near(c.hoverDodgeCooldown, .75f), "dodge floats parse without truncation");
		for (const char* key : {"fHoverDodgeDistance", "fHoverDodgeCooldown"})
			for (const char* bad : {"-1", "11", "nan", "inf", "1junk"})
				Check(!ApplyKey(c, key, bad, true), "invalid dodge setting is rejected");
		Check(!ApplyKey(c, "fHoverDodgeDistance", "0.49", true)
			&& !ApplyKey(c, "fHoverDodgeDistance", "4.01", true)
			&& Near(c.hoverDodgeDistance, 3.25f) && Near(c.hoverDodgeCooldown, .75f), "rejected dodge settings preserve values");
		Check(ApplyKey(c, "fHoverDodgeDistance", "0.5", true)
			&& ApplyKey(c, "fHoverDodgeDistance", "4", true)
			&& ApplyKey(c, "fHoverDodgeCooldown", "0", true)
			&& ApplyKey(c, "fHoverDodgeCooldown", "10", true), "dodge range boundaries parse");
	}
	{
		Config c;
		Check(Near(c.hoverHopHangTime, .65f) && Near(c.hoverObstacleSpeed, .75f),
			"hoverbike defaults give longer hang and faster obstacle crossing");
		Check(ApplyKey(c, "fHoverHopHangTime", "1.2", true)
			&& ApplyKey(c, "fHoverObstacleSpeed", "0.85", true)
			&& Near(c.hoverHopHangTime, 1.2f) && Near(c.hoverObstacleSpeed, .85f),
			"hoverbike workshop values parse without truncation");
		for (const char* key : {"fHoverHopHangTime", "fHoverObstacleSpeed"})
			for (const char* bad : {"-1", "2", "nan", "inf", "0.75junk"})
				Check(!ApplyKey(c, key, bad, true), "invalid hoverbike tuning is rejected");
		Check(!ApplyKey(c, "fHoverObstacleSpeed", "0.49", true)
			&& Near(c.hoverHopHangTime, 1.2f) && Near(c.hoverObstacleSpeed, .85f),
			"rejected tuning preserves the previous valid values");
	}
	{
		Config car; car.havokDrive = 1;
		Config bike = car; bike.bicycle = 1; bike.motorcycle = 1;
		Config pedal = bike; pedal.motorcycle = 0;
		Config horse = car; horse.livingMount = 1;
		Check(HasRoadDashboard(car) && HasRoadDashboard(bike) && !HasRoadDashboard(pedal),
			"motorcycles share the car dashboard without enabling the bicycle dashboard");
		Check(!HasCarStorage(bike), "motorcycle instruments do not enable car storage");
		Check(RightsOnEntry(car) && RightsOnEntry(bike) && RightsOnEntry(pedal)
			&& !RightsOnEntry(horse), "entry righting covers rigid vehicles and excludes living mounts");
		Check(!UsesRiderAirEnvelope(car) && !UsesRiderAirEnvelope(bike),
			"entry righting does not impose board airborne limits on cars or motorcycles");
	}
	{
		Config c;
		Check(ApplyKey(c, "bFixedWing", "1", true) && c.fixedWing, "plane capability parses");
		for (const char* bad : {"2", "-1", "nan", "1junk"})
			Check(!ApplyKey(c, "bFixedWing", bad, true), "plane capability rejects invalid toggles");
		Check(!AllowsJumpSlowmo(c) && !AllowsSyntheticRollover(c) && !AllowsFatalFallDamage(c)
			&& !UsesTyreContact(c), "plane owns its flight and landing response");
	}
	{
		Config c;
		Check(c.horseMapMarker && c.horseGreetings && c.horseRecoverySounds && c.horseSocialInteractions,
			"horse presence settings default on");
		for (const char* key : {"bHorseMapMarker", "bHorseGreetings", "bHorseRecoverySounds", "bHorseSocialInteractions"}) {
			Check(ApplyKey(c, key, "0", false), "global horse setting accepts off");
			for (const char* bad : {"2", "-1", "nan", "1junk"})
				Check(!ApplyKey(c, key, bad, false), "horse setting rejects invalid toggles");
			Check(!ApplyKey(c, key, "1", true), "horse user setting cannot be overridden by a vehicle");
		}
		Check(!c.horseMapMarker && !c.horseGreetings && !c.horseRecoverySounds && !c.horseSocialInteractions,
			"disabled horse settings survive invalid and vehicle-specific values");
	}
	{
		Config c;
		Check(c.riderLanterns && c.horseLantern, "riders and the player's saddled horses carry lanterns by default");
		Check(ApplyKey(c, "bRiderLanterns", "0", false) && ApplyKey(c, "bHorseLantern", "0", false)
				&& !c.riderLanterns && !c.horseLantern,
			"the lantern settings are read");
		for (const char* key : {"bRiderLanterns", "bHorseLantern"}) {
			Check(!ApplyKey(c, key, "2", false), "a lantern setting rejects an invalid toggle");
			Check(!ApplyKey(c, key, "1", true), "a lantern setting cannot be set by a vehicle");
		}
	}
	{
		Config c;
		Check(c.horseSaddleGuns, "a holstered long gun rides at the saddle by default");
		Check(ApplyKey(c, "bHorseSaddleGuns", "0", false) && !c.horseSaddleGuns, "the saddle gun setting is read");
		Check(!ApplyKey(c, "bHorseSaddleGuns", "2", false), "the saddle gun setting rejects an invalid toggle");
		Check(!ApplyKey(c, "bHorseSaddleGuns", "1", true), "the saddle gun setting cannot be set by a vehicle");
	}
	{
		Config c;
		Check(c.vehicleDeformation, "vehicle deformation defaults on");
		for (const char* bad : {"2", "-1", "nan", "1junk"})
			Check(!ApplyKey(c, "bVehicleDeformation", bad, false), "deformation rejects invalid toggles");
		Check(!ApplyKey(c, "bVehicleDeformation", "0", true),
			"deformation is a user setting, vehicles cannot override it");
		ApplyDeformationGate(c);
		Check(c.tyrePop && c.glassShatter && c.hoodDamage && c.doorDamage && c.bumperDamage,
			"the gate leaves part damage alone while deformation is on");
		Check(ApplyKey(c, "bVehicleDeformation", "0", false) && !c.vehicleDeformation,
			"deformation can be disabled");
		Config profile = c;
		Check(ApplyKey(profile, "bTyrePop", "1", true) && ApplyKey(profile, "bHoodDamage", "1", true),
			"vehicle sections still parse their part flags");
		ApplyDeformationGate(profile);
		Check(!profile.tyrePop && !profile.glassShatter && !profile.hoodDamage
			&& !profile.doorDamage && !profile.bumperDamage,
			"the gate forces every part flag off, including vehicle opt-ins");
		Config mounted; mounted.topSpeed = 321.0f;
		ApplyLiveDamageConfig(mounted, profile);
		Check(!mounted.vehicleDeformation && !mounted.tyrePop && !mounted.glassShatter
			&& !mounted.hoodDamage && !mounted.doorDamage && !mounted.bumperDamage
			&& Near(mounted.topSpeed, 321.0f),
			"a mounted vehicle takes the gated part flags live and keeps its handling");
		profile.vehicleDeformation = true;
		profile.tyrePop = profile.bumperDamage = true;
		ApplyLiveDamageConfig(mounted, profile);
		Check(mounted.vehicleDeformation && mounted.tyrePop && mounted.bumperDamage && !mounted.doorDamage,
			"re-enabling mid ride restores the profile's own part flags");
	}
	{
		Config c;
		UInt32 unknown = 0, invalid = 0;
		Check(c.cargoLimit == 0, "unconfigured storage retains unlimited capacity");
		Check(ApplyLoadedKey(c, {"Vehicle35", "fCargoLimit", "1000"}, true, unknown, invalid)
			&& c.cargoLimit == 1000, "per-vehicle cargo limit loads");
		for (const char* bad : {"-1", "nan", "inf", "400junk", "1e100"})
			Check(!ApplyLoadedKey(c, {"Vehicle35", "fCargoLimit", bad}, true, unknown, invalid)
				&& c.cargoLimit == 1000, "invalid cargo limit preserves the previous limit");
		Check(!unknown && invalid == 5, "cargo errors are recognised invalid values");
		Check(ApplyKey(c, "fCargoLimit", "0", true) && c.cargoLimit == 0,
			"zero cargo limit explicitly restores unlimited storage");
	}
	for (bool vehicle : {false, true}) {
		Config c;
		UInt32 unknown=0, invalid=0;
		Check(ApplyLoadedKey(c, {"Damage", "iPedestrianAvoidanceMaxActive", "99"}, vehicle, unknown, invalid)
			&& c.pedestrianAvoidanceMaxActive==99 && !unknown && !invalid,
			"runtime ini loader accepts the simultaneous pedestrian limit");
		Check(ApplyLoadedKey(c, {"Damage", "fPedestrianScareDistance", "700"}, vehicle, unknown, invalid)
			&& c.pedestrianScareDistance==700 && !unknown && !invalid,
			"runtime ini loader applies the pedestrian scare distance");
		for (const char* bad : {"0", "-1", "129", "1.5", "nan", "99junk"}) {
			UInt32 before=invalid;
			Check(!ApplyLoadedKey(c, {"Damage", "iPedestrianAvoidanceMaxActive", bad}, vehicle, unknown, invalid)
				&& c.pedestrianAvoidanceMaxActive==99 && !unknown && invalid==before+1,
				"runtime ini loader rejects invalid limits without calling them unknown keys");
		}
		for (const char* bad : {"0", "-1", "2801", "nan", "700junk"}) {
			UInt32 before=invalid;
			Check(!ApplyLoadedKey(c, {"Damage", "fPedestrianScareDistance", bad}, vehicle, unknown, invalid)
				&& c.pedestrianScareDistance==700 && !unknown && invalid==before+1,
				"runtime ini loader rejects invalid distances and retains the configured value");
		}
		Check(!ApplyLoadedKey(c, {"Damage", "iUnknownPedestrianSetting", "99"}, vehicle, unknown, invalid)
			&& unknown==1, "runtime ini loader still reports unknown keys");
		Check(ApplyLoadedKey(c, {"Damage", "bPedestrianAvoidance", "0"}, vehicle, unknown, invalid)
			&& !c.pedestrianAvoidance, "zero remains valid for disabling avoidance");
	}
	{
		Config c;
		Check(c.pedestrianAvoidanceMaxActive == 4
			&& ApplyKey(c, "iPedestrianAvoidanceMaxActive", "99", false) && c.pedestrianAvoidanceMaxActive == 99
			&& ApplyKey(c, "iPedestrianAvoidanceMaxActive", "1", true) && c.pedestrianAvoidanceMaxActive == 1
			&& ApplyKey(c, "iPedestrianAvoidanceMaxActive", "128", true) && c.pedestrianAvoidanceMaxActive == 128,
			"simultaneous pedestrian limit accepts global and vehicle settings from 1 through 128");
		for (const char* invalid : {"0", "-1", "129", "1.5", "nan", "inf", "99junk", "", "4294967296"})
			Check(!ApplyKey(c, "iPedestrianAvoidanceMaxActive", invalid, false) && c.pedestrianAvoidanceMaxActive == 128,
				"invalid simultaneous pedestrian limit preserves the last valid setting");
		Check(c.pedestrianScareDistance == 1400
			&& ApplyKey(c, "fPedestrianScareDistance", "700", false) && c.pedestrianScareDistance == 700
			&& ApplyKey(c, "fPedestrianScareDistance", "2800", true) && c.pedestrianScareDistance == 2800,
			"pedestrian fear distance defaults to 20 metres and accepts global and vehicle settings");
		for (const char* invalid : {"0", "-1", "2801", "nan", "inf", "700junk", ""})
			Check(!ApplyKey(c, "fPedestrianScareDistance", invalid, false) && c.pedestrianScareDistance == 2800,
				"invalid pedestrian fear distance preserves the last valid setting");
		Check(c.runOverInteraction && ApplyKey(c, "bRunOverInteraction", "0", false)
			&& !c.runOverInteraction && ApplyKey(c, "bRunOverInteraction", "1", false)
			&& c.runOverInteraction, "run-over interaction can restore ordinary ragdolls");
		Check(!ApplyKey(c, "fNotARealKey", "1.0", false), "unknown key is rejected");
		Check(ApplyKey(c, "fTopSpeed", "1949", false) && Near(c.topSpeed, 1949.0f),
			"key from the first chain block applies");
		//the chain is split in two because it hits the msvc block depth limit, so a
		//key from each side has to be covered or a split-point regression goes unseen
		Check(ApplyKey(c, "fMass", "1200", false) && Near(c.mass, 1200.0f),
			"key from the second chain block applies");
		Check(ApplyKey(c, "fLateralGripScale", "0.93", false)
			&& Near(c.lateralGripScale, 0.93f), "float parses");
		Check(ApplyKey(c, "sSndGlass", "Data\\Sound\\fx\\glass\\windows\\", false)
			&& std::string(c.sndGlass) == "Data\\Sound\\fx\\glass\\windows\\"
			&& ApplyKey(c, "sSndHeadlamp", "Data\\Sound\\fx\\glass\\lamps\\", false)
			&& std::string(c.sndHeadlamp) == "Data\\Sound\\fx\\glass\\lamps\\",
			"window and headlamp sound routes parse independently");
		Check(ApplyKey(c, "fHkGroundKickMaxDelta", "1.5", false)
			&& Near(c.hkGroundKickMaxDelta, 1.5f), "ground kick delta parses");
		Check(ApplyKey(c, "fHkGroundKickMaxUpSpeed", "2.0", true)
			&& Near(c.hkGroundKickMaxUpSpeed, 2.0f), "ground kick speed override parses");
		Check(c.hkTravelFromWheelUp == 0
			&& ApplyKey(c, "bHkTravelFromWheelUp", "1", true)
			&& c.hkTravelFromWheelUp == 1, "wheel floor travel baseline is opt in");
		Check(ApplyKey(c, "wheelHalfWidthUnitF", "10.931", true)
			&& Near(c.wheelHalfWidthF, 10.931f), "front wheel half width parses");
		Check(ApplyKey(c, "wheelHalfWidthUnitR", "11.212", true)
			&& Near(c.wheelHalfWidthR, 11.212f), "rear wheel half width parses");
		Check(ApplyKey(c, "fSuspensionHalfTrackF", "59.439", true)
			&& ApplyKey(c, "fSuspensionHalfTrackR", "61.891", true)
			&& Near(c.suspensionHalfTrackF, 59.439f)
			&& Near(c.suspensionHalfTrackR, 61.891f),
			"suspension axle half-tracks parse independently");
		Check(Near(c.wheelPresentationCap, 12.0f)
			&& ApplyKey(c, "fWheelPresentationCap", "19", true)
			&& Near(c.wheelPresentationCap, 19.0f), "wheel presentation cap parses");
		Check(c.suspensionRenderShadow == 0
			&& ApplyKey(c, "bSuspensionRenderShadow", "1", true)
			&& c.suspensionRenderShadow == 1, "render shadow is profile gated");
		Check(c.suspensionContactAuthority == 0
			&& ApplyKey(c, "bSuspensionContactAuthority", "1", true)
			&& c.suspensionContactAuthority == 1,
			"contact authority is profile gated");
		Check(c.conservePartialTireLoad == 0
			&& ApplyKey(c, "bConservePartialTireLoad", "1", true)
			&& c.conservePartialTireLoad == 1,
			"partial tyre load conservation is profile gated");
		Check(c.partialSupportRecovery == 0
			&& ApplyKey(c, "bPartialSupportRecovery", "1", true)
			&& c.partialSupportRecovery == 1,
			"partial support recovery is independently profile gated");
		Check(c.suspensionBumpStop == 0
			&& ApplyKey(c, "bSuspensionBumpStop", "1", true)
			&& c.suspensionBumpStop == 1,
			"physical bump stop is independently profile gated");
		Check(c.suspensionCoupledBody == 0
			&& ApplyKey(c, "bSuspensionCoupledBody", "1", true)
			&& c.suspensionCoupledBody == 1,
			"coupled suspension body is independently profile gated");
		Check(c.suspensionWrenchLimit == 0
			&& ApplyKey(c, "bSuspensionWrenchLimit", "1", true)
			&& c.suspensionWrenchLimit == 1,
			"whole-body suspension wrench limit is independently gated");
		Check(ApplyKey(c, "springCompressionF", "15", true)
			&& ApplyKey(c, "springCompressionR", "16", true)
			&& ApplyKey(c, "springDroopF", "21", true)
			&& ApplyKey(c, "springDroopR", "22", true)
			&& ApplyKey(c, "WheelTravelDownF", "2.25", true)
			&& ApplyKey(c, "WheelTravelDownR", "3.5", true)
			&& ApplyKey(c, "WheelBumpStartF", "2.25", true)
			&& ApplyKey(c, "WheelBumpStartR", "5.5", true)
			&& ApplyKey(c, "fHkSuspAngularAccel", "120", true)
			&& ApplyKey(c, "fHkSuspAngularSpeed", "90", true)
			&& Near(c.springCompressionF, 15.0f)
			&& Near(c.springCompressionR, 16.0f)
			&& Near(c.springDroopF, 21.0f)
			&& Near(c.springDroopR, 22.0f)
			&& Near(c.wheelTravelDownF, 2.25f)
			&& Near(c.wheelTravelDownR, 3.5f)
			&& Near(c.wheelBumpStartF, 2.25f)
			&& Near(c.wheelBumpStartR, 5.5f)
			&& Near(c.hkSuspAngularAccel, 120.0f)
			&& Near(c.hkSuspAngularSpeed, 90.0f),
			"contact authority authors physical, render, bump and wrench limits");
		Check(ApplyKey(c, "iKeyRadioToggle", "36", false) && c.keyRadioToggle == 36,
			"radio toggle key parses");
		Check(ApplyKey(c, "iKeyRadioNext", "0", false) && c.keyRadioNext == 0,
			"radio next key can be disabled");
		Check(c.speedUnits == 0 && c.roadDashboardMode == 0,
			"dashboard policy defaults to mph and full");
		Check(ApplyKey(c, "iSpeedUnits", "1", false) && c.speedUnits == 1,
			"global speed units parse");
		Check(ApplyKey(c, "iRoadDashboardMode", "2", false)
			&& c.roadDashboardMode == 2, "global road dashboard mode parses");
		Check(ApplyKey(c, "iKeyConfigMenu", "68", false)
			&& c.keyConfigMenu == 68, "config menu key parses");
		Check(c.padConfigMenu == 0 && ApplyKey(c, "iPadConfigMenu", "3", false) && c.padConfigMenu == 3,
			"the pad's menu chord defaults to both sticks and parses");
		Check(!ApplyKey(c, "iPadConfigMenu", "6", false) && !ApplyKey(c, "iPadConfigMenu", "-1", false)
				&& !ApplyKey(c, "iPadConfigMenu", "junk", false) && !ApplyKey(c, "iPadConfigMenu", "1", true)
				&& c.padConfigMenu == 3 && ApplyKey(c, "iPadConfigMenu", "5", false) && c.padConfigMenu == 5,
			"the pad's menu chord rejects a choice past the list, junk and vehicle sections, and takes off");
		Check(Near(c.menuStickDeadzone, MenuNav::kDefaultStickDeadzone)
			&& ApplyKey(c, "fMenuStickDeadzone", "0.25", false) && Near(c.menuStickDeadzone, 0.25f),
			"menu stick deadzone defaults and parses");
		Check(!ApplyKey(c, "fMenuStickDeadzone", "0", false) && !ApplyKey(c, "fMenuStickDeadzone", "1", false)
			&& !ApplyKey(c, "fMenuStickDeadzone", "nan", false) && !ApplyKey(c, "fMenuStickDeadzone", "0.5", true)
			&& Near(c.menuStickDeadzone, 0.25f),
			"menu stick deadzone rejects dead or full sticks, junk and vehicle sections");
		Check(c.keyHorseWhistle == 0x23
			&& ApplyKey(c, "iKeyHorseWhistle", "34", false)
			&& c.keyHorseWhistle == 34, "horse whistle key parses and defaults to h");
		Check(!ApplyKey(c, "iSpeedUnits", "0", true)
			&& !ApplyKey(c, "iRoadDashboardMode", "0", true),
			"display policy cannot be shadowed per vehicle");
		Check(!ApplyKey(c, "iKeyConfigMenu", "68", true),
			"config menu key cannot be shadowed per vehicle");
		Check(!ApplyKey(c, "iKeyHorseWhistle", "35", true),
			"horse whistle key cannot be shadowed per vehicle");
		Check(ApplyKey(c, "iKeyLandingGear", "0", false) && c.keyLandingGear == 0
			&& !ApplyKey(c, "iKeyLandingGear", "49", true),
			"landing gear can be disabled or rebound globally without vehicle overrides");
		Check(!ApplyKey(c, "iKeyMissileCamera", "48", false)
			&& !ApplyKey(c, "iKeyMissileCamera", "48", true), "missile camera key binding is removed");
		Check(c.vertibirdGun == 0 && c.vertibirdPayload == 0,
			"hardpoints preserve the existing gun and guided missiles by default");
		Check(ApplyKey(c, "iVertibirdGun", "1", false) && c.vertibirdGun == 1
			&& ApplyKey(c, "iVertibirdPayload", "2", false) && c.vertibirdPayload == 2,
			"legacy global fitting defaults remain readable");
		Check(!ApplyKey(c, "iVertibirdGun", "2", false)
			&& !ApplyKey(c, "iVertibirdPayload", "3", false)
			&& !ApplyKey(c, "iVertibirdPayload", "-1", false)
			&& !ApplyKey(c, "iVertibirdPayload", "1junk", false)
			&& !ApplyKey(c, "iVertibirdPayload", "1.5", false)
			&& c.vertibirdGun == 1 && c.vertibirdPayload == 2,
			"invalid hardpoints retain the last valid fitting");
		Check(ApplyKey(c, "iVertibirdGun", "0", true)
			&& ApplyKey(c, "iVertibirdPayload", "0", true)
			&& c.vertibirdGun == 0 && c.vertibirdPayload == 0, "vehicle sections store their own hardpoints");
		Check(c.missileCameraChance == 1
			&& ApplyKey(c, "fMissileCameraChance", "0.35", false) && c.missileCameraChance == .35f
			&& !ApplyKey(c, "fMissileCameraChance", "1", true),
			"missile camera chance defaults to always and is global policy");
		Check(ApplyKey(c, "fMissileCameraChance", "0", false) && c.missileCameraChance == 0
			&& ApplyKey(c, "fMissileCameraChance", "1", false) && c.missileCameraChance == 1,
			"missile camera chance includes off and always endpoints");
		Check(!ApplyKey(c, "fMissileCameraChance", "-0.1", false)
			&& !ApplyKey(c, "fMissileCameraChance", "1.1", false)
			&& !ApplyKey(c, "fMissileCameraChance", "nan", false)
			&& c.missileCameraChance == 1, "invalid chance retains the last valid setting");
		Check(c.rememberVehiclePOV == 0 && ApplyKey(c, "bRememberVehiclePOV", "1", false)
				&& c.rememberVehiclePOV == 1, "remembering the riding POV is opt-in");
		Check(!ApplyKey(c, "bRememberVehiclePOV", "0", true)
				&& !ApplyKey(c, "bRememberVehiclePOV", "2", false) && c.rememberVehiclePOV == 1,
			"vehicle overrides and invalid values preserve the POV preference");
		Check(ApplyKey(c, "bRememberVehiclePOV", "0", false) && c.rememberVehiclePOV == 0,
			"remembering the riding POV can be switched off");
		Check(ApplyKey(c, "iCameraMotion", "2", false) && c.cameraMotion == 2,
			"global camera motion mode parses");
		Check(ApplyKey(c, "bCameraDirector", "0", false)
			&& c.cameraDirectorEnabled == 0,
			"global camera director gate parses");
		Check(ApplyKey(c, "bCameraRoadShake", "0", false)
			&& c.cameraRoadShakeEnabled == 0,
			"global road shake gate parses");
		Check(ApplyKey(c, "bCameraImpactEffects", "0", false)
			&& c.cameraImpactEffectsEnabled == 0,
			"global impact effects gate parses");
		Check(ApplyKey(c, "bCameraDynamicFov", "0", false)
			&& c.cameraDynamicFovEnabled == 0,
			"global dynamic fov gate parses");
		Check(ApplyKey(c, "bCameraRoll", "0", false)
			&& c.cameraRollEnabled == 0,
			"global camera roll gate parses");
		Check(ApplyKey(c, "bCameraJumpSlowmo", "0", false)
			&& c.cameraJumpSlowmoEnabled == 0,
			"global jump slow motion gate parses");
		Check(!ApplyKey(c, "iCameraMotion", "0", true)
			&& !ApplyKey(c, "bCameraDirector", "1", true)
			&& !ApplyKey(c, "bCameraRoadShake", "1", true)
			&& !ApplyKey(c, "bCameraImpactEffects", "1", true)
			&& !ApplyKey(c, "bCameraDynamicFov", "1", true)
			&& !ApplyKey(c, "bCameraRoll", "1", true)
			&& !ApplyKey(c, "bCameraJumpSlowmo", "1", true),
			"camera accessibility policy cannot be shadowed per vehicle");
		Config mounted;
		Config loaded;
		mounted.topSpeed = 321.0f;
		mounted.camYawFollowRate = 7.0f;
		loaded.topSpeed = 999.0f;
		loaded.camYawFollowRate = 19.0f;
		loaded.speedUnits = 1;
		loaded.roadDashboardMode = 2;
		loaded.cameraMotion = 2;
		loaded.rememberVehiclePOV = 1;
		loaded.cameraDirectorEnabled = 0;
		loaded.cameraRoadShakeEnabled = 0;
		loaded.cameraImpactEffectsEnabled = 0;
		loaded.cameraDynamicFovEnabled = 0;
		loaded.cameraRollEnabled = 0;
		loaded.cameraJumpSlowmoEnabled = 0;
		loaded.speedFov = 21.0f;
		loaded.camPullback = 0.45f;
		loaded.camAccelStretch = 0.35f;
		loaded.camBrakeDive = 0.22f;
		loaded.camSpeedShake = 0.6f;
		loaded.camSurgeFov = 6.0f;
		loaded.camSwingSpeed = 0.8f;
		loaded.camLookCorner = 2.0f;
		loaded.camRollSteer = 2.5f;
		loaded.camRollBank = 0.15f;
		loaded.camRollMax = 3.0f;
		loaded.camDirector = false;
		loaded.camDirectorMaxDist = 1400.0f;
		loaded.camDirectorOrbit = 12.0f;
		loaded.slowmoJump = 0.3f;
		loaded.slowmoMinAir = 0.2f;
		loaded.slowmoMaxTime = 0.8f;
		loaded.slowmoMinVz = 5.0f;
		loaded.impactBlur = 0.7f;
		ApplyLivePresentationConfig(mounted, loaded);
		Check(mounted.speedUnits == 1 && mounted.roadDashboardMode == 2
			&& mounted.cameraMotion == 2 && mounted.cameraDirectorEnabled == 0
			&& mounted.cameraRoadShakeEnabled == 0
			&& mounted.cameraImpactEffectsEnabled == 0
			&& mounted.cameraDynamicFovEnabled == 0 && mounted.cameraRollEnabled == 0
			&& mounted.rememberVehiclePOV == 1
			&& mounted.cameraJumpSlowmoEnabled == 0,
			"camera and dashboard policy hot reload into a mounted vehicle");
		Check(Near(mounted.speedFov, 21.0f) && Near(mounted.camPullback, 0.45f)
			&& Near(mounted.camAccelStretch, 0.35f) && Near(mounted.camBrakeDive, 0.22f)
			&& Near(mounted.camSpeedShake, 0.6f) && Near(mounted.camSurgeFov, 6.0f)
			&& Near(mounted.camSwingSpeed, 0.8f) && Near(mounted.camLookCorner, 2.0f)
			&& Near(mounted.camRollSteer, 2.5f) && Near(mounted.camRollBank, 0.15f)
			&& Near(mounted.camRollMax, 3.0f) && !mounted.camDirector
			&& Near(mounted.camDirectorMaxDist, 1400.0f)
			&& Near(mounted.camDirectorOrbit, 12.0f) && Near(mounted.slowmoJump, 0.3f)
			&& Near(mounted.slowmoMinAir, 0.2f) && Near(mounted.slowmoMaxTime, 0.8f)
			&& Near(mounted.slowmoMinVz, 5.0f) && Near(mounted.impactBlur, 0.7f),
			"camera presentation tuning hot reloads as one policy");
		Config slowmo;
		Check(ApplyKey(slowmo, "fSlowmoMinFlight", "0.7", true) && Near(slowmo.slowmoMinFlight, 0.7f)
			&& ApplyKey(slowmo, "iSlowmoTiming", "2", false) && slowmo.slowmoTiming == 2,
			"slow-mo flight threshold and timing parse");
		Config mountedRide;
		mountedRide.slowmoMinFlight = 0.7f;
		loaded.slowmoMinFlight = 1.2f;
		loaded.slowmoTiming = 1;
		ApplyLivePresentationConfig(mountedRide, loaded);
		Check(Near(mountedRide.slowmoMinFlight, 0.7f) && mountedRide.slowmoTiming == 1,
			"hot reload keeps a ride's own slow-mo threshold and takes the global timing");
		Check(Near(mounted.topSpeed, 321.0f) && Near(mounted.camYawFollowRate, 7.0f),
			"hot reload preserves mounted handling and vehicle authored follow rate");
		Check(ApplyKey(c, "bHornNPCReactions", "0", false) && !c.hornNpcReactions,
			"horn npc reactions can be disabled");
		Check(!strcmp(c.sndHornLoop, "none"), "unconfigured bells and custom horns stay one-shot");
		Check(ApplyKey(c, "sSndHornLoop", "Data\\Sound\\fx\\drivables\\hotrod\\horn_loop.wav", true)
			&& !strcmp(c.sndHornLoop, "Data\\Sound\\fx\\drivables\\hotrod\\horn_loop.wav"),
			"authored horn sustain path loads per vehicle");
		Check(ApplyKey(c, "sSndHornLoop", "none", true) && !strcmp(c.sndHornLoop, "none"),
			"horn sustain can be explicitly disabled");
		Check(!c.siren && !strcmp(c.sndSirenLoop, "none"), "vehicles carry no siren unless authored");
		Check(ApplyKey(c, "bSiren", "1", true) && c.siren == 1, "siren capability parses per vehicle");
		Check(ApplyKey(c, "sSndSirenLoop", "Data\\Sound\\fx\\drivables\\patrol\\siren_loop.wav", true)
			&& !strcmp(c.sndSirenLoop, "Data\\Sound\\fx\\drivables\\patrol\\siren_loop.wav"),
			"siren loop path loads per vehicle");
		Check(ConfigValueValid("sSndSirenLoop", "none") && !ConfigValueValid("sSndSirenLoop", ""),
			"siren loop path validates like the other sound paths");
		Check(!c.repulsor && Near(c.repulsorRadius, 600.0f) && Near(c.repulsorForce, 14.0f)
			&& Near(c.repulsorCooldown, 4.0f), "vehicles carry no repulsor unless authored");
		Check(ApplyKey(c, "bRepulsor", "1", true) && c.repulsor == 1
			&& ApplyKey(c, "fRepulsorRadius", "450", true) && Near(c.repulsorRadius, 450.0f)
			&& ApplyKey(c, "fRepulsorForce", "9.5", true) && Near(c.repulsorForce, 9.5f)
			&& ApplyKey(c, "fRepulsorCooldown", "2", true) && Near(c.repulsorCooldown, 2.0f),
			"repulsor settings parse per vehicle");
		Check(ApplyKey(c, "sSndRepulsor", "none", true) && !strcmp(c.sndRepulsor, "none")
			&& ConfigValueValid("sSndRepulsor", "none") && !ConfigValueValid("sSndRepulsor", ""),
			"repulsor sound path loads and validates");
		Check(ApplyKey(c, "fHornNPCReactionRadius", "2250", false)
			&& Near(c.hornNpcReactionRadius, 2250.0f), "horn npc reaction radius parses");
		Check(ApplyKey(c, "fHornNPCReactionCooldown", "6.5", true)
			&& Near(c.hornNpcReactionCooldown, 6.5f), "horn npc cooldown override parses");
		Check(ApplyKey(c, "bAutoHeadlights", "0", false) && !c.autoHeadlights,
			"automatic headlights can be disabled");
		Check(ApplyKey(c, "fRecoveryCooldown", "3.5", false)
			&& Near(c.recoveryCooldown, 3.5f), "recovery cooldown parses");
		Check(ApplyKey(c, "iNumCompanions", "1", true) && c.numCompanions == 1,
			"companion count parses");
		Check(ApplyKey(c, "sPassengerIdleID", "000B38", true)
			&& c.passengerSeats[0].idleLow == 0xB38, "passenger idle parses as a low form id");
		Check(ApplyKey(c, "iNumCompanions", "3", true) && c.numCompanions == 3,
			"three companions can be authored per vehicle");
		Check(!ApplyKey(c, "iNumCompanions", "4", true)
			&& !ApplyKey(c, "iNumCompanions", "-1", true) && c.numCompanions == 3,
			"invalid passenger counts do not change the profile");
		Check(ApplyKey(c, "fPassenger2FwdOffset", "-73.4", true)
			&& ApplyKey(c, "fPassenger3SideOffset", "-76", true)
			&& Near(c.passengerSeats[1].fwdOffset, -73.4f)
			&& Near(c.passengerSeats[2].sideOffset, -76.0f)
			&& c.passengerSeats[1].positionSet && c.passengerSeats[2].positionSet
			&& Near(c.passengerSeats[0].fwdOffset, 0),
			"indexed seats keep independent transforms");
		Check(ApplyKey(c, "sPassenger2Skeleton", "Creatures/Dog/Skeleton.nif", true)
			&& !strcmp(c.passengerSeats[1].skeleton, "Creatures\\Dog\\Skeleton.nif")
			&& !c.passengerSeats[0].skeleton[0]
			&& ApplyKey(c, "sPassenger2IdleID", "000C12", true)
			&& c.passengerSeats[1].idleLow == 0xC12 && c.passengerSeats[0].idleLow == 0xB38,
			"creature slots retain their own skeleton and idle");
		Check(!ApplyKey(c, "fPassenger0SideOffset", "1", true)
			&& !ApplyKey(c, "fPassenger4SideOffset", "1", true)
			&& !ApplyKey(c, "fPassenger10SideOffset", "1", true)
			&& !ApplyKey(c, "fPassenger2FwdOffset", "nan", true)
			&& !ApplyKey(c, "fPassenger2FwdOffset", "inf", true)
			&& !ApplyKey(c, "fPassenger2FwdOffset", "20000", true)
			&& !ApplyKey(c, "sPassenger2IdleID", "1000000", true)
			&& Near(c.passengerSeats[1].fwdOffset, -73.4f),
			"malformed passenger authoring fails without changing valid seats");
		Check(ApplyKey(c, "sDriverIdleID", "000B48", true)
			&& c.driverIdleLow == 0xB48, "driver idle parses as a low form id");
		Check(ApplyKey(c, "bLivingMount", "1", true) && c.livingMount == 1
			&& ApplyKey(c, "bHorseAppearance", "1", true) && c.horseAppearance == 1
			&& ApplyKey(c, "bHorseTacklessDefault", "1", true)
			&& c.horseTacklessDefault == 1
			&& ApplyKey(c, "bMountRiderAnim", "1", true) && c.mountRiderAnim == 1
			&& ApplyKey(c, "bMountSlopeAlignment", "1", true) && c.mountSlopeAlignment == 1,
			"living mount and horse appearance policy parses");
		Check(ApplyKey(c, "sMountNode", "Saddle", true)
			&& !strcmp(c.mountNode, "Saddle"), "mount socket parses");
		Check(ApplyKey(c, "fMountVisualYaw", "-90", true)
			&& Near(c.mountVisualYaw, -90.0f)
			&& ApplyKey(c, "fMountRiderYaw", "-2.5", true)
			&& Near(c.mountRiderYaw, -2.5f)
			&& ApplyKey(c, "fMountAccel", "180", true)
			&& Near(c.mountAccel, 180.0f)
			&& ApplyKey(c, "fMountTurnRate", "70", true)
			&& Near(c.mountTurnRate, 70.0f)
			&& ApplyKey(c, "fMountRunAnimSpeed", "216.7685", true)
			&& Near(c.mountRunAnimSpeed, 216.7685f)
			&& ApplyKey(c, "fMountRunThreshold", "140", true)
			&& Near(c.mountRunThreshold, 140.0f)
			&& ApplyKey(c, "fMountSprintAnimSpeed", "708.75", true)
			&& Near(c.mountSprintAnimSpeed, 708.75f)
			&& ApplyKey(c, "fMountSprintThreshold", "336", true)
			&& Near(c.mountSprintThreshold, 336.0f)
			&& ApplyKey(c, "fMountCanterAnimSpeed", "381.5", true)
			&& Near(c.mountCanterAnimSpeed, 381.5f)
			&& ApplyKey(c, "fMountCanterThreshold", "260", true)
			&& Near(c.mountCanterThreshold, 260.0f)
			&& ApplyKey(c, "fMountPivotRate", "84.375", true)
			&& Near(c.mountPivotRate, 84.375f)
			&& ApplyKey(c, "fMountMeleeReachMult", "1.5", true)
			&& Near(c.mountMeleeReachMult, 1.5f)
			&& ApplyKey(c, "fMountMeleeConeDegrees", "45", true)
			&& Near(c.mountMeleeCone, 45.0f),
			"living mount motion tuning parses");
		Check(ApplyKey(c, "fPassengerSideOffset", "-76", true)
			&& Near(c.passengerSeats[0].sideOffset, -76.0f), "passenger side offset parses");
		Check(ApplyKey(c, "fPassengerCapsuleSideOffset", "90", true)
			&& c.passengerSeats[0].capsuleSideSet
			&& Near(c.passengerSeats[0].capsuleSideOffset, 90.0f),
			"passenger capsule side offset parses");
		Check(ApplyKey(c, "fPassengerFwdOffset", "-60", true)
			&& Near(c.passengerSeats[0].fwdOffset, -60.0f), "passenger forward offset parses");
		Check(ApplyKey(c, "fPassengerZOffset", "16", true)
			&& Near(c.passengerSeats[0].zOffset, 16.0f), "passenger vertical offset parses");
		Check(ApplyKey(c, "fPassengerYawOffset", "180", true)
			&& Near(c.passengerSeats[0].yawOffset, 180.0f), "passenger yaw offset parses");
		Check(ApplyKey(c, "bHasRadio", "1", true) && c.hasRadio == 1,
			"vehicle radio capability parses");
		Check(c.animatedDoors == 0, "animated doors default off");
		Check(ApplyKey(c, "bAnimatedDoors", "1", true) && c.animatedDoors == 1,
			"animated doors can be enabled per vehicle");
		Check(ApplyKey(c, "bAnimatedDoors", "0", true) && c.animatedDoors == 0,
			"animated doors can be disabled per vehicle");
		Check(ApplyKey(c, "sDoorLeftID", "000B43", true) && c.doorLeftLow == 0xB43,
			"left door prop parses as a low form id");
		Check(ApplyKey(c, "sDoorRightID", "000B44", true) && c.doorRightLow == 0xB44,
			"right door prop parses as a low form id");
		Check(ApplyKey(c, "fDoorHealth", "45", true) && Near(c.doorHealth, 45.0f),
			"door health parses");
		Check(ApplyKey(c, "fSndDoorEnterGain", "0.55", true)
			&& Near(c.sndDoorEnterGain, 0.55f), "door entry gain parses");
		Check(std::string(c.sndDoorLayer) == "none"
			&& ApplyKey(c, "sSndDoorLayer", "Data\\Sound\\fx\\drivables\\foley\\doors\\rusty\\layer\\", true)
			&& std::string(c.sndDoorLayer) == "Data\\Sound\\fx\\drivables\\foley\\doors\\rusty\\layer\\",
			"door layer sound parses and defaults off");
		Check(!c.ignitionOverridesProfile
			&& ApplyKey(c, "bIgnitionOverridesProfile", "1", true)
			&& c.ignitionOverridesProfile == 1, "profile ignition override parses and defaults off");
		Check(ApplyKey(c, "sSndLightsOn", "Data\\Sound\\fx\\drivables\\foley\\lights\\hotrod\\on\\", true)
			&& ApplyKey(c, "sSndLightsOff", "Data\\Sound\\fx\\drivables\\foley\\lights\\hotrod\\off\\", true)
			&& std::string(c.sndLightsOn) == "Data\\Sound\\fx\\drivables\\foley\\lights\\hotrod\\on\\"
			&& std::string(c.sndLightsOff) == "Data\\Sound\\fx\\drivables\\foley\\lights\\hotrod\\off\\",
			"headlight switch sounds parse");
		Check(ApplyKey(c, "sSndBodyKnockFolder", "Data\\Sound\\fx\\drivables\\foley\\knocks\\hotrod\\", true)
			&& ApplyKey(c, "sSndChassisCrashFolder", "Data\\Sound\\fx\\drivables\\foley\\crashes\\medium\\", true)
			&& std::string(c.sndBodyKnock) == "Data\\Sound\\fx\\drivables\\foley\\knocks\\hotrod\\"
			&& std::string(c.sndChassisCrash) == "Data\\Sound\\fx\\drivables\\foley\\crashes\\medium\\",
			"vehicle impact foley folders parse");
		Check(ApplyKey(c, "bDifferentialSteering", "1", true)
			&& c.differentialSteering == 1, "differential steering mode parses");
		Check(ApplyKey(c, "bBalanceSteering", "1", true)
			&& c.balanceSteering == 1, "balance steering mode parses");
		Check(ApplyKey(c, "fDifferentialYawRateLow", "66", true)
			&& Near(c.differentialYawRateLow, 66.0f), "differential yaw rate parses");
		Check(ApplyKey(c, "fCamYawFollowRate", "9", true)
			&& Near(c.camYawFollowRate, 9.0f), "camera yaw follow rate parses");
		Check(Near(c.camRecentreDelay, 2.0f) && Near(c.camRecentreRate, 1.5f) && Near(c.camRecentreMaxRate, 90.0f)
				&& Near(c.padLookDeadzone, 0.15f) && Near(c.padLookRelease, 0.10f),
			"camera recentre defaults");
		Check(ApplyKey(c, "fCamRecentreDelay", "3", true) && ApplyKey(c, "fCamRecentreRate", "2.5", true)
				&& ApplyKey(c, "fCamRecentreMaxRate", "60", true) && ApplyKey(c, "fCamRecentreSpeedMin", "10", true)
				&& ApplyKey(c, "fCamRecentreSpeedFull", "200", true) && Near(c.camRecentreDelay, 3.0f)
				&& Near(c.camRecentreRate, 2.5f) && Near(c.camRecentreMaxRate, 60.0f)
				&& Near(c.camRecentreSpeedMin, 10.0f) && Near(c.camRecentreSpeedFull, 200.0f),
			"camera recentre keys parse per vehicle");
		Check(ApplyKey(c, "fPadLookDeadzone", "0.2", false) && ApplyKey(c, "fPadLookRelease", "0.12", false)
				&& Near(c.padLookDeadzone, 0.2f) && Near(c.padLookRelease, 0.12f)
				&& !ApplyKey(c, "fPadLookDeadzone", "0.3", true),
			"pad look dead zone is global only");
		Check(ApplyKey(c, "fRiderBalanceLimitG", "0.55", true)
			&& Near(c.riderBalanceLimitG, 0.55f), "rider balance limit parses");
		Check(ApplyKey(c, "fRiderBalanceHoldTime", "0.30", true)
			&& Near(c.riderBalanceHoldTime, 0.30f), "rider balance hold time parses");
		Check(ApplyKey(c, "fRiderBalanceMinSpeed", "3.0", true)
			&& Near(c.riderBalanceMinSpeed, 3.0f), "rider balance speed parses");
		Check(ApplyKey(c, "bHopper", "1", true) && c.hopper == 1,
			"hopper mode parses");
		Check(ApplyKey(c, "fHopVelocity", "5.2", true)
			&& Near(c.hopVelocity, 5.2f), "hopper velocity parses");
		Check(ApplyKey(c, "fHopCooldown", "0.2", true)
			&& Near(c.hopCooldown, 0.2f), "hopper cooldown parses");
		Check(!c.detonatesOnShot, "shot detonation defaults off");
		Check(ApplyKey(c, "bDetonatesOnShot", "1", true)
			&& c.detonatesOnShot, "shot detonation capability parses");
		Check(ApplyKey(c, "bHoverBike", "1", true) && c.hoverBike == 1,
			"hoverbike mode parses");
		Config boat;
		Check(ApplyKey(boat, "bBoat", "1", true) && boat.boat
			&& IsMotorized(boat) && !UsesTyreContact(boat) && UsesHullWaterDamage(boat)
			&& !AllowsSyntheticRollover(boat) && !AllowsJumpSlowmo(boat)
			&& HasHeadlights(boat), "boat uses engine, lights and flood services without road physics");
		Check(!Config().boat && UsesTyreContact(Config()), "boat remains opt in");
		Check(c.standingRider == 0 && c.driverSeatSet == 0, "standing rider and driver seat default off");
		Check(ApplyKey(c, "bStandingRider", "1", true) && c.standingRider == 1,
			"standing rider parses");
		Check(ApplyKey(c, "fDriverSeatFwd", "-185", true) && Near(c.driverSeatFwd, -185.0f)
			&& c.driverSeatSet == 1, "driver seat forward parses and arms the seat");
		Check(ApplyKey(c, "fDriverSeatZ", "28.8", true) && Near(c.driverSeatZ, 28.8f),
			"driver seat height parses");
		Check(ApplyKey(c, "sBodyIdleLeftID", "000BB7", true) && c.bodyIdleLeftLow == 0xBB7
			&& ApplyKey(c, "sBodyIdleRightID", "000BB8", true) && c.bodyIdleRightLow == 0xBB8,
			"steer idle variants parse as hex form ids");
		Check(ApplyKey(c, "sDriverIdleLeftID", "47B4A0", true) && c.driverIdleLeftLow == 0x47B4A0
				&& ApplyKey(c, "sDriverIdleRightID", "47B4A1", true) && c.driverIdleRightLow == 0x47B4A1
				&& ApplyKey(c, "fHelmTurn", "18", true) && Near(c.helmTurn, 18.0f)
				&& ApplyKey(c, "fBoatSideGrip", "0.35", true) && Near(c.boatSideGrip, 0.35f),
			"seated driver steer poses, helm turn and boat side grip parse");
		Check(ConfigValueValid("sDriverIdleLeftID", "47B4A0") && ConfigValueValid("sDriverIdleRightID", "47B4A1")
				&& !ConfigValueValid("sDriverIdleLeftID", "zz"),
			"seated driver steer poses pass load validation as hex form ids");
		Check(ApplyKey(c, "fBoatSlipRoll", "1", true) && Near(c.boatSlipRoll, 1.0f) && ApplyKey(c, "fBoatCushion", "0.75", true) && Near(c.boatCushion, 0.75f)
				&& ApplyKey(c, "fBoatCushionHeight", "50", true) && Near(c.boatCushionHeight, 50.0f) && ApplyKey(c, "bBoatAirFan", "1", true) && c.boatAirFan == 1
				&& ConfigValueValid("bBoatAirFan", "1") && ApplyKey(c, "fBoatSpray", "1", true) && Near(c.boatSpray, 1.0f),
			"boat roll, cushion and air fan keys parse");
		Config standing;
		Check(ApplyKey(standing, "bStandingRider", "1", true) && HasExposedRider(standing)
			&& HasCarStorage(standing) && HasHeadlights(standing),
			"a standing rider is exposed on a rig that keeps its storage, dash and lamps");
		Config livery;
		Check(livery.liveryCount == 0 && ApplyKey(livery, "sLiveryIDs", "000BBD,000BBE,000BBF", true)
			&& livery.liveryCount == 3 && livery.liveryLows[2] == 0xBBF
			&& IsLiveryOf(livery, 0x01000BBB, 0x01000BBE) && !IsLiveryOf(livery, 0x01000BBB, 0x01000BBB)
			&& ConfigValueValid("sLiveryIDs", "000BBD,000BBE") && !ConfigValueValid("sLiveryIDs", "000BBD,zz"),
			"liveries are the profile's other base forms");
		Check(c.rotorcraftPresentation == 0
			&& ApplyKey(c, "bRotorcraftPresentation", "1", true)
			&& c.rotorcraftPresentation == 1, "rotorcraft presentation parses and defaults off");
		Check(ApplyKey(c, "fHoverHeight", "34", true)
			&& Near(c.hoverHeight, 34.0f), "hover height parses");
		Check(ApplyKey(c, "fHoverYawRateLow", "70", true)
			&& Near(c.hoverYawRateLow, 70.0f), "hover yaw rate parses");
		Check(ApplyKey(c, "sSndPedal", "Data\\Sound\\fx\\drivables\\bicycle\\pedal_loop.wav", true)
			&& std::string(c.sndPedal) == "Data\\Sound\\fx\\drivables\\bicycle\\pedal_loop.wav",
			"bicycle pedal sound parses");
		Check(ApplyKey(c, "sSndJump", "Data\\Sound\\fx\\drivables\\pogo\\jump\\", true)
			&& std::string(c.sndJump) == "Data\\Sound\\fx\\drivables\\pogo\\jump\\",
			"jump sound folder parses");
		Check(ApplyKey(c, "sSndHoverStrain", "Data\\Sound\\fx\\drivables\\hoverbike\\field_strain.wav", true)
			&& std::string(c.sndHoverStrain) == "Data\\Sound\\fx\\drivables\\hoverbike\\field_strain.wav",
			"hover strain sound parses");
	}
	{
		//bSndRoll means the global switch or the per vehicle capability by section
		//both default to 1, so clearing one proves which field the key routed to
		Config g;
		ApplyKey(g, "bSndRoll", "0", false);
		Check(g.sndRoll == 0 && g.sndRollCap == 1, "bSndRoll in a global section sets the switch");
		Config v;
		ApplyKey(v, "bSndRoll", "0", true);
		Check(v.sndRollCap == 0 && v.sndRoll == 1, "bSndRoll in a vehicle section sets the capability");
	}
	{
		Config c;
		Check(ApplyKey(c, "sWeaponID", "000AE4", false) && c.weaponLow == 0xAE4,
			"form id keys parse as hex");
		Check(ApplyKey(c, "sParkedProxyID", "000B05", true) && c.parkedProxyLow == 0xB05,
			"parked proxy id parses as hex");
		Check(ApplyKey(c, "iHandlingPreset", "1", false) && c.handlingPreset == 1,
			"integer keys parse as base 0");
	}

	Check(TrimConfigToken("  1.5  ") == "1.5", "token trims both ends");
	Check(TrimConfigToken("\t\r\n") == "", "all whitespace trims to empty");
	Check(TrimConfigToken("a b") == "a b", "inner space is kept");

	{
		float f = -1.0f;
		Check(ParseConfigFloat("2.5", f) && Near(f, 2.5f), "float parses");
		Check(!ParseConfigFloat("", f), "empty float is rejected");
		Check(!ParseConfigFloat("abc", f), "garbage float is rejected");
		Check(!ParseConfigFloat("1.5x", f), "trailing junk is rejected");
	}
	{
		UInt32 u = 0;
		Check(ParseConfigUInt("42", 0, u) && u == 42, "decimal uint parses");
		Check(ParseConfigUInt("AE4", 16, u) && u == 0xAE4, "hex uint parses");
		Check(!ParseConfigUInt("-1", 0, u), "negative uint is rejected");
		Check(!ParseConfigUInt("", 0, u), "empty uint is rejected");
		Check(!ParseConfigUInt("1.5", 0, u), "fractional uint is rejected");
		Check(ParseConfigUInt("7.0", 0, u) && u == 7, "whole number written as a float is accepted");
	}

	Check(ConfigValueValid("sPrompt", "press E"), "string key accepts a value");
	Check(!ConfigValueValid("sPrompt", ""), "string key rejects empty");
	Check(ConfigValueValid("sSndDoorLayer", "none")
		&& ConfigValueValid("sSndLightsOn", "Data\\Sound\\fx\\lights\\")
		&& ConfigValueValid("sSndLightsOff", "Data\\Sound\\fx\\lights\\")
		&& ConfigValueValid("sSndGlass", "Data\\Sound\\fx\\glass\\windows\\")
		&& ConfigValueValid("sSndHeadlamp", "Data\\Sound\\fx\\glass\\lamps\\")
		&& ConfigValueValid("sSndBodyKnockFolder", "Data\\Sound\\fx\\knocks\\")
		&& ConfigValueValid("sSndChassisCrashFolder", "Data\\Sound\\fx\\crashes\\"),
		"foley string keys accept runtime paths");
	Check(ConfigValueValid("sHudStyle", "bakelite"), "known hud style accepted");
	Check(ConfigValueValid("sHudStyle", "BAKELITE"), "hud style is case insensitive");
	Check(!ConfigValueValid("sHudStyle", "walnut"), "unknown hud style rejected");
	Check(ConfigValueValid("sHulkID", "000ADC"), "form id validates as hex");
	Check(ConfigValueValid("sParkedProxyID", "000B05"), "parked proxy id validates as hex");
	Check(ConfigValueValid("sPassengerIdleID", "000B38"), "passenger idle id validates as hex");
	Check(ConfigValueValid("sDriverIdleID", "000B48"), "driver idle id validates as hex");
	Check(ConfigValueValid("sDoorLeftID", "000B43"), "door prop id validates as hex");
	Check(!ConfigValueValid("sHulkID", "zzz"), "bad form id rejected");
	Check(ConfigValueValid("iHandlingPreset", "1"), "integer key validates");
	Check(ConfigValueValid("iSpeedUnits", "1"), "speed units validate as an integer");
	Check(ConfigValueValid("iRoadDashboardMode", "2"),
		"road dashboard mode validates as an integer");
	Check(!ConfigValueValid("iHandlingPreset", "1.5"), "fractional integer rejected");
	Check(ConfigValueValid("fMass", "1200"), "float key validates");
	Check(!ConfigValueValid("fMass", "abc"), "garbage float rejected");
	Check(ConfigValueValid("bHornNPCReactions", "1"), "horn npc switch validates");
	Check(ConfigValueValid("fHornNPCReactionRadius", "2000"), "horn npc radius validates");
	Check(!ConfigValueValid("fHornNPCReactionCooldown", "soon"), "bad horn npc cooldown rejected");

	Check(ClusterStyleKnown("chrome") && ClusterStyleKnown("utility"),
		"the other cluster styles are known");

	{
		Config c;
		Check(IsMotorized(c) && !IsPedalBike(c), "a default profile is motorised");
		Config glider;
		glider.hangGlider = glider.motorcycle = 1;
		Check(!IsMotorized(glider) && !HasHeadlights(glider), "gliders do not inherit a motorcycle engine or lights");
		Config compact;
		compact.dynamicsFrontDistance = 10.0f;
		compact.dynamicsRearDistance = 10.0f;
		compact.dynamicsHalfTrack = 6.0f;
		Check(Near(EffectiveDynamicsFrontDistance(compact), 10.0f)
			&& Near(EffectiveDynamicsRearDistance(compact), 10.0f)
			&& Near(EffectiveDynamicsHalfTrack(compact), 6.0f),
			"compact carrier geometry is preserved");
		compact.dynamicsFrontDistance = 0;
		compact.dynamicsRearDistance = -1.0f;
		compact.dynamicsHalfTrack = -1.0f;
		Check(Near(EffectiveDynamicsFrontDistance(compact), 120.0f)
			&& Near(EffectiveDynamicsRearDistance(compact), 90.0f)
			&& Near(EffectiveDynamicsHalfTrack(compact), 70.0f),
			"invalid carrier geometry uses legacy defaults");
		compact.dynamicsHalfTrack = 0;
		Check(Near(EffectiveDynamicsHalfTrack(compact), 0),
			"zero half-track remains a valid centreline footprint");
		Check(!HasExposedRider(c), "a default car has no exposed rider");
		Check(!HasExposedOccupants(c), "a closed car protects its occupants");
		Config buggy;
		Check(ApplyKey(buggy, "bOpenCab", "1", true) && HasExposedOccupants(buggy),
			"an open cab exposes occupants to combat");
		Check(!HasExposedRider(buggy) && HasCarStorage(buggy) && HasHeadlights(buggy)
			&& !SupportsRiderGunPose(buggy) && !UsesRiderAirEnvelope(buggy),
			"combat exposure leaves the buggy's car services and seating intact");
		Check(ApplyKey(buggy, "bOpenCab", "0", true) && !HasExposedOccupants(buggy),
			"closing the cab restores occupant protection");
		Check(!SupportsRiderGunPose(c), "a default car has no rider gun pose");
		Check(HasCarStorage(c) && HasVehicleStorage(c), "a default car has storage");
		Check(HasHeadlights(c), "a default car has headlights");
		Check(UsesTyreSurfaceFx(c), "a default car has tyre surface effects");
		Check(!UsesRiderAirEnvelope(c), "a default car keeps its physical airborne attitude");
		Config mount;
		mount.livingMount = 1;
		Check(!IsMotorized(mount), "a living mount is not motorised");
		Check(HasExposedRider(mount), "a living mount has an exposed rider");
		Check(SupportsRiderGunPose(mount), "a living mount has a rider gun pose");
		Check(!HasCarStorage(mount) && !HasVehicleStorage(mount), "a living mount has no storage");
		Check(!HasHeadlights(mount), "a living mount has no headlights");
		Check(!UsesTyreSurfaceFx(mount), "a living mount has no tyre surface effects");
		c.humanPowered = 1;
		Check(IsPedalBike(c) && !IsMotorized(c), "human powered is a pedal bike");
		Check(!UsesRiderAirEnvelope(c), "a legacy exposed ride keeps its airborne attitude");
		c.oneBody = 1;
		Check(UsesRiderAirEnvelope(c), "a one-body exposed ride limits rider air attitude");
		Config b;
		b.bicycle = 1;
		b.oneBody = 1;
		Check(IsPedalBike(b), "a bicycle that is not a motorcycle is a pedal bike");
		Check(HasExposedRider(b), "a bicycle has an exposed rider");
		Check(SupportsRiderGunPose(b), "a bicycle has a rider gun pose");
		Check(!HasCarStorage(b) && !HasVehicleStorage(b), "a bicycle has no storage");
		Check(!HasHeadlights(b), "a bicycle has no headlights");
		Check(!UsesTyreSurfaceFx(b), "a bicycle has no tyre surface effects");
		b.motorcycle = 1;
		Check(!IsPedalBike(b), "a motorcycle is not a pedal bike");
		Check(HasExposedRider(b), "a motorcycle has an exposed rider");
		Check(SupportsRiderGunPose(b), "a motorcycle has a rider gun pose");
		Check(HasHeadlights(b), "a motorcycle has a headlight without car storage");
		Check(!UsesRiderAirEnvelope(b), "a motorcycle keeps its physical airborne attitude");
		Check(!HasCarStorage(b) && !HasVehicleStorage(b), "a motorcycle has no storage");
		Check(UsesTyreSurfaceFx(b), "a motorcycle has tyre surface effects");
		b.hoverBike = 1;
		Check(!UsesTyreSurfaceFx(b), "a hovering motorcycle has no tyre surface effects");
		Config wheelchair;
		wheelchair.humanPowered = 1;
		Check(HasExposedRider(wheelchair), "a wheelchair has an exposed rider");
		Check(SupportsRiderGunPose(wheelchair), "a wheelchair has a rider gun pose");
		Check(!HasCarStorage(wheelchair) && !HasVehicleStorage(wheelchair), "a wheelchair has no storage");
		Check(!UsesTyreSurfaceFx(wheelchair), "a wheelchair has no tyre surface effects");
		Config hover;
		hover.oneBody = 1;
		hover.hoverBike = 1;
		Check(!UsesRiderAirEnvelope(hover), "a hoverbike uses its own flight attitude");
		Check(!HasHeadlights(hover), "a hoverbike has no car headlights");
		Check(!HasCarStorage(hover) && !HasVehicleStorage(hover), "a hoverbike has no storage");
		Check(!UsesTyreSurfaceFx(hover), "a hover ride has no tyre surface effects");
		Check(SupportsRiderGunPose(hover), "a hoverbike has a rider gun pose");
		hover.hoverRigidFlight = 1;
		hover.rotorcraftPresentation = 1;
		Check(!SupportsRiderGunPose(hover), "a rotorcraft has no rider gun pose");
		Check(HasVehicleStorage(hover) && !HasCarStorage(hover) && !HasHeadlights(hover)
			&& !UsesTyreContact(hover) && !UsesRiderAirEnvelope(hover),
			"rotorcraft cargo does not enable road lighting or ground-vehicle rules");
		Check(ApplyKey(hover, "fCargoLimit", "2000", true) && hover.cargoLimit == 2000,
			"vertibird accepts its approved cargo capacity");
		hover.hoverRigidFlight = 0;
		Check(!HasVehicleStorage(hover), "incomplete rotorcraft profiles retain the hover-bike storage rule");
		Config hopper;
		hopper.humanPowered = 1;
		hopper.hopper = 1;
		Check(SupportsRiderGunPose(hopper), "a hopper has a rider gun pose");
		Check(AllowsJumpSlowmo(c) && !AllowsJumpSlowmo(hopper),
			"hopper rides bypass jump slow motion");
		Check(AllowsFatalFallDamage(c) && !AllowsFatalFallDamage(hopper),
			"hopper rides bypass the generic fatal fall sentinel");
	}
	{
		std::vector<RawConfigKey> keys;
		RawConfigKey k;
		k.section = "Vehicle1"; k.key = "fMass"; k.value = "1200";
		keys.push_back(k);
		Check(RawHasKey(keys, "fMass") && !RawHasKey(keys, "fTopSpeed"),
			"raw key lookup finds only what is present");

		Config c;
		UInt32 unknown = 0, invalid = 0;
		Check(ApplyLoadedKey(c, k, true, unknown, invalid) && Near(c.mass, 1200.0f)
			&& unknown == 0 && invalid == 0, "a valid key applies and counts nothing");

		RawConfigKey bad = k; bad.key = "fNotReal";
		Check(!ApplyLoadedKey(c, bad, true, unknown, invalid) && unknown == 1,
			"an unknown key is counted and not applied");

		RawConfigKey junk = k; junk.value = "abc";
		float before = c.mass;
		Check(!ApplyLoadedKey(c, junk, true, unknown, invalid) && invalid == 1
			&& Near(c.mass, before), "an invalid value is counted and leaves the field alone");
		RawConfigKey passenger = k;
		passenger.key = "iNumCompanions"; passenger.value = "3";
		Check(ApplyLoadedKey(c, passenger, true, unknown, invalid) && c.numCompanions == 3,
			"loaded passenger capacity accepts three seats");
		passenger.value = "4";
		Check(!ApplyLoadedKey(c, passenger, true, unknown, invalid) && c.numCompanions == 3,
			"loaded passenger capacity rejects overflow without changing the profile");
		passenger.key = "sPassenger2IdleID"; passenger.value = "000C13";
		Check(ApplyLoadedKey(c, passenger, true, unknown, invalid)
			&& c.passengerSeats[1].idleLow == 0xC13, "loaded indexed idle accepts hexadecimal letters");
		passenger.key = "sPassengerSkeleton"; passenger.value = "Creatures/Dog/Skeleton.nif";
		Check(ApplyLoadedKey(c, passenger, true, unknown, invalid)
			&& !strcmp(c.passengerSeats[0].skeleton, "Creatures\\Dog\\Skeleton.nif"),
			"loaded creature skeleton stays a normalized model path");
		passenger.key = "fPassenger3FwdOffset"; passenger.value = "-73.4";
		Check(ApplyLoadedKey(c, passenger, true, unknown, invalid)
			&& Near(c.passengerSeats[2].fwdOffset, -73.4f), "loaded third seat accepts signed offsets");
		passenger.key = "sPassenger3CreatureIdleID"; passenger.value = "000C12";
		Check(ApplyLoadedKey(c, passenger, true, unknown, invalid)
			&& c.passengerCreatureSeats[2].idleLow == 0xC12 && c.passengerSeats[2].idleLow == 0,
			"loaded creature alternative keeps its own idle");
		passenger.key = "sPassenger3CreatureSkeleton"; passenger.value = "Creatures/Dog/Skeleton.nif";
		Check(ApplyLoadedKey(c, passenger, true, unknown, invalid)
			&& !strcmp(c.passengerCreatureSeats[2].skeleton, "Creatures\\Dog\\Skeleton.nif")
			&& !c.passengerSeats[2].skeleton[0], "loaded creature alternative preserves the human slot");
		passenger.key = "fPassenger3CreatureZOffset"; passenger.value = "31";
		Check(ApplyLoadedKey(c, passenger, true, unknown, invalid)
			&& Near(c.passengerCreatureSeats[2].zOffset, 31) && c.passengerCreatureSeats[2].positionSet
			&& Near(c.passengerSeats[2].zOffset, 0), "loaded creature alternative has its own position");
		passenger.value = "nan";
		Check(!ApplyLoadedKey(c, passenger, true, unknown, invalid)
			&& Near(c.passengerCreatureSeats[2].zOffset, 31), "malformed alternative offset preserves its valid value");
	}
	{
		Config c;
		UInt32 unknown = 0, invalid = 0;
		Check(!strcmp(c.floatingPassengerSkeletons, "Creatures\\Eyebot\\Skeleton.nif,NVDLC04\\Creatures\\NVDLC04EdeClone\\skeleton.nif,NVDLC04\\Creatures\\NVDLC04EdeClone\\skeleton_Low.nif") && c.floatingPassengerZOffset == 0,
			"floating passengers default to the eyebot and both lonesome road ed-e skeletons at seat height");
		RawConfigKey floating = {"Config", "sFloatingPassengerSkeletons", "Creatures\\Eyebot\\Skeleton.nif,Creatures\\Robobrain\\Skeleton.nif"};
		Check(ApplyLoadedKey(c, floating, false, unknown, invalid)
				&& !strcmp(c.floatingPassengerSkeletons, "Creatures\\Eyebot\\Skeleton.nif,Creatures\\Robobrain\\Skeleton.nif"),
			"floating passenger list accepts several skeletons");
		floating.value = "";
		Check(ApplyLoadedKey(c, floating, false, unknown, invalid) && !c.floatingPassengerSkeletons[0],
			"an empty floating passenger list turns floating off");
		floating.value = std::string(300, 'a');
		Check(!ApplyLoadedKey(c, floating, false, unknown, invalid) && !c.floatingPassengerSkeletons[0],
			"an overlong floating passenger list is refused");
		RawConfigKey height = {"Config", "fFloatingPassengerZOffset", "-14.5"};
		Check(ApplyLoadedKey(c, height, false, unknown, invalid) && Near(c.floatingPassengerZOffset, -14.5f),
			"floating passenger height applies a signed offset");
		height.value = "5000";
		Check(!ApplyLoadedKey(c, height, false, unknown, invalid) && Near(c.floatingPassengerZOffset, -14.5f),
			"floating passenger height refuses an absurd offset");
		Check(ConfigValueValid("sFloatingPassengerSkeletons", "Creatures\\Eyebot\\Skeleton.nif")
				&& ConfigValueValid("fFloatingPassengerZOffset", "8") && !ConfigValueValid("fFloatingPassengerZOffset", "x"),
			"floating passenger keys validate");
		unsigned before = unknown;
		floating.section = "Vehicle1";
		ApplyLoadedKey(c, floating, true, unknown, invalid);
		Check(unknown == before + 1, "the floating passenger skeleton list is global only");
		height.section = "Vehicle1";
		height.value = "22";
		Check(ApplyLoadedKey(c, height, true, unknown, invalid) && Near(c.floatingPassengerZOffset, 22)
				&& unknown == before + 1,
			"a vehicle section carries its own floating passenger height");
	}
	{
		Config c;
		UInt32 unknown = 0, invalid = 0;
		RawConfigKey timer = { "Horses", "fHorseDroppingsMinSeconds", "360" };
		Check(ApplyLoadedKey(c, timer, false, unknown, invalid)
			&& Near(c.horseDroppingsMinSeconds, 360) && unknown == 0 && invalid == 0,
			"loaded horse minimum accepts a non-default interval above one second");
		timer.key = "fHorseDroppingsMaxSeconds"; timer.value = "600";
		Check(ApplyLoadedKey(c, timer, false, unknown, invalid)
			&& Near(c.horseDroppingsMaxSeconds, 600), "loaded horse maximum applies its configured interval");
		for (const char* value : { "29", "7201", "nan", "garbage" }) {
			timer.value = value;
			Check(!ApplyLoadedKey(c, timer, false, unknown, invalid)
				&& Near(c.horseDroppingsMaxSeconds, 600) && unknown == 0,
				"bad horse intervals are invalid values, preserve the old setting and stay recognized");
		}
		Check(invalid == 4, "each invalid horse interval is counted once");
		timer.key = "fHorseDroppingsTypo"; timer.value = "600";
		Check(!ApplyLoadedKey(c, timer, false, unknown, invalid) && unknown == 1,
			"an actual horse setting typo remains unknown");
		RawConfigKey seat = { "Vehicle7", "fPassenger2Typo", "12" };
		Check(!ApplyLoadedKey(c, seat, true, unknown, invalid) && unknown == 2,
			"an unrecognized passenger suffix remains unknown");
		seat.key = "fPassenger2FwdOffset"; seat.value = "garbage";
		Check(!ApplyLoadedKey(c, seat, true, unknown, invalid) && unknown == 2 && invalid == 5,
			"a malformed recognized passenger value is invalid, not unknown");
		RawConfigKey group = { "Vehicle21", "sTrafficGroup", "Horse" };
		Check(ApplyLoadedKey(c, group, true, unknown, invalid) && !strcmp(c.trafficGroup, "Horse"),
			"a profile names its traffic group");
		for (const char* value : { "", "Horse:8", "Two Words", "ThirtyTwoCharactersIsTooLongOkay" }) {
			group.value = value;
			Check(!ApplyLoadedKey(c, group, true, unknown, invalid) && !strcmp(c.trafficGroup, "Horse")
				&& unknown == 2, "a malformed traffic group is invalid and keeps the old group");
		}
		group.section = "Config"; group.value = "Bicycle";
		Check(!ApplyLoadedKey(c, group, false, unknown, invalid) && unknown == 3
			&& !strcmp(c.trafficGroup, "Horse"), "the traffic group belongs to vehicle sections only");
	}
	{
		Config c;
		UInt32 unknown = 0, invalid = 0;
		for (const char* key : { "bHeapWatch", "iHeapWatchBlocks", "bViewAudit", "bViewAuditQuit",
			"sViewAuditOnly", "bRefQuarantine", "bPackageLoadWatch", "bFixSavedSearchPackages" }) {
			RawConfigKey option = { "Advanced", key, "1" };
			if (option.key == "iHeapWatchBlocks") option.value = "4000";
			if (option.key == "sViewAuditOnly") option.value = "";
			Check(ApplyLoadedKey(c, option, false, unknown, invalid) && unknown == 0 && invalid == 0,
				"module-owned advanced option is recognized, including an empty audit filter");
		}
		RawConfigKey option = { "Advanced", "sViewAuditOnly", "Vehicle7,Vehicle40" };
		Check(ApplyLoadedKey(c, option, false, unknown, invalid), "audit filter accepts vehicle section names");
		option.key = "iHeapWatchBlocks"; option.value = "garbage";
		Check(!ApplyLoadedKey(c, option, false, unknown, invalid) && invalid == 1 && unknown == 0,
			"malformed module numeric settings still report invalid values");
		option.key = "bHeapWatch"; option.value = "1"; option.section = "Vehicle7";
		Check(!ApplyLoadedKey(c, option, true, unknown, invalid) && unknown == 1,
			"advanced diagnostic settings are not accepted on vehicles");
		option.section = "Horses";
		Check(!ApplyLoadedKey(c, option, false, unknown, invalid) && unknown == 2,
			"advanced diagnostic settings are not accepted in unrelated global sections");
	}
	{
		//the validator only warns, so the log calls are the observable behaviour
		Config good;
		good.mass = 1200.0f;
		good.dynamicsFrontDistance = 128.0f;
		good.dynamicsRearDistance = 80.0f;
		good.dynamicsCGHeight = 42.0f;
		good.engineTorque = 228.0f;
		g_logCount = 0;
		ValidateLoadedProfile("good", good);
		Check(g_logCount == 0, "a sane profile validates silently");
		Config livingMount;
		livingMount.livingMount = 1;
		livingMount.mountRiderAnim = 1;
		g_logCount = 0;
		ValidateLoadedProfile("living-mount", livingMount);
		Check(g_logCount == 0, "a sane living mount validates silently");
		Config nonMountAppearance = good;
		nonMountAppearance.horseAppearance = 1;
		g_logCount = 0;
		ValidateLoadedProfile("non-mount-appearance", nonMountAppearance);
		Check(g_logCount >= 1, "horse appearance requires a living mount");
		Config wildAppearance = livingMount;
		wildAppearance.horseAppearance = 1;
		wildAppearance.horseTacklessDefault = 1;
		g_logCount = 0;
		ValidateLoadedProfile("wild-horse-appearance", wildAppearance);
		Check(g_logCount == 0, "a wild living mount can default to tackless");
		Config badAppearance = wildAppearance;
		badAppearance.horseTacklessDefault = 2;
		g_logCount = 0;
		ValidateLoadedProfile("bad-horse-appearance", badAppearance);
		Check(g_logCount >= 1, "horse appearance flags reject unknown modes");
		Config badRunMount = livingMount;
		badRunMount.mountRunAnimSpeed = 216.7685f;
		badRunMount.mountRunThreshold = 0;
		g_logCount = 0;
		ValidateLoadedProfile("bad-run-mount", badRunMount);
		Check(g_logCount >= 1, "a living mount requires paired run gait tuning");
		Config badSprintMount = livingMount;
		badSprintMount.mountSprintAnimSpeed = 708.75f;
		badSprintMount.mountSprintThreshold = 0;
		g_logCount = 0;
		ValidateLoadedProfile("bad-sprint-mount", badSprintMount);
		Check(g_logCount >= 1, "a living mount requires paired sprint gait tuning");
		livingMount.oneBody = 1;
		g_logCount = 0;
		ValidateLoadedProfile("bad-living-mount", livingMount);
		Check(g_logCount >= 1, "a living mount rejects vehicle body modes");

		Config bad = good;
		bad.mass = 0;
		g_logCount = 0;
		ValidateLoadedProfile("bad", bad);
		Check(g_logCount >= 1, "a non-positive mass is reported");

		Config bad2 = good;
		bad2.dynamicsCGHeight = 0;
		g_logCount = 0;
		ValidateLoadedProfile("bad2", bad2);
		Check(g_logCount >= 1, "a non-positive cg height is reported");

		Config bad3 = good;
		bad3.recoveryCooldown = -1.0f;
		g_logCount = 0;
		ValidateLoadedProfile("bad3", bad3);
		Check(g_logCount >= 1, "a negative recovery cooldown is reported");
		Config badDoorGain = good;
		badDoorGain.sndDoorEnterGain = 1.1f;
		g_logCount = 0;
		ValidateLoadedProfile("bad-door-gain", badDoorGain);
		Check(g_logCount >= 1, "an excessive door entry gain is reported");
		Config badIgnitionOverride = good;
		badIgnitionOverride.ignitionOverridesProfile = 2;
		g_logCount = 0;
		ValidateLoadedProfile("bad-ignition-override", badIgnitionOverride);
		Check(g_logCount >= 1, "an invalid ignition override flag is reported");

		Config badWidth = good;
		badWidth.wheelHalfWidthF = badWidth.wheelRadF + 1.0f;
		g_logCount = 0;
		ValidateLoadedProfile("bad-width", badWidth);
		Check(g_logCount >= 1, "a tyre wider than its radius is reported");

		Config badCap = good;
		badCap.wheelPresentationCap = 46.0f;
		g_logCount = 0;
		ValidateLoadedProfile("bad-cap", badCap);
		Check(g_logCount >= 1, "an excessive wheel presentation cap is reported");
		Config badVisualDroop = good;
		badVisualDroop.wheelTravelDownF = 2.0f;
		g_logCount = 0;
		ValidateLoadedProfile("bad-visual-droop", badVisualDroop);
		Check(g_logCount >= 1, "unpaired visual wheel droop is reported");
		Config badRenderShadow = good;
		badRenderShadow.suspensionRenderShadow = 2;
		g_logCount = 0;
		ValidateLoadedProfile("bad-render-shadow", badRenderShadow);
		Check(g_logCount >= 1, "an invalid render shadow switch is reported");
		Config badContactAuthority = good;
		badContactAuthority.suspensionContactAuthority = 2;
		g_logCount = 0;
		ValidateLoadedProfile("bad-contact-authority", badContactAuthority);
		Check(g_logCount >= 1, "an invalid contact authority switch is reported");
		Config badLoadConservation = good;
		badLoadConservation.conservePartialTireLoad = 2;
		g_logCount = 0;
		ValidateLoadedProfile("bad-load-conservation", badLoadConservation);
		Check(g_logCount >= 1, "an invalid partial tyre load switch is reported");
		Config incompleteLoadConservation = good;
		incompleteLoadConservation.conservePartialTireLoad = 1;
		g_logCount = 0;
		ValidateLoadedProfile("incomplete-load-conservation", incompleteLoadConservation);
		Check(g_logCount >= 1, "partial tyre load conservation requires authority");
		Config badPartialRecovery = good;
		badPartialRecovery.partialSupportRecovery = 2;
		g_logCount = 0;
		ValidateLoadedProfile("bad-partial-recovery", badPartialRecovery);
		Check(g_logCount >= 1, "an invalid partial support recovery switch is reported");
		Config incompletePartialRecovery = good;
		incompletePartialRecovery.partialSupportRecovery = 1;
		g_logCount = 0;
		ValidateLoadedProfile("incomplete-partial-recovery", incompletePartialRecovery);
		Check(g_logCount >= 1, "partial support recovery requires load coupling");
		Config badBumpStop = good;
		badBumpStop.suspensionBumpStop = 2;
		g_logCount = 0;
		ValidateLoadedProfile("bad-bump-stop", badBumpStop);
		Check(g_logCount >= 1, "an invalid bump-stop switch is reported");
		Config badCoupledBody = good;
		badCoupledBody.suspensionCoupledBody = 2;
		g_logCount = 0;
		ValidateLoadedProfile("bad-coupled-body", badCoupledBody);
		Check(g_logCount >= 1, "an invalid coupled suspension switch is reported");
		Config badWrenchLimit = good;
		badWrenchLimit.suspensionWrenchLimit = 2;
		g_logCount = 0;
		ValidateLoadedProfile("bad-wrench-limit", badWrenchLimit);
		Check(g_logCount >= 1, "an invalid suspension wrench switch is reported");

		Config incompleteContactAuthority = good;
		incompleteContactAuthority.suspensionContactAuthority = 1;
		g_logCount = 0;
		ValidateLoadedProfile("incomplete-contact-authority", incompleteContactAuthority);
		Check(g_logCount >= 1, "contact authority rejects implicit asset travel");

		Config contactAuthority = good;
		contactAuthority.suspensionContactAuthority = 1;
		contactAuthority.suspensionRenderShadow = 1;
		contactAuthority.havokDrive = 1;
		contactAuthority.oneBody = 1;
		contactAuthority.nodeWheels = 1;
		contactAuthority.wheelHalfWidthF = 8.0f;
		contactAuthority.wheelHalfWidthR = 8.0f;
		contactAuthority.springCompressionF = 18.0f;
		contactAuthority.springCompressionR = 18.0f;
		contactAuthority.springDroopF = 18.0f;
		contactAuthority.springDroopR = 18.0f;
		contactAuthority.wheelTravelDownF = 6.0f;
		contactAuthority.wheelTravelDownR = 6.0f;
		contactAuthority.suspensionWrenchLimit = 1;
		contactAuthority.hkSuspAngularAccel = 120.0f;
		contactAuthority.hkSuspAngularSpeed = 90.0f;
		Check(UsesSuspensionContactAuthority(contactAuthority),
			"complete contact authority is behavioural");
		contactAuthority.conservePartialTireLoad = 1;
		Check(UsesPartialTireLoadConservation(contactAuthority),
			"partial tyre load conservation is behavioural with authority");
		contactAuthority.partialSupportRecovery = 1;
		Check(UsesPartialSupportRecovery(contactAuthority),
			"partial support recovery is behavioural with coupled load");
		contactAuthority.suspensionWrenchLimit = 0;
		Check(!UsesSuspensionContactAuthority(contactAuthority),
			"contact authority fails closed without its wrench limiter");
		Check(!UsesPartialTireLoadConservation(contactAuthority),
			"partial tyre load conservation fails closed with authority");
		Check(!UsesPartialSupportRecovery(contactAuthority),
			"partial support recovery fails closed with authority");
		contactAuthority.suspensionWrenchLimit = 1;
		contactAuthority.springDroopR = -1.0f;
		Check(!UsesSuspensionContactAuthority(contactAuthority),
			"incomplete contact authority fails closed");
		contactAuthority.springDroopR = 18.0f;
		contactAuthority.wheelTravelDownR = -1.0f;
		Check(!UsesSuspensionContactAuthority(contactAuthority),
			"contact authority requires paired visual droop");
		contactAuthority.wheelTravelDownR = 6.0f;
		contactAuthority.suspensionBumpStop = 1;
		contactAuthority.wheelTravelUpF = 8.0f;
		contactAuthority.wheelTravelUpR = 8.0f;
		contactAuthority.wheelBumpStartF = 2.25f;
		contactAuthority.wheelBumpStartR = 5.5f;
		Check(UsesSuspensionBumpStop(contactAuthority),
			"soft bump onset remains separate from hard render travel");
		contactAuthority.suspensionCoupledBody = 1;
		Check(UsesSuspensionCoupledBody(contactAuthority),
			"coupled body requires the complete bump authority");
		contactAuthority.suspensionBumpStop = 0;
		Check(!UsesSuspensionCoupledBody(contactAuthority),
			"coupled body fails closed without its bump actuator");
		contactAuthority.suspensionBumpStop = 1;
		contactAuthority.springCompressionR = 7.5f;
		Check(!UsesSuspensionBumpStop(contactAuthority),
			"bump stop rejects physical travel inside the render envelope");

		Config doors = good;
		doors.animatedDoors = 1;
		doors.doorLeftLow = 0xB43;
		doors.doorRightLow = 0xB44;
		doors.doorHealth = 45.0f;
		g_logCount = 0;
		ValidateLoadedProfile("doors", doors);
		Check(g_logCount == 0, "paired detachable doors validate silently");

		doors.doorRightLow = 0;
		g_logCount = 0;
		ValidateLoadedProfile("left-door", doors);
		Check(g_logCount == 0, "a car with only a left door validates silently");
		doors.doorLeftLow = 0;
		doors.doorRightLow = 0xB44;
		g_logCount = 0;
		ValidateLoadedProfile("right-door", doors);
		Check(g_logCount == 0, "a car with only a right door validates silently");

		Config chair = good;
		chair.differentialSteering = 1;
		g_logCount = 0;
		ValidateLoadedProfile("chair", chair);
		Check(g_logCount == 0, "a differential steering profile validates silently");

		chair.bicycle = 1;
		g_logCount = 0;
		ValidateLoadedProfile("chair-bike", chair);
		Check(g_logCount >= 1, "differential steering rejects single-track profiles");

		Config balance = good;
		balance.balanceSteering = 1;
		g_logCount = 0;
		ValidateLoadedProfile("balance-car", balance);
		Check(g_logCount >= 1, "balance steering rejects multi-track profiles");

		Config riderBalance = good;
		riderBalance.bicycle = 1;
		riderBalance.engineTorque = 45;
		riderBalance.riderBalanceLimitG = 0.55f;
		g_logCount = 0;
		ValidateLoadedProfile("rider-balance", riderBalance);
		Check(g_logCount == 0, "exposed rider balance profile validates silently");

		riderBalance.bicycle = 0;
		g_logCount = 0;
		ValidateLoadedProfile("rider-balance-car", riderBalance);
		Check(g_logCount >= 1, "rider balance rejects enclosed vehicles");

		Config hopper = good;
		hopper.hopper = 1;
		hopper.humanPowered = 1;
		hopper.engineTorque = 45;
		hopper.rigidDeck = 1;
		hopper.riderBalanceLimitG = 0.55f;
		g_logCount = 0;
		ValidateLoadedProfile("hopper", hopper);
		Check(g_logCount == 0, "a hopper profile validates silently");

		hopper.havokDrive = 1;
		g_logCount = 0;
		ValidateLoadedProfile("hopper-havok", hopper);
		Check(g_logCount >= 1, "hopper rejects havok drive");

		Config hover = good;
		hover.hoverBike = 1;
		hover.rigidDeck = 1;
		hover.motorcycle = 1;
		hover.riderBalanceLimitG = 0.55f;
		g_logCount = 0;
		ValidateLoadedProfile("hover", hover);
		Check(g_logCount == 0, "a hoverbike profile validates silently");
		Check(!UsesRotorcraftPresentation(hover),
			"a hoverbike does not inherit rotorcraft presentation");
		hover.rotorcraftPresentation = 1;
		g_logCount = 0;
		ValidateLoadedProfile("rotorcraft-without-flight", hover);
		Check(g_logCount >= 1, "rotorcraft presentation requires rigid hover flight");
		hover.hoverRigidFlight = 1;
		g_logCount = 0;
		ValidateLoadedProfile("rotorcraft", hover);
		Check(g_logCount == 0 && UsesRotorcraftPresentation(hover),
			"rigid rotorcraft opts into its presentation path");
		hover.hoverHeight = 150;
		g_logCount = 0;
		ValidateLoadedProfile("rotorcraft-height", hover);
		Check(g_logCount == 0, "rotorcraft accepts aircraft hover clearance above the bike limit");
		hover.rotorcraftPresentation = 0; hover.vtol = 1;
		g_logCount = 0;
		ValidateLoadedProfile("saucer-height", hover);
		Check(g_logCount == 0, "non-rotor VTOL accepts the same aircraft clearance");
		hover.hoverHeight = 7;
		g_logCount = 0;
		ValidateLoadedProfile("saucer-low-height", hover);
		Check(g_logCount >= 1, "VTOL still rejects insufficient ground clearance");
		hover.hoverHeight = 150; hover.vtol = 0;
		g_logCount = 0;
		ValidateLoadedProfile("bike-high-height", hover);
		Check(g_logCount >= 1, "a regular hoverbike still warns above its height limit");
		hover.hoverHeight = 32; hover.rotorcraftPresentation = 1;

		hover.rotorcraftPresentation = 2;
		g_logCount = 0;
		ValidateLoadedProfile("rotorcraft-flag", hover);
		Check(g_logCount >= 1 && !UsesRotorcraftPresentation(hover),
			"rotorcraft presentation rejects non-boolean values");
		hover.rotorcraftPresentation = 0;
		Check(!UsesTyreContact(hover) && !AllowsSyntheticRollover(hover)
			&& UsesSelfRightingAttitude(hover) && UsesStabilizedAttitude(hover),
			"hoverbike selects the stabilised contact model");
		Check(UsesTyreContact(good) && AllowsSyntheticRollover(good)
			&& !UsesSelfRightingAttitude(good) && !UsesStabilizedAttitude(good),
			"wheeled vehicle retains tyre contact and rollover");
		Check(!UsesTyreContact(hopper) && AllowsSyntheticRollover(hopper)
			&& UsesSelfRightingAttitude(hopper) && !UsesStabilizedAttitude(hopper),
			"hopper remains self-righting without tyre contact");

		Config guarded = good;
		guarded.nodeWheels = 1;
		guarded.wheelHalfWidthF = 10.0f;
		guarded.wheelHalfWidthR = 10.0f;
		Check(UsesWheelWidthGuard(guarded), "measured car tyre geometry enables the wheel guard");
		Config excluded = guarded;
		excluded.bicycle = 1;
		Check(!UsesWheelWidthGuard(excluded), "bicycle cannot enable the wheel guard");
		excluded = guarded;
		excluded.motorcycle = 1;
		Check(!UsesWheelWidthGuard(excluded), "motorcycle cannot enable the wheel guard");
		excluded = guarded;
		excluded.humanPowered = 1;
		Check(!UsesWheelWidthGuard(excluded), "human-powered ride cannot enable the wheel guard");
		excluded = guarded;
		excluded.differentialSteering = 1;
		Check(!UsesWheelWidthGuard(excluded), "wheelchair steering cannot enable the wheel guard");
		excluded = guarded;
		excluded.hoverBike = 1;
		Check(!UsesWheelWidthGuard(excluded), "hoverbike cannot enable the wheel guard");
		excluded = guarded;
		excluded.hoverRigidFlight = 1;
		Check(!UsesWheelWidthGuard(excluded), "rigid flight cannot enable the wheel guard");
		excluded = guarded;
		excluded.nodeWheels = 0;
		Check(!UsesWheelWidthGuard(excluded), "vertibird cannot enable the wheel guard");
		excluded = guarded;
		excluded.wheelHalfWidthR = 0;
		Check(!UsesWheelWidthGuard(excluded), "wheel guard requires both measured axle widths");
		excluded = guarded;
		excluded.wheelHalfWidthF = excluded.wheelRadF + 1.0f;
		Check(!UsesWheelWidthGuard(excluded), "invalid tyre geometry cannot enable the wheel guard");

		Config rideDatum;
		Check(!UsesCoupledRideDatum(rideDatum),
			"legacy proxy vehicle keeps independent ride calibration");
		rideDatum.oneBody = 1;
		Check(!UsesCoupledRideDatum(rideDatum),
			"one-body profile without havok keeps independent calibration");
		rideDatum.havokDrive = 1;
		Check(UsesCoupledRideDatum(rideDatum),
			"havok one-body vehicle uses one chassis ride datum");
		Config thinRide;
		thinRide.bicycle = 1;
		Check(UsesCoupledRideDatum(thinRide),
			"single-track vehicle retains coupled ride calibration");
		Config tandemRide;
		tandemRide.tandemRear = 1;
		Check(UsesCoupledRideDatum(tandemRide),
			"tandem vehicle retains coupled ride calibration");

		hover.havokDrive = 1;
		g_logCount = 0;
		ValidateLoadedProfile("hover-havok", hover);
		Check(g_logCount >= 1, "hoverbike rejects havok drive");
	}

	printf("%s\n", failures ? "HARNESS FAIL" : "HARNESS PASS");
	return failures ? 1 : 0;
}
