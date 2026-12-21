#!/usr/bin/env python3

import configparser
import json
import math
import re
import sys
from pathlib import Path
from validate_aircraft_handling import validate_aircraft_handling
from validate_route_access import validate_profile_route_classes


ROOT = Path(__file__).resolve().parents[1]
INI = ROOT / "config" / "NewVegasDrivables.ini"
_core = (ROOT / "dynamics" / "DynamicsCore.h").read_text(encoding="utf-8")
MAX_GEARS = int(re.search(r"kMaxGears = (\d+)", _core).group(1))
SOURCE = ROOT / "drivables" / "ConfigDocument.cpp"
CONFIG_KEYS_SOURCE = ROOT / "drivables" / "ConfigKeys.cpp"
OLD_RUSTY_CLEARANCE = ROOT / "assets" / "work" / "old-rusty-car" / "wheel_well_clearance_report.json"

PROFILE_KEYS = {
    "sForm", "sProxyID", "bHavokDrive", "bHasRadio",
    "fMass", "fDynamicsFrontDistance", "fDynamicsRearDistance",
    "fDynamicsHalfTrack", "fDynamicsCGHeight", "fDynamicsInertiaScale",
    "fSuspensionLoadBlend", "fTireLoadSensitivity",
    "fTireCornerStiffnessF", "fTireCornerStiffnessR", "fDiffLock",
    "fClutchEngage", "fEngineTorque", "fBrakeTorque", "iGears",
    "fTopSpeed", "fReverseMax", "fPower", "fBoostPower", "bBoost",
    "MaxForceXPrime", "MaxForceYPrime", "fGripSoft", "fGripHard",
    "fGripMetal", "fGripWood", "fRackInputRate", "fRackCenterRate",
    "fSteerLateralG", "fSteerHighSpeedG", "fSteerBlendStart",
    "fSteerBlendEnd", "fSteerHighSpeedRate", "SteerMax", "SteerMin",
    "wheelRadiusUnitF", "wheelRadiusUnitR", "restLengthF", "restLengthR",
    "springTravelF", "springTravelR", "springStiffnessF",
    "springStiffnessR", "damperStiffnessF", "damperStiffnessR",
    "WheelUpF", "WheelUpR", "WheelTravelUpF", "WheelTravelUpR",
    "fChassisPitchFrequency", "fChassisPitchDamping",
    "fChassisPitchBumpScale", "fRideFrequencyHz", "fRideDampingRatio",
    "fSprungLoadAuthority", "fRollCentreDrop", "bTractionControl",
    "fFuelCap", "fFuelBase", "bFuel",
    "fCrashDamageMult", "fProbeFrontPosX", "fProbeFrontPosZ",
    "fProbeRearPosX", "fProbeRear2PosX", "fProbeRearPosZ",
    "fProbeHalfWidth", "fProbeHeight", "fProbeDepthTolerance",
    "camVelMin", "camVelMax", "camDistMin", "camOffsetZ",
    "fSeatZOffset", "fSeatFwdOffset", "fSeat1stFwd", "fSeat1stZ",
    "fSeat1stCameraZOffset", "fExitSideOffset", "bHasSndRoll",
    "bHasSndPitch", "bHasSndIdle", "sPrompt",
    "bDirectDrive", "fEngineIdleRPM", "fEngineRedlineRPM", "fFinalDrive",
    "fGearRatio1", "fGearRatio2", "fGearRatio3", "fGearRatio4",
    "fGearRatio5", "fGearRatio6", "fLimiterShiftDwell", "fReverseGovernorGain",
    "fReverseRatio", "fShiftCooldown", "fShiftDownRPM", "fShiftDownTime",
    "fShiftUpFullRPM", "fShiftUpLightRPM", "fShiftUpTime",
}

#optional per-vehicle keys, string-typed, validated by validate_value_shapes via ConfigValueValid
OPTIONAL_SOUND_KEYS = {
    "sSndDoorEnter", "sSndDoorExit", "sSndDoorLayer", "sSndIgnition", "sSndDisengage",
    "sSndClutch", "sSndHorn", "sSndHornLoop", "sSndLightsOn", "sSndLightsOff", "sSndSuspensionFolder", "sSndBump",
    "sSndHardBump", "sSndLanding", "sSndJump", "sSndCrash", "sSndRollHard",
    "sSndRollSoft", "sSndSkidHard", "sSndSkidSoft", "sSndPedal",
    "sSndFreewheel", "sSndBrake", "sSndGrind", "sSndGrindLand", "sSndGrindExit", "sSndHoverStrain", "sSndTyrePop", "sSndGlass", "sSndHeadlamp",
    "sSndBodyKnockFolder", "sSndChassisCrashFolder", "sSndHoodTear", "sSndDoorTear",
    "sSndTurretGun", "sSndTurretReload", "sSndTurretTraverse",
    "sSndGearTravel", "sSndGearLock", "sSndGunLoop", "sSndGunShot",
    "sSndTractorBeam", "sSndAbduct",
}

DOOR_PROFILES = {
    "Vehicle2": (0x000B3B, 0x000B3C, 45.0),
    "Vehicle7": (0x000B3D, 0x000B3E, 45.0),
    "Vehicle10": (0x000B3F, 0x000B40, 45.0),
    "Vehicle11": (0x000B41, 0x000B42, 80.0),
    "Vehicle55": (0x000CF9, 0x000CFA, 80.0),
    "Vehicle56": (0x000D16, 0x000D17, 80.0),
    "Vehicle13": (0x000B43, 0x000B44, 45.0),
    "Vehicle57": (0x000B43, 0x000B44, 45.0),
    "Vehicle14": (0x000B9B, 0x000BAA, 45.0),
    "Vehicle16": (0x000B45, 0x000B46, 45.0),
    "Vehicle43": (0x000C8E, 0x000C8F, 45.0),
    "Vehicle44": (0x000C93, 0x000C94, 45.0),
}

WHEEL_GUARD_PROFILES = {
    "Vehicle1", "Vehicle2", "Vehicle7", "Vehicle9", "Vehicle10",
    "Vehicle11", "Vehicle13", "Vehicle57", "Vehicle14", "Vehicle15", "Vehicle16", "Vehicle43", "Vehicle44", "Vehicle46", "Vehicle49", "Vehicle55", "Vehicle56",
    "Vehicle58",
}
SUSPENSION_SHADOW_PROFILES = {"Vehicle1", "Vehicle2", "Vehicle7", "Vehicle13", "Vehicle57"}
ROLLING_TYRE_PROFILES = {
    "Vehicle1", "Vehicle2", "Vehicle7", "Vehicle9", "Vehicle10", "Vehicle11", "Vehicle13", "Vehicle57",
    "Vehicle14", "Vehicle16", "Vehicle34", "Vehicle43", "Vehicle44", "Vehicle55", "Vehicle56",
    "Vehicle58",
}
SUSPENSION_AUTHORITY_PROFILES = set()
SUSPENSION_BUMP_PROFILES = set()
COUPLED_SUSPENSION_BODY_PROFILES = set()
PARTIAL_LOAD_CONSERVATION_PROFILES = set()
PARTIAL_SUPPORT_RECOVERY_PROFILES = set()

ASSET_KEYS = {
    "fDynamicsFrontDistance", "fDynamicsRearDistance", "fDynamicsHalfTrack",
    "fSuspensionHalfTrackF", "fSuspensionHalfTrackR",
    "fDynamicsCGHeight", "fDynamicsInertiaScale", "wheelRadiusUnitF",
    "wheelRadiusUnitR", "wheelHalfWidthUnitF", "wheelHalfWidthUnitR",
    "WheelUpF", "WheelUpR", "WheelTravelUpF", "WheelTravelUpR",
    "WheelTravelDownF", "WheelTravelDownR", "WheelBumpStartF", "WheelBumpStartR",
    "fProbeFrontPosX", "fProbeFrontPosZ",
    "fProbeRearPosX", "fProbeRear2PosX", "fProbeRearPosZ",
    "fProbeHalfWidth", "fProbeHeight", "fProbeDepthTolerance",
    "camVelMin", "camVelMax", "camDistMin", "camOffsetZ",
    "fSeatZOffset", "fSeatFwdOffset", "fSeat1stFwd", "fSeat1stZ",
    "fSeat1stCameraZOffset", "fExitSideOffset",
}

FLEET_FORMS = {
    "Vehicle1": "New Vegas Drivables.esm|000ADB",
    "Vehicle2": "New Vegas Drivables.esm|000ADF",
    "Vehicle3": "New Vegas Drivables.esm|000AE6",
    "Vehicle4": "New Vegas Drivables.esm|000AE9",
    "Vehicle6": "New Vegas Drivables.esm|000AEF",
    "Vehicle7": "New Vegas Drivables.esm|000AF3",
    "Vehicle8": "New Vegas Drivables.esm|000AF6",
    "Vehicle9": "New Vegas Drivables.esm|000AF8",
    "Vehicle10": "New Vegas Drivables.esm|000AFB",
    "Vehicle11": "New Vegas Drivables.esm|000AFE",
    "Vehicle12": "New Vegas Drivables.esm|000B01",
    "Vehicle13": "New Vegas Drivables.esm|000B03",
    "Vehicle14": "New Vegas Drivables.esm|000B10",
    "Vehicle15": "New Vegas Drivables.esm|000B14",
    "Vehicle16": "New Vegas Drivables.esm|000B17",
    "Vehicle17": "New Vegas Drivables.esm|000B26",
    "Vehicle18": "New Vegas Drivables.esm|000B2A",
    "Vehicle19": "New Vegas Drivables.esm|000B2D",
    "Vehicle20": "New Vegas Drivables.esm|000B49",
}

#the horses moved out of the test plugin into the main one, DrvHorseCreature* and DrvHorseWildCreature*
EQUIPPED_LIVING_MOUNT_FORMS = {
    "Vehicle21": "New Vegas Drivables.esm|000C25",
    "Vehicle22": "New Vegas Drivables.esm|000C27",
    "Vehicle23": "New Vegas Drivables.esm|000C28",
    "Vehicle24": "New Vegas Drivables.esm|000C29",
    "Vehicle25": "New Vegas Drivables.esm|000C2A",
    "Vehicle26": "New Vegas Drivables.esm|000C2B",
}
WILD_LIVING_MOUNT_FORMS = {
    "Vehicle27": "New Vegas Drivables.esm|000C2C",
    "Vehicle28": "New Vegas Drivables.esm|000C2D",
    "Vehicle29": "New Vegas Drivables.esm|000C2E",
    "Vehicle30": "New Vegas Drivables.esm|000C2F",
    "Vehicle31": "New Vegas Drivables.esm|000C30",
    "Vehicle32": "New Vegas Drivables.esm|000C31",
}
LIVING_MOUNT_FORMS = EQUIPPED_LIVING_MOUNT_FORMS | WILD_LIVING_MOUNT_FORMS

TOWED_FLEET_FORMS = {
    "Vehicle33": "New Vegas Drivables.esm|000BAD",
}
#fleet sections appended after the living mounts, the order here is the ini order
LATE_FLEET_FORMS = {
    "Vehicle34": "New Vegas Drivables.esm|000BBB",
    "Vehicle35": "New Vegas Drivables.esm|000C14",
    "Vehicle36": "New Vegas Drivables.esm|000C1B",
    "Vehicle37": "New Vegas Drivables.esm|000C39",
    "Vehicle39": "New Vegas Drivables.esm|000C66",
    "Vehicle40": "New Vegas Drivables.esm|000C6A",
    "Vehicle41": "New Vegas Drivables.esm|000C6F",
    "Vehicle42": "New Vegas Drivables.esm|000C72",
    "Vehicle43": "New Vegas Drivables.esm|000C8A",
    "Vehicle44": "New Vegas Drivables.esm|000C8C",
    "Vehicle45": "New Vegas Drivables.esm|000CCC",
    "Vehicle46": "New Vegas Drivables.esm|000CDA",
    "Vehicle47": "New Vegas Drivables.esm|000D10",
    "Vehicle48": "New Vegas Drivables.esm|000D11",
    "Vehicle49": "New Vegas Drivables.esm|000D40",
    "Vehicle50": "New Vegas Drivables.esm|000D42",
    "Vehicle51": "New Vegas Drivables.esm|000DA0",
    "Vehicle52": "New Vegas Drivables.esm|000DB0",
    "Vehicle53": "New Vegas Drivables.esm|000DB4",
    "Vehicle54": "New Vegas Drivables.esm|000DC0",
    "Vehicle55": "New Vegas Drivables.esm|000CF7",
    "Vehicle56": "New Vegas Drivables.esm|000CFC",
    "Vehicle57": "New Vegas Drivables.esm|24BA75",
    "Vehicle58": "New Vegas Drivables.esm|000DD0",
}

#wild coats whose sections follow the late fleet in the ini
LATE_WILD_LIVING_MOUNT_FORMS = {
    "Vehicle59": "New Vegas Drivables.esm|000CEE",
    "Vehicle60": "New Vegas Drivables.esm|000CEF",
    "Vehicle61": "New Vegas Drivables.esm|000CCF",
}
WILD_LIVING_MOUNT_FORMS |= LATE_WILD_LIVING_MOUNT_FORMS
#fleet sections after the late wild coats
LAST_FLEET_FORMS = {
    "Vehicle62": "New Vegas Drivables.esm|000E48",
    "Vehicle63": "New Vegas Drivables.esm|000E4B",
    "Vehicle64": "New Vegas Drivables.esm|000E4C",
    "Vehicle65": "New Vegas Drivables.esm|000E70",
}
#ridden on their own vanilla creature bodies: DrvBighorner and DrvBrahmin
#saddle bone name to what the saddle tool measured for that body
CREATURE_FIT = {"Drv" + folder[3:].capitalize() + "Saddle": fit for folder, fit in
    json.loads((ROOT / "tools/creature_mount_fit.json").read_text(encoding="utf-8")).items()}
CREATURE_LIVING_MOUNT_FORMS = {
    "Vehicle66": "New Vegas Drivables.esm|000E84",
    "Vehicle67": "New Vegas Drivables.esm|000E85",
}
FORMS = (FLEET_FORMS | LIVING_MOUNT_FORMS | TOWED_FLEET_FORMS | LATE_FLEET_FORMS | LATE_WILD_LIVING_MOUNT_FORMS
    | LAST_FLEET_FORMS | CREATURE_LIVING_MOUNT_FORMS)
LIVING_MOUNT_FORMS |= LATE_WILD_LIVING_MOUNT_FORMS | CREATURE_LIVING_MOUNT_FORMS

LIVING_MOUNT_KEYS = {
    "sForm", "bLivingMount", "bHorseAppearance", "bHorseTacklessDefault",
    "sPrompt", "fTopSpeed", "fReverseMax",
    "fAnimSpeedBase", "fMountAccel", "fMountTurnRate", "bCreatureAnims",
    "fMountRunAnimSpeed", "fMountRunThreshold", "bBoost",
    "fMountSprintAnimSpeed", "fMountSprintThreshold", "fMountCanterAnimSpeed",
    "fMountCanterThreshold", "fMountPivotRate", "fMountTurnAttack", "fMountTurnRelease",
    "fMountGallopTurnScale", "bMountRiderPhaseCarry", "fJumpVelocity",
    "bMountRiderAnim", "sMountNode", "fMountVisualYaw", "fMountRiderYaw",
    "bMountLowSeat", "fMountRiderTilt", "bMountContinuousCanter",
    "fRiderFwdOffset", "fRiderSideOffset", "fRiderZOffset",
    "fSeatFwdOffset", "fSeatZOffset", "fSeat1stFwd", "fSeat1stZ",
    "fSeat1stCameraZOffset", "fExitSideOffset", "camDistMin", "camOffsetZ",
    "bDriveByWeapons", "bDriveByAllWeapons", "bHavokDrive", "bOneBody",
    "bBicycle", "bMotorcycle", "bRigidDeck",
}

MCM_PROFILE_KEYS = {
    "fMass", "fTopSpeed", "fEngineTorque", "fBrakeTorque", "fGripSoft",
    "fGripHard", "fTireCornerStiffnessF", "fTireCornerStiffnessR",
    "fSteerLateralG", "fSteerHighSpeedG", "damperStiffnessF",
    "damperStiffnessR", "fCrashDamageMult",
}

DIFFERENTIAL_MCM_PROFILE_KEYS = (
    MCM_PROFILE_KEYS - {"fSteerLateralG", "fSteerHighSpeedG"}
    | {"fDifferentialYawRateLow", "fDifferentialYawRateHigh"}
)

AUDIO_CAPABILITIES = {
    "Vehicle1": (1, 1, 1),
    "Vehicle2": (1, 1, 1),
    "Vehicle3": (0, 0, 0),
    "Vehicle4": (1, 1, 1),
    "Vehicle6": (1, 0, 0),
    "Vehicle7": (1, 1, 1),
    "Vehicle8": (1, 0, 0),
    "Vehicle9": (1, 1, 1),
    "Vehicle10": (1, 1, 1),
    "Vehicle11": (1, 1, 1),
    "Vehicle12": (1, 0, 0),
    "Vehicle13": (1, 1, 1),
    "Vehicle14": (1, 1, 1),
    "Vehicle15": (1, 0, 0),
    "Vehicle16": (1, 1, 1),
    "Vehicle17": (0, 0, 0),
    "Vehicle18": (0, 0, 0),
    "Vehicle19": (1, 1, 1),
    "Vehicle20": (0, 0, 0),
    "Vehicle33": (1, 1, 1),
    "Vehicle34": (1, 1, 1),
    "Vehicle35": (0, 1, 1),
    "Vehicle36": (0, 1, 1),
    "Vehicle37": (0, 1, 1),
    "Vehicle39": (1, 1, 1),
    "Vehicle40": (0, 0, 0),
    "Vehicle41": (1, 1, 1),
    "Vehicle42": (1, 1, 1),
    "Vehicle43": (1, 1, 1),
    "Vehicle44": (1, 1, 1),
    "Vehicle45": (0, 1, 1),
    "Vehicle46": (1, 1, 1),
    "Vehicle47": (0, 0, 0),
    "Vehicle48": (0, 0, 0),
    "Vehicle49": (1, 1, 1),
    "Vehicle50": (1, 1, 1),
    "Vehicle51": (0, 1, 1),
    "Vehicle52": (1, 1, 1),
    "Vehicle53": (1, 1, 1),
    "Vehicle54": (0, 0, 0),
    "Vehicle55": (1, 1, 1),
    "Vehicle56": (1, 1, 1),
    "Vehicle57": (1, 1, 1),
    "Vehicle58": (1, 1, 1),
    "Vehicle62": (0, 1, 1),
    "Vehicle63": (0, 0, 0),
    "Vehicle64": (0, 0, 0),
    "Vehicle65": (0, 0, 0),
}

RADIO_CAPABILITIES = {
    "Vehicle1": 1,
    "Vehicle2": 1,
    "Vehicle3": 0,
    "Vehicle4": 1,
    "Vehicle6": 0,
    "Vehicle20": 1,
    "Vehicle7": 1,
    "Vehicle8": 0,
    "Vehicle9": 1,
    "Vehicle10": 1,
    "Vehicle11": 1,
    "Vehicle12": 0,
    "Vehicle13": 1,
    "Vehicle14": 1,
    "Vehicle15": 1,
    "Vehicle16": 1,
    "Vehicle17": 0,
    "Vehicle18": 0,
    "Vehicle19": 1,
    "Vehicle33": 1,
    "Vehicle34": 1,
    "Vehicle35": 1,
    "Vehicle36": 1,
    "Vehicle37": 1,
    "Vehicle39": 1,
    "Vehicle40": 1,
    "Vehicle41": 1,
    "Vehicle42": 1,
    "Vehicle43": 1,
    "Vehicle44": 1,
    "Vehicle45": 1,
    "Vehicle46": 1,
    "Vehicle47": 0,
    "Vehicle48": 0,
    "Vehicle49": 1,
    "Vehicle50": 1,
    "Vehicle51": 1,
    "Vehicle52": 0,
    "Vehicle53": 0,
    "Vehicle54": 0,
    "Vehicle55": 1,
    "Vehicle56": 1,
    "Vehicle57": 1,
    "Vehicle58": 1,
    "Vehicle62": 1,
    "Vehicle63": 0,
    "Vehicle64": 0,
    "Vehicle65": 0,
}

NAMED_PROMPTS = {
    "Vehicle1": "Drive Apocalyptic Buggy",
    "Vehicle2": "Drive Hotrod",
    "Vehicle3": "Ride Bicycle",
    "Vehicle4": "Ride Motorcycle",
    "Vehicle6": "Ride Skateboard",
    "Vehicle7": "Drive Old Rusty Car",
    "Vehicle8": "Ride Unicycle",
    "Vehicle9": "Drive Type 736 Buggy",
    "Vehicle10": "Drive Corvega",
    "Vehicle11": "Drive Flatbed Truck",
    "Vehicle12": "Ride Wheelchair",
    "Vehicle13": "Drive Highwayman",
    "Vehicle14": "Drive Patrol Car",
    "Vehicle15": "Drive Golf Cart",
    "Vehicle16": "Drive Death Car",
    "Vehicle17": "Ride Hopper",
    "Vehicle18": "Ride Pogo Stick",
    "Vehicle19": "Ride Hover Bike",
    "Vehicle20": "Fly Vertibird",
    "Vehicle33": "Ride Motor Chariot",
    "Vehicle34": "Drive Formula Racer",
    "Vehicle35": "Pilot Old Rusty Boat",
    "Vehicle36": "Fly Small Prop Plane",
    "Vehicle37": "Fly B29 Bomber",
    "Vehicle39": "Drive M26 Pershing",
    "Vehicle40": "Fly Alien Recon Craft",
    "Vehicle41": "Drive Commonwealth Tank",
    "Vehicle42": "Drive LVTP-8A Marine APC",
    "Vehicle43": "Drive Ford Falcon Interceptor",
    "Vehicle44": "Drive DeSoto",
    "Vehicle45": "Fly Rusty Biplane",
    "Vehicle46": "Drive H1 Monster Truck",
    "Vehicle47": "Open Trailer",
    "Vehicle48": "Open Cart",
    "Vehicle49": "Drive Street Cleaner",
    "Vehicle50": "Drive Bucket Loader",
    "Vehicle51": "Fly Fighter Jet",
    "Vehicle52": "Ride Shuriken",
    "Vehicle53": "Ride Scrambler",
    "Vehicle54": "Board Observation Balloon",
    "Vehicle55": "Drive Army Truck",
    "Vehicle56": "Drive Fire Engine",
    "Vehicle57": "Drive Supercharged Highwayman",
    "Vehicle58": "Drive Army Jeep",
    "Vehicle62": "Pilot Hovercraft",
    "Vehicle63": "Ride BMX",
    "Vehicle64": "Ride Tandem",
    "Vehicle65": "Fly Hang Glider",
}

BOOST_CAPABILITIES = {
    "Vehicle1", "Vehicle2", "Vehicle3", "Vehicle4", "Vehicle6", "Vehicle8",
    "Vehicle9", "Vehicle10", "Vehicle13", "Vehicle57", "Vehicle19", "Vehicle33", "Vehicle34", "Vehicle40", "Vehicle43", "Vehicle46",
    "Vehicle63", "Vehicle64",
}

#the pickable yuccas and the wood barrel were withdrawn deliberately: the section only covers
#audited static bases, and harvestables and movable containers keep their native behaviour
REQUIRED_DESTRUCTIBLES = {
    "Sign25MPH01", "RoadBlock01",
    "TreeJoshANV", "TreeJoshBNV", "TreeJoshCNV", "TreeJoshDNV", "TreeJoshENV",
    "YuccaANV", "YuccaBNV", "YuccaCNV",
    "NVBananaYucca", "NVBananaYuccaPicked", "NVBananaYuccaWithered",
}
#mirrors kClassNames in audio/VehicleImpactProfile.cpp
IMPACT_CLASSES = {
    "vegetation", "thin_metal", "solid_metal", "hollow_metal", "wood",
    "hollow_wood", "stone", "glass", "organic", "generic_rigid",
}
#mirrors the General table in audio/VehicleImpactProfile.cpp, key -> accepted range
IMPACT_GENERAL = {
    "fSameTargetCooldownSeconds": (0, 10.0),
    "fGlobalCooldownSeconds": (0, 10.0),
    "iMaximumImpactVoices": (1.0, 4.0),
    "fTapMinimumSpeed": (0, 100000.0),
    "fHitSpeed": (1.0, 100000.0),
    "fChassisEnergyKJ": (0.001, 100000.0),
    "fFullGainSpeed": (1.0, 100000.0),
    "fOwnerlessGridUnits": (1.0, 100000.0),
    "fEngineTierMass": (0.001, 100000.0),
}
IMPACT_BANK_KEYS = {"sTapFolder", "sHitFolder", "sBreakFolder", "fGainDb"}
IMPACTS_INI = ROOT / "config" / "NewVegasDrivablesImpacts.ini"
DEPLOY_ROOT = Path("/mnt/d/Modding/VNV/mods/New Vegas Drivables")


def fail(message):
    print(f"profile validation: FAIL: {message}", file=sys.stderr)
    raise SystemExit(1)


def parse_ini():
    current = None
    seen = {}
    global_keys = {}
    for line_number, raw in enumerate(INI.read_text(encoding="utf-8").splitlines(), 1):
        line = raw.strip()
        if not line or line.startswith(";"):
            continue
        if line.startswith("[") and line.endswith("]"):
            current = line[1:-1]
            seen.setdefault(current, {})
            continue
        if "=" not in line or current is None:
            continue
        key = line.split("=", 1)[0].strip()
        if key in seen[current]:
            fail(f"duplicate {current}:{key} on lines {seen[current][key]} and {line_number}")
        seen[current][key] = line_number
        if not current.startswith("Vehicle") and current != "Destructibles":
            if key in global_keys:
                previous_section, previous_line = global_keys[key]
                fail(
                    f"flattened global {key} appears in {previous_section} line {previous_line} "
                    f"and {current} line {line_number}"
                )
            global_keys[key] = (current, line_number)
    parser = configparser.ConfigParser(interpolation=None)
    parser.optionxform = str
    parser.read(INI, encoding="utf-8")
    return parser


def number(section, key):
    try:
        value = float(section[key])
    except ValueError:
        fail(f"{section.name}:{key} is not numeric")
    if not math.isfinite(value):
        fail(f"{section.name}:{key} is not finite")
    return value


FLYWHEEL_ENGINE_TORQUE = {
    "Vehicle4": 80, "Vehicle33": 130, "Vehicle52": 85, "Vehicle53": 84,
}

HULL_HEALTH = {
    "Vehicle1": 2000, "Vehicle2": 2000, "Vehicle9": 2400, "Vehicle10": 2400,
    "Vehicle11": 4800, "Vehicle13": 2400, "Vehicle14": 2800, "Vehicle16": 2000,
    "Vehicle19": 2000, "Vehicle20": 8000, "Vehicle35": 2400, "Vehicle36": 2400,
    "Vehicle37": 8000, "Vehicle39": 20000, "Vehicle40": 6000, "Vehicle41": 24000,
    "Vehicle42": 9600, "Vehicle43": 4800, "Vehicle44": 2400, "Vehicle46": 16000,
    "Vehicle47": 2400, "Vehicle50": 6400, "Vehicle51": 4000, "Vehicle54": 350,
    "Vehicle55": 5600, "Vehicle56": 5600, "Vehicle57": 2400, "Vehicle58": 2800,
    "Vehicle62": 3600, "Vehicle65": 280,
}


def validate_industrial_profile(section):
    name = section.name
    if name not in {"Vehicle49", "Vehicle50"}:
        if section.getint("bIndustrialMachine", fallback=0):
            fail(f"{name} unexpectedly enables industrial machine controls")
        return
    loader = name == "Vehicle50"
    expected = {
        "bIndustrialMachine": 1, "bReactorCoolant": 1, "bFuel": 1,
        "fFuelBase": 0, "fFuelCap": 100, "iNumCompanions": 0,
        "bDriveByWeapons": 0, "bTyrePop": 0 if loader else 1,
        "bGlassShatter": 1 if loader else 0,
        "fCargoLimit": 800 if loader else 100,
    }
    if loader:
        expected.update(bAllWheelDrive=1, fDifferentialYawResponse=5, fDifferentialYawAcceleration=60)
        folder = ROOT / "mod/meshes/drivables/effects/carcrush"
        crush = {p.stem for p in folder.glob("*.ccrush")}
        collision = {p.stem for p in folder.glob("*.ccollision")}
        loads = {p.name[:-9] for p in folder.glob("*.load.nif")}
        if not crush or crush != collision or crush != loads:
            fail("Vehicle50 must ship loader motion templates for the complete tank crush list")
        for stem in crush:
            source = (folder / (stem + ".ccollision")).read_bytes()
            template = (folder / (stem + ".load.nif")).read_bytes()
            if len(source) < 172 or ("DrvLoad_" + source[140:172].hex()).encode() not in template:
                fail(f"Vehicle50 loader motion template is stale: {stem}")
    for key, value in expected.items():
        if key not in section or number(section, key) != value:
            fail(f"{name}:{key} must be {value} for the industrial vehicle contract")
    for key, value in (("bTracked", int(loader)), ("bOpenCab", int(not loader)),
                       ("bFuelCells", 0), ("bTurret", 0)):
        if section.getint(key, fallback=0) != value:
            fail(f"{name}:{key} must be {value} for the industrial vehicle contract")
    hulk = "000D43" if loader else "000D41"
    if section.get("sHulkID", "").upper() != hulk:
        fail(f"{name} must retain its industrial wreck {hulk}")
    audio = "bucket_loader" if loader else "street_cleaner"
    if section.get("sAudioProfile") != audio:
        fail(f"{name} must retain its {audio} audio profile")
    for key, filename in (("sSndHorn", "horn.wav"), ("sSndHornLoop", "horn_loop.wav")):
        if section.get(key, "").lower() != f"data\\sound\\fx\\drivables\\{audio}\\{filename}":
            fail(f"{name}:{key} must retain its industrial horn")


def validate_profiles(parser, only=None):
    if parser["Config"].getint("bParkedHull", fallback=0):
        fail("Config retains the obsolete parked-hull feature")
    sections = [section for section in parser.sections() if section.startswith("Vehicle")]
    if sections != list(FORMS):
        fail(f"vehicle sections are {sections}, expected {list(FORMS)}")
    for key in ("bWorldStreetCleaner", "bWorldBucketLoader"):
        if parser.getint("World", key, fallback=0) != 1:
            fail(f"World:{key} must enable the shipped industrial discoveries")
    audio_profiles = {
        "Vehicle10": "corvega_atomic_v8", "Vehicle11": "flatbed_truck", "Vehicle13": "highwayman_standard",
        "Vehicle41": "commonwealth_hetzer", "Vehicle42": "marine_apc", "Vehicle55": "flatbed_truck",
        "Vehicle56": "fire_engine", "Vehicle57": "highwayman",
    }
    forms = set()
    for name, expected_form in FORMS.items():
        if only and name not in only:
            continue
        section = parser[name]
        if name in audio_profiles and section.get("sAudioProfile") != audio_profiles[name]:
            fail(f"{name} must use the {audio_profiles[name]} audio profile")
        livery = {"Vehicle47": "000D90", "Vehicle20": "000D91"}.get(name)
        if livery and section.get("sLiveryIDs") != livery:
            fail(f"{name} must register its faction alternate {livery}")
        if not section.getint("bLivingMount", fallback=0):
            health = HULL_HEALTH.get(name, 1600)
            burn_rate = 0.005 if name in {"Vehicle39", "Vehicle41", "Vehicle42"} else 0.03
            if section.getfloat("fHullHealth", fallback=1600) != health:
                fail(f"{name} must have {health} hull HP")
            if section.getfloat("fHullBurnRate", fallback=0.03) != burn_rate:
                fail(f"{name} must burn {burn_rate} of maximum hull HP per second")
        validate_industrial_profile(section)
        if name == "Vehicle64":
            #the tandem's one companion seat pedals the stoker crank behind the rider
            required = {"bBicycle": "1", "bRiderViewModel": "1", "bBicycleAnimPack": "1",
                "bStokerCrank": "1", "iNumCompanions": "1", "sPassengerIdleID": "000E4D", "bPassengerPedals": "1",
                "bNoPowerArmor": "1", "bFuel": "0"}
            for key, value in required.items():
                if section.get(key) != value:
                    fail(f"Vehicle64:{key} must be {value}")
            if number(section, "fPassengerFwdOffset") > -40 or number(section, "fPassengerSideOffset") != 0:
                fail("Vehicle64 stoker seat must sit behind the rider on the centre line")
        if name in {"Vehicle52", "Vehicle53"}:
            low = 0xDB0 if name == "Vehicle52" else 0xDB4
            required = {"bMotorcycle": "1", "bBicycle": "1", "bRiderViewModel": "1",
                "iNumCompanions": "0", "sPassengerIdleID": "0", "fCargoLimit": "5",
                "fLoadFree": "350", "fMaxRiderLoad": "0", "bFuel": "1",
                "fLoadSpeedLoss": "0.15", "fLoadHandlingLoss": "0.1",
                "springTravelF": "14", "springTravelR": "14",
                "springCompressionF": "14", "springCompressionR": "14",
                "WheelTravelUpF": "14", "WheelTravelUpR": "14",
                "WheelBumpStartF": "6", "WheelBumpStartR": "6",
                "fGripHard": "1.7" if name == "Vehicle52" else "1.85",
                "fGripSoft": "1.85" if name == "Vehicle52" else "1.55",
                "fGripMetal": "1.5" if name == "Vehicle52" else "1.6", "fGripWood": "1.45",
                "fSteerLateralG": "1.35" if name == "Vehicle52" else "1.25",
                "fSteerHighSpeedG": "1.45" if name == "Vehicle52" else "1.5",
                "fRiderFwdOffset": "-29" if name == "Vehicle52" else "-22",
                "fRiderZOffset": "3.8" if name == "Vehicle52" else "-6.2",
                "fDynamicsCGHeight": "48",
                "fWheelInertia": "2.2" if name == "Vehicle52" else None,
                "fSeat1stZ": "116" if name == "Vehicle52" else "106",
                "fSeat1stFwd": "-19" if name == "Vehicle52" else "-12",
                "fDabEnterSpeed": "3.5", "fDabExitSpeed": "4.5", "fDabPivot": "1",
                "fDabFootOut": "12" if name == "Vehicle52" else "16",
                "fDabLegOutSpeed": "18", "fDabGrip": "0.08", "bHotPipe": "1", "bKickstart": "1", "bPaddleReverse": "1", "fRoost": "1", "bWhip": "1",
                "sHulkID": f"{low+1:06X}", "sBodyIdleID": f"{low+2:06X}",
                "sRiderIdleID": f"{low+3:06X}", "sAudioProfile": "shuriken" if name == "Vehicle52" else "scrambler"}
            for key, value in required.items():
                if section.get(key) != value:
                    fail(f"{name} must retain {key}={value}")
            if not (number(section, "fMass") < number(parser["Vehicle4"], "fMass")
                    and number(section, "fTopSpeed") < number(parser["Vehicle4"], "fTopSpeed")
                    and number(section, "fRackInputRate") > number(parser["Vehicle4"], "fRackInputRate")):
                fail(f"{name} must remain lighter, slower at the top and quicker steering than Vehicle4")
        living_mount = section.getint("bLivingMount", fallback=0) != 0
        required_keys = LIVING_MOUNT_KEYS if living_mount else PROFILE_KEYS
        missing = sorted(required_keys - set(section))
        if missing:
            fail(f"{name} inherits authored inputs: {', '.join(missing)}")
        if section["sForm"].lower() != expected_form.lower():
            fail(f"{name} has {section['sForm']}, expected {expected_form}")
        if section["sForm"].lower() in forms:
            fail(f"duplicate form {section['sForm']}")
        forms.add(section["sForm"].lower())
        if living_mount:
            for key in LIVING_MOUNT_KEYS - {"sForm", "sPrompt", "sMountNode"}:
                number(section, key)
            if name not in LIVING_MOUNT_FORMS:
                fail(f"{name} unexpectedly enables the living-mount contract")
            if section.getint("bLivingMount") != 1 or section.getint("bCreatureAnims") != 1:
                fail(f"{name} must be a native animated living mount")
            if number(section, "fTopSpeed") <= 0 or number(section, "fReverseMax") < 0:
                fail(f"{name} speed range is invalid")
            if number(section, "fAnimSpeedBase") <= 0 or number(section, "fMountAccel") <= 0:
                fail(f"{name} gait speed or acceleration is invalid")
            if not number(section, "fAnimSpeedBase") < number(section, "fMountRunAnimSpeed") \
                    < number(section, "fTopSpeed"):
                fail(f"{name} walk, run and sprint speeds are not ordered")
            if number(section, "fMountSprintAnimSpeed") <= 0:
                fail(f"{name} sprint animation speed is invalid")
            if section.getint("bBoost") != 1:
                fail(f"{name} must enable the sprint input")
            if not 10 <= number(section, "fMountTurnRate") <= 180:
                fail(f"{name} turn rate is outside 10..180 degrees per second")
            if section.getint("bMountRiderAnim") != 1:
                fail(f"{name} must use the rider pack")
            if any(section.getint(key, fallback=0) for key in
                   ("bHavokDrive", "bOneBody", "bBicycle", "bMotorcycle", "bRigidDeck")):
                fail(f"{name} mixes the living mount with vehicle body modes")
            if section.getint("bFuel", fallback=0):
                fail(f"{name} must not use the vehicle fuel system")
            if name in CREATURE_LIVING_MOUNT_FORMS:
                #a creature body has none of the horse skeleton's clips, tack or gait ladder
                for key in ("bHorseAppearance", "bHorseTacklessDefault", "bMountLife", "bMountTransitions",
                            "bMountFallClips", "bMountRearJump", "bMountRiderPhaseCarry"):
                    if section.getint(key, fallback=-1) != 0:
                        fail(f"{name} is not a horse body, {key} must be 0")
                for key in ("fMountCanterThreshold", "fMountGallopThreshold"):
                    if number(section, key) != 0:
                        fail(f"{name} has no canter or gallop clips, {key} must be 0")
                if section["sMountNode"] in ("DrvHorseSaddle", "Saddle") or not section["sMountNode"].startswith("Drv"):
                    fail(f"{name} must ride on its own saddle bone")
                #the saddle bone is the rider's seat
                for key in ("fRiderFwdOffset", "fRiderSideOffset", "fRiderZOffset"):
                    if number(section, key) != 0:
                        fail(f"{name} seats the rider on its saddle bone, {key} must be 0")
                if not number(section, "fMountRunThreshold") < number(section, "fMountSprintThreshold") \
                        < number(section, "fTopSpeed"):
                    fail(f"{name} gait thresholds are not ordered")
                #it speaks with its own creature record's sounds and is named for what it is
                if section.getint("bMountOwnVoice", fallback=0) != 1 or "sMountVoice" in section:
                    fail(f"{name} must use its own creature voice, not a horse voice folder")
                noun = section.get("sMountNoun", "")
                if not noun or noun == "horse" or noun != noun.lower() or not noun.replace(" ", "").isalpha():
                    fail(f"{name} needs its own lower-case sMountNoun")
                jump = number(section, "fJumpVelocity")
                if jump != 0 and not 2 <= jump <= 8:
                    fail(f"{name} jump velocity must be 0 or within 2..8 metres per second")
                #the rider steps down where the saddle tool measured this body's flank and seat height
                measured = CREATURE_FIT[section["sMountNode"]]
                stand = measured["stand"]
                if abs(number(section, "fMountStandSide") - stand["side"]) > 0.05 \
                        or abs(number(section, "fMountStandDown") - stand["down"]) > 0.05:
                    fail(f"{name} fMountStandSide/fMountStandDown must match tools/creature_mount_fit.json {stand}")
                #a stowed captive rides where the saddle tool found this body's rump
                stow = measured["stow"]
                if abs(number(section, "fMountStowBack") - stow["back"]) > 0.05 \
                        or abs(number(section, "fMountStowUp") - stow["up"]) > 0.05:
                    fail(f"{name} fMountStowBack/fMountStowUp must match tools/creature_mount_fit.json {stow}")
                #the horn key plays one of its own special idles, the engine runs an idle as the group its clip is named for
                horn = section.get("sMountHornClip", "")
                clip = ROOT / "mod/meshes" / horn.replace("\\", "/").lower()
                if not horn or not clip.is_file():
                    fail(f"{name} needs an sMountHornClip that ships under mod/meshes")
                elif b"SpecialIdle" not in clip.read_bytes():
                    fail(f"{name} horn clip {horn} is not a special idle")
                seconds = number(section, "fMountHornSeconds")
                if not 0.5 <= seconds <= 6 or not 0 <= number(section, "fMountHornStrikeAt") < seconds:
                    fail(f"{name} horn clip timing is out of range")
                #above a walk the key plays a second special idle over the stride and hands back inside its length
                run = section.get("sMountHornRunClip", "")
                if run:
                    runClip = ROOT / "mod/meshes" / run.replace("\\", "/").lower()
                    if not runClip.is_file() or b"SpecialIdle" not in runClip.read_bytes():
                        fail(f"{name} sMountHornRunClip {run} must be a special idle that ships under mod/meshes")
                    runSeconds = number(section, "fMountHornRunSeconds")
                    if not 0.5 <= runSeconds <= 6 or not 0 <= number(section, "fMountHornRunStrikeAt") < runSeconds:
                        fail(f"{name} run horn clip timing is out of range")
                label = section.get("sMountHornLabel", "")
                if not label or len(label) > 23:
                    fail(f"{name} needs an sMountHornLabel of at most 23 characters")
                continue
            if section.getint("bHorseAppearance") != 1:
                fail(f"{name} must opt into the HAP horse appearance contract")
            for key in ("bMountBlockedResponse", "bMountSurfaceJumpSounds", "bMountSwimSprint", "bMountMeleeBuffer"):
                if section.getint(key, fallback=-1) != 1:
                    fail(f"{name} must enable the developed riding feature {key}")
            if section.getint("bMountRearJump", fallback=-1) != 0:
                fail(f"{name} rear jump must retain its animation acceptance gate")
            for key, expected in {"fMountSwimSpeed": 120, "fMountSwimSprintMult": 1.5,
                                  "fMountSwimStaminaDrain": .03, "fMountBlockedSeconds": .25,
                                  "fMountBlockedCooldown": 2, "fMountRearJumpHeightMult": 1.6}.items():
                if abs(number(section, key) - expected) > .00001:
                    fail(f"{name} has an unexpected riding development value for {key}")
            expected_tackless = 1 if name in WILD_LIVING_MOUNT_FORMS else 0
            if section.getint("bHorseTacklessDefault") != expected_tackless:
                fail(f"{name} has the wrong default tack policy")
            #the hap skeleton's body: the saddle's stirrups across, the muzzle at a walk ahead, the rump behind
            for key, expected in (("fDynamicsHalfTrack", 40), ("fDynamicsFrontDistance", 107), ("fDynamicsRearDistance", 57)):
                if key not in section or abs(number(section, key) - expected) > .00001:
                    fail(f"{name} must ride at the horse's own body, {key}={expected}")
            if section["sMountNode"] != "DrvHorseSaddle":
                fail(f"{name} must use the HAP rider pack on its unique saddle socket")
            if not number(section, "fMountRunThreshold") \
                    < number(section, "fMountSprintThreshold") < number(section, "fTopSpeed"):
                fail(f"{name} gait thresholds are not ordered")
            if section.get("fMountCanterThreshold") is not None:
                if not number(section, "fMountRunThreshold") \
                        < number(section, "fMountCanterThreshold") \
                        < number(section, "fMountSprintThreshold"):
                    fail(f"{name} canter threshold is not between trot and sprint")
                if not number(section, "fMountRunAnimSpeed") \
                        < number(section, "fMountCanterAnimSpeed") \
                        < number(section, "fMountSprintAnimSpeed"):
                    fail(f"{name} canter animation speed is not between trot and sprint")
            if section.get("fMountPivotRate") is not None \
                    and not 10 <= number(section, "fMountPivotRate") <= 180:
                fail(f"{name} pivot rate is outside 10..180 degrees per second")
            if not 2 <= number(section, "fJumpVelocity") <= 8:
                fail(f"{name} jump velocity is outside 2..8 metres per second")
            continue
        for key in PROFILE_KEYS - {"sForm", "sPrompt", "sProxyID"}:
            number(section, key)
        proxy_id = int(section["sProxyID"], 16)
        one_body = section.getint("bOneBody", fallback=0)
        if one_body != 1:
            fail(f"{name} must use the direct one-body architecture")
        if proxy_id:
            fail(f"{name} retains obsolete proxy {proxy_id:06X}")
        parked_proxy_id = int(section.get("sParkedProxyID", "0"), 16)
        if parked_proxy_id:
            fail(f"{name} retains obsolete parked proxy {parked_proxy_id:06X}")
        if section.getint("bParkedHull", fallback=0):
            fail(f"{name} retains the obsolete parked-hull feature")
        authored_doors = {
            "sDoorLeftID", "sDoorRightID", "fDoorHealth"
        } & set(section)
        if name in DOOR_PROFILES:
            if authored_doors != {"sDoorLeftID", "sDoorRightID", "fDoorHealth"}:
                fail(f"{name} must author left/right door settings and door health")
            left, right, health = DOOR_PROFILES[name]
            actual = (int(section["sDoorLeftID"], 16),
                      int(section["sDoorRightID"], 16),
                      number(section, "fDoorHealth"))
            if actual != (left, right, health):
                fail(f"{name} detachable door contract is {actual}, expected {(left, right, health)}")
            if section.getint("bAnimatedDoors", fallback=0) != 1:
                fail(f"{name} detachable doors require animated door nodes")
        elif authored_doors:
            fail(f"{name} authors unsupported detachable doors")
        proxy_max_linear_velocity = (
            number(section, "fProxyMaxLinearVelocity")
            if "fProxyMaxLinearVelocity" in section else 0.0
        )
        expected_proxy_max_linear_velocity = 1068.0 if proxy_id else 0.0
        if proxy_max_linear_velocity != expected_proxy_max_linear_velocity:
            fail(
                f"{name} proxy max linear velocity is {proxy_max_linear_velocity:g}, "
                f"expected {expected_proxy_max_linear_velocity:g}"
            )
        capabilities = tuple(
            number(section, key)
            for key in ("bHasSndRoll", "bHasSndPitch", "bHasSndIdle")
        )
        if capabilities != AUDIO_CAPABILITIES[name]:
            fail(f"{name} audio capabilities are {capabilities}, expected {AUDIO_CAPABILITIES[name]}")
        radio = number(section, "bHasRadio")
        if radio != RADIO_CAPABILITIES[name]:
            fail(f"{name} radio capability is {radio:g}, expected {RADIO_CAPABILITIES[name]}")
        if section["sPrompt"] != NAMED_PROMPTS[name]:
            fail(f"{name} prompt is {section['sPrompt']!r}, expected {NAMED_PROMPTS[name]!r}")
        boost = number(section, "bBoost")
        expected_boost = 1 if name in BOOST_CAPABILITIES else 0
        if boost != expected_boost:
            fail(f"{name} boost capability is {boost:g}, expected {expected_boost}")
        if not boost and number(section, "fBoostPower") != 0:
            fail(f"{name} disables boost but retains nonzero boost power")
        human_powered = number(section, "bHumanPowered") if "bHumanPowered" in section else 0
        if human_powered not in (0, 1):
            fail(f"{name}:bHumanPowered must be 0 or 1")
        if human_powered and (number(section, "bFuel") or capabilities[1] or capabilities[2]):
            fail(f"{name} human-powered profile enables fuel or engine audio")
        hopper = int(number(section, "bHopper")) if "bHopper" in section else 0
        if hopper not in (0, 1):
            fail(f"{name}:bHopper must be 0 or 1")
        hopper_profiles = {"Vehicle17", "Vehicle18"}
        if (name in hopper_profiles) != bool(hopper):
            fail(f"{name} hopper capability does not match the approved carrier contract")
        tyre_pop = section.getint("bTyrePop", fallback=1)
        if name in {"Vehicle6", "Vehicle17", "Vehicle18"} and tyre_pop:
            fail(f"{name} must not support tyre blowouts")
        detonates_on_shot = section.getint("bDetonatesOnShot", fallback=0)
        if detonates_on_shot not in (0, 1):
            fail(f"{name}:bDetonatesOnShot must be 0 or 1")
        if (name == "Vehicle17") != bool(detonates_on_shot):
            fail(f"{name} shot detonation does not match the Hopper-only contract")
        if name in {"Vehicle20", "Vehicle40", "Vehicle41", "Vehicle51"}:
            if section.getint("bThermalSight", fallback=0) != 1:
                fail(f"{name} must retain the shared thermal sight")
        if name in {"Vehicle36", "Vehicle37", "Vehicle45"} and section.getint("bThermalSight", fallback=0):
            fail(f"{name} must not have a thermal sight")
        body_idle = int(section.get("sBodyIdleID", "0"), 16)
        driver_idle = int(section.get("sDriverIdleID", "0"), 16)
        if name in {"Vehicle36", "Vehicle37", "Vehicle45"}:
            expected_idle = {"Vehicle36": 0x24BA6D, "Vehicle37": 0x24BA6E, "Vehicle45": 0x24BA70}[name]
            if driver_idle != expected_idle:
                fail(f"{name} must use its fitted aircraft pilot idle {expected_idle:06X}")
        elif name == "Vehicle11":
            if driver_idle:
                fail("Vehicle11 drives on the flatbed car driver clips, not a seated idle")
        elif name == "Vehicle15":
            if driver_idle != 0x24BA6F:
                fail(f"{name} must use the fitted golf cart driver idle")
        elif name == "Vehicle35":
            if driver_idle != 0x47B49E:
                fail("Vehicle35 must use the fitted boat driver idle")
        elif name == "Vehicle62":
            if driver_idle != 0x47B49F:
                fail("Vehicle62 must use the fitted hovercraft driver idle")
        elif name == "Vehicle51":
            if driver_idle != 0x24BA6D:
                fail("Vehicle51 must use the fitted aircraft pilot idle")
            required = {"bFixedWing": "1", "sHulkID": "000DA1", "sGearCollisionID": "000DA2",
                "sWeaponID": "000DA4", "iWeaponTier": "0", "fGunInterval": "0.02",
                "bNukeBay": "1", "iNukeCapacity": "12", "fNukeMinHeight": "36",
                "sAudioProfile": "fighter_jet", "iNumCompanions": "0"}
            for key, value in required.items():
                if section.get(key) != value:
                    fail(f"Vehicle51 must retain {key}={value}")
        elif name in {"Vehicle49", "Vehicle50"}:
            if driver_idle != {"Vehicle49": 0xD4A, "Vehicle50": 0xD4B}[name]:
                fail(f"{name} needs its fitted industrial driver idle")
        elif driver_idle:
            fail(f"{name} must not opt into the seated driver idle")
        steer_idles = [int(section.get(key, "0"), 16) for key in ("sDriverIdleLeftID", "sDriverIdleRightID")]
        helm_turn = number(section, "fHelmTurn") if "fHelmTurn" in section else 0
        if name == "Vehicle35":
            if steer_idles != [0x47B4A3, 0x47B4A4] or helm_turn != 25:
                fail("Vehicle35 must steer between its fitted left and right driver idles and turn BoatHelm 25 degrees")
        elif name == "Vehicle62":
            if steer_idles != [0x47B4A0, 0x47B4A1] or helm_turn != 20:
                fail("Vehicle62 must steer between its fitted left and right driver idles and turn BoatHelm 20 degrees")
        elif any(steer_idles) or helm_turn:
            fail(f"{name} has no fitted steer poses or turning helm")
        pillion_idles = {"Vehicle4": 0x000B38, "Vehicle19": 0x000C3F, "Vehicle62": 0x47B4A2}
        if name in pillion_idles:
            if section.getint("iNumCompanions", fallback=0) != 1:
                fail(f"{name} must enable one pillion passenger")
            passenger_idle = pillion_idles[name]
            if int(section.get("sPassengerIdleID", "0"), 16) != passenger_idle:
                fail(f"{name} must use the dedicated pillion idle")
            #the motorcycle's authored pillion root sits half a unit off centre, which still reads as centred
            if (abs(number(section, "fPassengerSideOffset")) > 1
                    or number(section, "fPassengerYawOffset") != 0):
                fail(f"{name} pillion must remain centred and forward-facing")
            if number(section, "fPassengerCapsuleSideOffset") < 80:
                fail(f"{name} pillion capsule needs lateral camera clearance")
        if name in {"Vehicle13", "Vehicle57"}:
            if section.getint("iNumCompanions", fallback=0) != 3:
                fail(f"{name} must enable three passengers")
            if number(section, "fPassengerSideOffset") != -76:
                fail(f"{name} passenger must mirror the +Y driver seat onto game-right -Y")
            for slot, side in ((2, 0), (3, -76)):
                if (abs(number(section, f"fPassenger{slot}FwdOffset") + 73.4) > 0.01
                        or number(section, f"fPassenger{slot}SideOffset") != side):
                    fail(f"{name} passenger {slot} must use its rear bench position")
            if (section.get("sPassenger3CreatureSkeleton", "").lower() != r"creatures\dog\skeleton.nif"
                    or int(section.get("sPassenger3CreatureIdleID", "0"), 16) != 0xC12):
                fail(f"{name} rear-right seat must have its dog alternative")
        if name == "Vehicle33":
            if section.getint("iNumCompanions", fallback=0) != 2:
                fail("Vehicle33 must enable a dog and one humanoid")
            if section.get("sPassengerSkeleton", "").lower() != r"creatures\dog\skeleton.nif":
                fail("Vehicle33 dog slot must require the dog skeleton")
            if (int(section.get("sPassengerIdleID", "0"), 16) != 0xC12
                    or int(section.get("sPassenger2IdleID", "0"), 16) != 0xE0D):
                fail("Vehicle33 passengers must use their dedicated poses")
        if name == "Vehicle17" and body_idle:
            fail("Vehicle17 must retain the default Hopper rider pose")
        if name == "Vehicle18" and body_idle != 0x000B2B:
            fail("Vehicle18 must use the Pogo body idle")
        hop_keys = {"fHopVelocity", "fHopCooldown"}
        present_hop_keys = set(section) & hop_keys
        if hopper:
            missing_hop_keys = hop_keys - present_hop_keys
            if missing_hop_keys:
                fail(f"{name} is missing hopper bounce values: {sorted(missing_hop_keys)}")
            if not human_powered or section.getint("bRigidDeck", fallback=0) != 1:
                fail(f"{name} hopper must be a human-powered rigid deck")
            if (section.getint("bBicycle", fallback=0)
                    or section.getint("bMotorcycle", fallback=0)
                    or (number(section, "bHavokDrive") and not one_body)):
                fail(f"{name} hopper carrier contract is invalid")
            if not 2 <= number(section, "fHopVelocity") <= 8:
                fail(f"{name} hop velocity is outside 2..8 m/s")
            if not 0 <= number(section, "fHopCooldown") <= 2:
                fail(f"{name} hop cooldown is outside 0..2 seconds")
            if "fHopYawRate" in section and not 0.3 <= number(section, "fHopYawRate") <= 4:
                fail(f"{name} hop yaw rate is outside 0.3..4 rad/s")
            if "fHopYawAccel" in section and not 1 <= number(section, "fHopYawAccel") <= 20:
                fail(f"{name} hop yaw acceleration is outside 1..20 rad/s^2")
            if "fHopGravityScale" in section and not 0.25 <= number(section, "fHopGravityScale") <= 1:
                fail(f"{name} hop gravity scale is outside 0.25..1")
            if "fHopLaunchGain" in section and not 0.1 <= number(section, "fHopLaunchGain") <= 1:
                fail(f"{name} hop launch gain is outside 0.1..1")
            if "fHopGroundFriction" in section and not 0 <= number(section, "fHopGroundFriction") <= 100:
                fail(f"{name} hop ground friction is outside 0..100 m/s^2")
            if "fHopTouchdownGrip" in section and not 0 <= number(section, "fHopTouchdownGrip") <= 1:
                fail(f"{name} hop touchdown grip is outside 0..1")
        elif present_hop_keys:
            fail(f"{name} authors hopper bounce values without enabling the mode")
        hover = int(number(section, "bHoverBike")) if "bHoverBike" in section else 0
        if hover not in (0, 1):
            fail(f"{name}:bHoverBike must be 0 or 1")
        hover_profiles = {"Vehicle19", "Vehicle20", "Vehicle40", "Vehicle54", "Vehicle65"}
        if (name in hover_profiles) != bool(hover):
            fail(f"{name} hoverbike capability does not match the approved carrier contract")
        rotorcraft = int(number(section, "bRotorcraftPresentation")) \
            if "bRotorcraftPresentation" in section else 0
        if rotorcraft not in (0, 1):
            fail(f"{name}:bRotorcraftPresentation must be 0 or 1")
        if (name == "Vehicle20") != bool(rotorcraft):
            fail(f"{name} rotorcraft presentation does not match the Vertibird contract")
        if rotorcraft and (not hover or section.getint("bHoverRigidFlight", fallback=0) != 1):
            fail(f"{name} rotorcraft presentation requires rigid hover flight")
        vtol = int(number(section, "bVtol")) if "bVtol" in section else 0
        if vtol not in (0, 1):
            fail(f"{name}:bVtol must be 0 or 1")
        if (name in {"Vehicle40", "Vehicle54", "Vehicle65"}) != bool(vtol):
            fail(f"{name} vtol class does not match the recon craft contract")
        if vtol and (not hover or section.getint("bHoverRigidFlight", fallback=0) != 1):
            fail(f"{name} a vtol aircraft requires rigid hover flight")
        hover_keys = {
            "fHoverHeight", "fHoverSpring", "fHoverDamping", "fHoverBobAmplitude",
            "fHoverBobFrequency", "fHoverLateralDamping", "fHoverYawRateLow",
            "fHoverYawRateHigh", "fHoverYawFadeSpeed", "fHoverYawResponse",
        }
        present_hover_keys = set(section) & hover_keys
        if hover:
            missing_hover_keys = hover_keys - present_hover_keys
            if missing_hover_keys:
                fail(f"{name} is missing hover dynamics: {sorted(missing_hover_keys)}")
            if (human_powered or section.getint("bRigidDeck", fallback=0) != 1
                    or hopper or (number(section, "bHavokDrive") and not one_body)
                    or section.getint("bBicycle", fallback=0) != 0
                    or section.getint("bMotorcycle", fallback=0) != 1):
                fail(f"{name} hoverbike carrier contract is invalid")
            #the recon craft's pilot rides hidden inside the pod, the balloon pilot stands on the driver idle
            body_idle = {"Vehicle19": 0x000C3E, "Vehicle40": 0, "Vehicle54": 0x000C13, "Vehicle65": 0x000E76}.get(name, 0x24BA6C)
            if int(section.get("sBodyIdleID", "0"), 16) != body_idle:
                fail(f"{name} has the wrong hover body idle")
            hover_height_max = 400 if name in ("Vehicle20", "Vehicle40") else 80
            if not 8 <= number(section, "fHoverHeight") <= hover_height_max:
                fail(f"{name} hover height is outside 8..{hover_height_max} units")
            if not 5 <= number(section, "fHoverSpring") <= 120:
                fail(f"{name} hover spring is outside 5..120")
            if not 2 <= number(section, "fHoverDamping") <= 30:
                fail(f"{name} hover damping is outside 2..30")
            if not 0 <= number(section, "fHoverBobAmplitude") <= 8:
                fail(f"{name} hover bob amplitude is outside 0..8 units")
            if not 0 <= number(section, "fHoverBobFrequency") <= 4:
                fail(f"{name} hover bob frequency is outside 0..4 Hz")
            if not 0.1 <= number(section, "fHoverLateralDamping") <= 8:
                fail(f"{name} hover lateral damping is outside 0.1..8")
            low_rate = number(section, "fHoverYawRateLow")
            high_rate = number(section, "fHoverYawRateHigh")
            if not 5 <= high_rate <= low_rate <= 120:
                fail(f"{name} hover yaw rates must satisfy 5 <= high <= low <= 120 deg/s")
            if not 1 <= number(section, "fHoverYawFadeSpeed") <= 50:
                fail(f"{name} hover yaw fade speed is outside 1..50 m/s")
            if not 0.5 <= number(section, "fHoverYawResponse") <= 15:
                fail(f"{name} hover yaw response is outside 0.5..15")
        elif present_hover_keys:
            fail(f"{name} authors hover dynamics without enabling the mode")
        differential = int(number(section, "bDifferentialSteering")) \
            if "bDifferentialSteering" in section else 0
        if differential not in (0, 1):
            fail(f"{name}:bDifferentialSteering must be 0 or 1")
        if name == "Vehicle3" and number(section, "fBaseRest") != 0:
            fail("Vehicle3 must retain its authored Base height")
        if name == "Vehicle12":
            for key in ("WheelTravelUpF", "WheelTravelUpR", "WheelTravelDownF", "WheelTravelDownR"):
                if number(section, key) != 0:
                    fail(f"{name}:{key} must keep the wheels attached to the rigid frame")
            for key, expected in (("fDynamicsFrontDistance", 12.018), ("fDynamicsRearDistance", 23.787)):
                if abs(number(section, key) - expected) > 0.001:
                    fail(f"{name}:{key} must follow the rendered axle centres")
            if abs(number(section, "fProbeFrontPosX") - number(section, "fDynamicsFrontDistance")) > 0.001 \
                    or abs(number(section, "fProbeRearPosX") + number(section, "fDynamicsRearDistance")) > 0.001:
                fail("Vehicle12 wheel probes and suspension levers disagree")
        #the wheelchair's casters and the tank's tracks both steer by differential yaw
        if (name in {"Vehicle12", "Vehicle39", "Vehicle41", "Vehicle42", "Vehicle50"}) != bool(differential):
            fail(f"{name} differential steering does not match the skid-steer contract")
        if differential and (int(float(section.get("bBicycle", 0)))
                or int(float(section.get("bMotorcycle", 0)))):
            fail(f"{name} differential steering cannot use a single-track profile")
        #belt stops stand on the running face, tests/TrackBeltHarness.py holds each value to the drawn belt
        tracked = int(float(section.get("bTracked", 0)))
        if tracked and ("fTrackBeltThickness" not in section or not 0 < number(section, "fTrackBeltThickness") <= 10):
            fail(f"{name}:fTrackBeltThickness must give the belt's running face below its link centres")
        if not tracked and "fTrackBeltThickness" in section:
            fail(f"{name}:fTrackBeltThickness belongs to a tracked profile")
        differential_keys = {
            "fDifferentialYawRateLow", "fDifferentialYawRateHigh",
            "fDifferentialYawFadeSpeed", "fDifferentialYawResponse",
            "fDifferentialYawAcceleration",
        }
        if differential:
            missing_differential = differential_keys - set(section)
            if missing_differential:
                fail(f"{name} is missing differential steering values: {sorted(missing_differential)}")
            low_rate = number(section, "fDifferentialYawRateLow")
            high_rate = number(section, "fDifferentialYawRateHigh")
            if not 5 <= high_rate <= low_rate <= 90:
                fail(f"{name} differential yaw rates must satisfy 5 <= high <= low <= 90 deg/s")
            if not 0.5 <= number(section, "fDifferentialYawFadeSpeed") <= 20:
                fail(f"{name} differential yaw fade speed is outside 0.5..20 m/s")
            if not 0.5 <= number(section, "fDifferentialYawResponse") <= 12:
                fail(f"{name} differential yaw response is outside 0.5..12")
            if not 5 <= number(section, "fDifferentialYawAcceleration") <= 180:
                fail(f"{name} differential yaw acceleration is outside 5..180 deg/s^2")
        elif set(section) & differential_keys:
            fail(f"{name} authors differential steering values without enabling the mode")
        balance_steering = int(number(section, "bBalanceSteering")) \
            if "bBalanceSteering" in section else 0
        if balance_steering not in (0, 1):
            fail(f"{name}:bBalanceSteering must be 0 or 1")
        if balance_steering and not int(float(section.get("bBicycle", 0))):
            fail(f"{name} balance steering requires a single-track profile")
        rider_balance_keys = {
            "fRiderBalanceLimitG", "fRiderBalanceHoldTime", "fRiderBalanceMinSpeed",
        }
        present_rider_balance = set(section) & rider_balance_keys
        # Vehicle6, the skateboard carves past its balance by design
        if name in ("Vehicle6", "Vehicle8", "Vehicle17", "Vehicle18", "Vehicle19"):
            missing_rider_balance = rider_balance_keys - present_rider_balance
            if missing_rider_balance:
                fail(f"{name} is missing rider balance values: {sorted(missing_rider_balance)}")
            balance_limit = number(section, "fRiderBalanceLimitG")
            # 0 disables balance loss entirely - the hoverbike never throws its rider
            if not (balance_limit == 0 or 0 < balance_limit <= 2):
                fail(f"{name} rider balance limit must be 0 (disabled) or in (0, 2] g")
            if not 0.05 <= number(section, "fRiderBalanceHoldTime") <= 2:
                fail(f"{name} rider balance hold time must be in [0.05, 2] seconds")
            if not 0 <= number(section, "fRiderBalanceMinSpeed") <= 20:
                fail(f"{name} rider balance minimum speed must be in [0, 20] m/s")
        elif present_rider_balance:
            fail(f"{name} authors rider balance values without an approved exposed-rider profile")
        if "fCamYawFollowRate" in section and not 1 <= number(section, "fCamYawFollowRate") <= 20:
            fail(f"{name} camera yaw follow rate is outside 1..20")
        for steady in ("bSteadyCamera", "bSteadyRider", "bCamMountBehind", "bCamExitKeepsLook"):
            if steady in section and section.get(steady) not in ("0", "1"):
                fail(f"{name}:{steady} must be 0 or 1")
        # the steady rider frame is the bicycle-type rider's, a seated rider never reads it
        if section.get("bSteadyRider", "0") == "1" and not (
                section.get("bBicycle", "0") == "1" and section.get("bRiderViewModel", "1") == "1"):
            fail(f"{name}:bSteadyRider needs a bicycle-type rider (bBicycle=1, bRiderViewModel=1)")
        # Vehicle6, the skateboard rides the steady frame and takes no bump shake
        if name == "Vehicle6":
            if section.get("bSteadyCamera") != "1" or section.get("bSteadyRider") != "1":
                fail(f"{name} must ride the steady frame for its camera and rider")
            if number(section, "fCamRoadShake") != 0:
                fail(f"{name} must take no bump shake")
            if section.get("bCamMountBehind") != "1" or section.get("bCamExitKeepsLook") != "1":
                fail(f"{name} must start its camera behind the board and keep the camera's heading on exit")
        legacy_audio = sorted(set(section) & {"bSndRoll", "bSndPitch", "bSndIdle"})
        if legacy_audio:
            fail(f"{name} shadows global audio policy with {', '.join(legacy_audio)}")
        if number(section, "fMass") <= 0:
            fail(f"{name} mass must be positive")
        if number(section, "fDynamicsFrontDistance") <= 0 or number(section, "fDynamicsRearDistance") <= 0:
            fail(f"{name} axle distances must be positive")
        if number(section, "fDynamicsHalfTrack") < 0:
            fail(f"{name} half-track cannot be negative")
        suspension_track_keys = {"fSuspensionHalfTrackF", "fSuspensionHalfTrackR"} & set(section)
        if suspension_track_keys and suspension_track_keys != {
                "fSuspensionHalfTrackF", "fSuspensionHalfTrackR"}:
            fail(f"{name} must author both suspension half-tracks")
        for key in suspension_track_keys:
            if number(section, key) <= 0:
                fail(f"{name}:{key} must be positive")
        if number(section, "fDynamicsCGHeight") <= 0:
            fail(f"{name} CG height must be positive")
        gears = int(number(section, "iGears"))
        direct_drive = int(number(section, "bDirectDrive"))
        if not 1 <= gears <= MAX_GEARS:
            fail(f"{name} gear count is outside the solver contract (1..{MAX_GEARS})")
        if direct_drive not in (0, 1):
            fail(f"{name}:bDirectDrive must be 0 or 1")
        if direct_drive and gears != 1:
            fail(f"{name} direct drive must author exactly one ratio")
        final_drive = number(section, "fFinalDrive")
        reverse_ratio = number(section, "fReverseRatio")
        if final_drive <= 0 or reverse_ratio <= 0:
            fail(f"{name} final drive and reverse ratio must be positive")
        ratios = [number(section, f"fGearRatio{gear}") for gear in range(1, MAX_GEARS + 1)]
        if name in {"Vehicle39", "Vehicle41", "Vehicle42"}:
            if not tracked or number(section, "bAllWheelDrive") != 1:
                fail(f"{name} must drive both ends of the tracks")
            low_gears = [24.0, 13.0, 7.2] if name == "Vehicle42" else [20.0, 11.0, 6.5]
            if gears < 3 or direct_drive or ratios[:3] != low_gears:
                fail(f"{name} must use the calibrated first three gears {low_gears}")
            if any(ratios[i - 1] >= 1.9 * ratios[i] for i in range(1, gears)):
                fail(f"{name} gear steps must stay below 1.9")
        if name == "Vehicle33" and ratios[0] != 7.5:
            fail("Vehicle33 must use the calibrated 7.50 first gear")
        active_gears = 1 if direct_drive else gears
        for gear, ratio in enumerate(ratios[:active_gears], 1):
            if ratio <= 0:
                fail(f"{name}:fGearRatio{gear} must be positive")
            if gear > 1 and ratio >= ratios[gear - 2]:
                fail(f"{name} gear ratios must decrease as road speed increases")
        idle_rpm = number(section, "fEngineIdleRPM")
        redline_rpm = number(section, "fEngineRedlineRPM")
        if idle_rpm < 0 or redline_rpm <= idle_rpm:
            fail(f"{name} engine RPM range is invalid")
        if not direct_drive:
            down_rpm = number(section, "fShiftDownRPM")
            light_rpm = number(section, "fShiftUpLightRPM")
            full_rpm = number(section, "fShiftUpFullRPM")
            if not idle_rpm < down_rpm < light_rpm <= full_rpm < redline_rpm:
                fail(f"{name} shift RPM ordering is invalid")
        if (number(section, "fShiftUpTime") < 0.02
                or number(section, "fShiftDownTime") < 0.02
                or number(section, "fShiftCooldown") < 0
                or number(section, "fLimiterShiftDwell") < 0):
            fail(f"{name} shift timing is invalid")
        if number(section, "fReverseGovernorGain") <= 0:
            fail(f"{name} reverse governor gain must be positive")
        if number(section, "fTopSpeed") <= number(section, "fReverseMax"):
            fail(f"{name} top speed must exceed reverse speed")
        bicycle = int(float(section.get("bBicycle", 0)))
        motorcycle = int(float(section.get("bMotorcycle", 0)))
        motorized = not human_powered and not (bicycle and not motorcycle)
        if motorized:
            wheel_radius = number(section, "wheelRadiusUnitR")
            top_ratio = ratios[active_gears - 1] * final_drive
            target_rpm = abs(number(section, "fTopSpeed") / wheel_radius
                             * top_ratio) * 60 / (2 * math.pi)
            if name == "Vehicle4":
                if active_gears != 6:
                    fail("Vehicle4 must retain its six-speed gearbox")
                if full_rpm >= target_rpm * ratios[4] / ratios[5]:
                    fail("Vehicle4 must reach the full-load sixth gear shift before its target speed")
            if target_rpm >= redline_rpm * 0.90:
                fail(f"{name} target-speed RPM {target_rpm:.0f} leaves insufficient redline headroom")
            reverse_rpm = abs(number(section, "fReverseMax") / wheel_radius
                              * reverse_ratio * final_drive) * 60 / (2 * math.pi)
            if reverse_rpm >= redline_rpm:
                fail(f"{name} reverse target RPM {reverse_rpm:.0f} exceeds redline")
        torque_ceiling = 4000 if int(float(section.get("bTracked", 0))) or int(float(section.get("bMonsterTruck", 0))) else 1000
        if not 1 <= number(section, "fEngineTorque") <= torque_ceiling:
            fail(f"{name} engine torque is outside the runtime authoring range")
        inertia = number(section, "fEngineInertia") if "fEngineInertia" in section else 0
        if inertia != 0 and not 0.01 <= inertia <= 10:
            fail(f"{name} engine inertia must be zero or between 0.01 and 10 kg m^2")
        if name in FLYWHEEL_ENGINE_TORQUE:
            if inertia != 0:
                fail(f"{name} leaves its flywheel to the engine-sized estimate")
            torque = FLYWHEEL_ENGINE_TORQUE[name]
            if number(section, "fEngineTorque") != torque:
                fail(f"{name} flywheel calibration must retain {torque} Nm of engine torque")
        coast_speed = float(section.get("fCoastBrakeSpeed", 0))
        coast_gain = float(section.get("fCoastBrakeGain", 0))
        if coast_speed < 0 or coast_gain < 0:
            fail(f"{name} coast brake values cannot be negative")
        if (coast_speed > 0) != (coast_gain > 0):
            fail(f"{name} coast brake speed and gain must be enabled together")
        if (name == "Vehicle12") != (coast_speed > 0):
            fail(f"{name} coast brake does not match the Wheelchair-only contract")
        if number(section, "fSteerBlendEnd") <= number(section, "fSteerBlendStart"):
            fail(f"{name} steering blend range is inverted")
        if number(section, "SteerMin") > number(section, "SteerMax"):
            fail(f"{name} steering limits are inverted")
        for key in ("fRackInputRate", "fRackCenterRate"):
            if number(section, key) <= 0:
                fail(f"{name}:{key} must be positive degrees per second")
        for key in ("fGripSoft", "fGripHard", "fGripMetal", "fGripWood"):
            if not 0.2 <= number(section, key) <= 2.0:
                fail(f"{name}:{key} is outside the authored friction range")
        for key in ("wheelRadiusUnitF", "wheelRadiusUnitR", "restLengthF", "restLengthR",
                    "springStiffnessF", "springStiffnessR", "damperStiffnessF",
                    "damperStiffnessR", "fTireCornerStiffnessF", "fTireCornerStiffnessR"):
            if number(section, key) <= 0:
                fail(f"{name}:{key} must be positive")
        width_keys = {"wheelHalfWidthUnitF", "wheelHalfWidthUnitR"} & set(section)
        if width_keys and width_keys != {"wheelHalfWidthUnitF", "wheelHalfWidthUnitR"}:
            fail(f"{name} must author both wheel half widths")
        measured_bike = name in {"Vehicle52", "Vehicle53"}
        if bool(width_keys) != (name in WHEEL_GUARD_PROFILES or measured_bike):
            fail(f"{name} wheel half widths do not match the measured wheel-guard fleet")
        if width_keys:
            width_guard_family = (
                section.getint("bNodeWheels", fallback=0) == 1
                and not bicycle and not motorcycle and not human_powered
                and not differential and not hopper and not hover
                and not section.getint("bHoverRigidFlight", fallback=0)
            )
            if not width_guard_family and not measured_bike:
                fail(f"{name} measured wheel guard requires a motorized multi-track car")
            if not 0 < number(section, "wheelHalfWidthUnitF") <= number(section, "wheelRadiusUnitF"):
                fail(f"{name}:wheelHalfWidthUnitF must be in (0, radius]")
            if not 0 < number(section, "wheelHalfWidthUnitR") <= number(section, "wheelRadiusUnitR"):
                fail(f"{name}:wheelHalfWidthUnitR must be in (0, radius]")
        if "fWheelPresentationCap" in section:
            if not 0 <= number(section, "fWheelPresentationCap") <= 45:
                fail(f"{name}:fWheelPresentationCap must be in [0, 45]")
        render_shadow = section.getint("bSuspensionRenderShadow", fallback=0)
        if render_shadow not in (0, 1):
            fail(f"{name}:bSuspensionRenderShadow must be 0 or 1")
        if bool(render_shadow) != (name in SUSPENSION_SHADOW_PROFILES):
            fail(f"{name} suspension shadow does not match the measured rollout")
        contact_authority = section.getint("bSuspensionContactAuthority", fallback=0)
        if contact_authority not in (0, 1):
            fail(f"{name}:bSuspensionContactAuthority must be 0 or 1")
        if bool(contact_authority) != (name in SUSPENSION_AUTHORITY_PROFILES):
            fail(f"{name} contact authority does not match the measured rollout")
        conserve_partial_load = section.getint("bConservePartialTireLoad", fallback=0)
        if conserve_partial_load not in (0, 1):
            fail(f"{name}:bConservePartialTireLoad must be 0 or 1")
        if bool(conserve_partial_load) != (name in PARTIAL_LOAD_CONSERVATION_PROFILES):
            fail(f"{name} partial tyre load conservation does not match the measured rollout")
        if conserve_partial_load and not contact_authority:
            fail(f"{name} partial tyre load conservation requires contact authority")
        partial_support_recovery = section.getint("bPartialSupportRecovery", fallback=0)
        if partial_support_recovery not in (0, 1):
            fail(f"{name}:bPartialSupportRecovery must be 0 or 1")
        if bool(partial_support_recovery) != (name in PARTIAL_SUPPORT_RECOVERY_PROFILES):
            fail(f"{name} partial support recovery does not match the measured rollout")
        if partial_support_recovery and not conserve_partial_load:
            fail(f"{name} partial support recovery requires coupled partial tyre load")
        if contact_authority:
            if section.getint("bSuspensionRenderShadow", fallback=0) != 1 \
                    or section.getint("bHavokDrive", fallback=0) != 1 \
                    or section.getint("bOneBody", fallback=0) != 1 \
                    or section.getint("bNodeWheels", fallback=0) != 1:
                fail(f"{name} contact authority requires shadowed one-body Havok wheels")
            if section.getint("bSuspensionWrenchLimit", fallback=0) != 1:
                fail(f"{name} contact authority requires its whole-body wrench limit")
            wrench_keys = {"fHkSuspAngularAccel", "fHkSuspAngularSpeed"}
            if wrench_keys - set(section):
                fail(f"{name} contact authority must author angular safety limits")
            if not 10 <= number(section, "fHkSuspAngularAccel") <= 720:
                fail(f"{name}:fHkSuspAngularAccel must be in [10, 720] deg/s^2")
            if not 10 <= number(section, "fHkSuspAngularSpeed") <= 360:
                fail(f"{name}:fHkSuspAngularSpeed must be in [10, 360] deg/s")
            travel_keys = {"springCompressionF", "springCompressionR",
                           "springDroopF", "springDroopR",
                           "WheelTravelDownF", "WheelTravelDownR"}
            if travel_keys - set(section):
                fail(f"{name} contact authority must author compression and droop separately")
            for key in travel_keys:
                if number(section, key) < 0:
                    fail(f"{name}:{key} cannot be negative")
        bump_stop = section.getint("bSuspensionBumpStop", fallback=0)
        if bump_stop not in (0, 1):
            fail(f"{name}:bSuspensionBumpStop must be 0 or 1")
        if bool(bump_stop) != (name in SUSPENSION_BUMP_PROFILES):
            fail(f"{name} suspension bump stop does not match the measured rollout")
        if bump_stop:
            if not contact_authority:
                fail(f"{name} suspension bump stop requires contact authority")
            bump_keys = {"springCompressionF", "springCompressionR",
                         "WheelTravelUpF", "WheelTravelUpR",
                         "WheelBumpStartF", "WheelBumpStartR"}
            if bump_keys - set(section):
                fail(f"{name} suspension bump stop requires physical and visual compression")
            compression_f = number(section, "springCompressionF")
            compression_r = number(section, "springCompressionR")
            hard_f = number(section, "WheelTravelUpF")
            hard_r = number(section, "WheelTravelUpR")
            soft_f = number(section, "WheelBumpStartF")
            soft_r = number(section, "WheelBumpStartR")
            if not 0 <= soft_f <= hard_f <= compression_f \
                    or not 0 <= soft_r <= hard_r <= compression_r \
                    or soft_f >= compression_f or soft_r >= compression_r:
                fail(f"{name} suspension bump stop requires soft <= hard <= physical travel")
        coupled_body = section.getint("bSuspensionCoupledBody", fallback=0)
        if coupled_body not in (0, 1):
            fail(f"{name}:bSuspensionCoupledBody must be 0 or 1")
        if bool(coupled_body) != (name in COUPLED_SUSPENSION_BODY_PROFILES):
            fail(f"{name} coupled suspension body does not match the measured rollout")
        if coupled_body and not bump_stop:
            fail(f"{name} coupled suspension body requires its bounded bump stop")
        wrench_limit = section.getint("bSuspensionWrenchLimit", fallback=0)
        if wrench_limit not in (0, 1):
            fail(f"{name}:bSuspensionWrenchLimit must be 0 or 1")
        if wrench_limit and not contact_authority:
            fail(f"{name} suspension wrench limit is reserved for contact authority")
        visual_droop_keys = {"WheelTravelDownF", "WheelTravelDownR"} & set(section)
        if visual_droop_keys and visual_droop_keys != {"WheelTravelDownF", "WheelTravelDownR"}:
            fail(f"{name} must author both visual droop limits")
        for key in ("springTravelF", "springTravelR", "WheelTravelUpF", "WheelTravelUpR"):
            if number(section, key) < 0:
                fail(f"{name}:{key} cannot be negative")
        for key in visual_droop_keys:
            if not 0 <= number(section, key) <= 45:
                fail(f"{name}:{key} must be in [0, 45]")
        if name in {"Vehicle13", "Vehicle57"}:
            if number(section, "WheelTravelUpF") < 8 \
                    or number(section, "WheelTravelUpR") < 8 \
                    or number(section, "WheelTravelDownF") < 6 \
                    or number(section, "WheelTravelDownR") < 6:
                fail(f"{name} must retain its reviewed visual wheel envelope")
            if abs(number(section, "WheelBumpStartF") - 2.25) > 0.001 \
                    or abs(number(section, "WheelBumpStartR") - 5.5) > 0.001:
                fail(f"{name} must retain its measured compression onsets")
        rolling = section.getint("bRollingTyreSupport", fallback=0)
        if rolling not in (0, 1) or bool(rolling) != (name in ROLLING_TYRE_PROFILES):
            fail(f"{name} rolling tyre support does not match the measured rollout")
        compliant = section.getint("bCompliantSuspension", fallback=0)
        if compliant not in (0, 1) or compliant != int(name == "Vehicle7"):
            fail(f"{name}: compliant suspension rollout is reserved for Vehicle7")
        if compliant and not rolling:
            fail(f"{name}: compliant suspension requires rolling tyre support")
        if rolling and not section.getint("bSupportRide", fallback=0):
            fail(f"{name}: rolling tyre support requires support ride")
        if name == "Vehicle7":
            for key, expected in (("fDynamicsCGHeight", 43), ("fSeat1stZ", 100),
                                  ("fDriverSeatFwd", -10), ("fDriverSeatSide", 29),
                                  ("fDriverSeatZ", 20), ("fHitchZ", 35)):
                if abs(number(section, key) - expected) > 0.001:
                    fail(f"Vehicle7:{key} must retain the original chassis height")
            for key, expected in (("WheelUpF", -8.39), ("WheelUpR", -8.39),
                                  ("WheelTravelUpF", 4.75), ("WheelTravelUpR", 4.0),
                                  ("WheelTravelDownF", 10.0), ("WheelTravelDownR", 10.0),
                                  ("WheelBumpStartF", 4.25), ("WheelBumpStartR", 3.5),
                                  ("springCompressionF", 4.75),
                                  ("springCompressionR", 4.0),
                                  ("springDroopF", 10.0), ("springDroopR", 10.0),
                                  ("fHkGroundKickMaxDelta", 0.0), ("fHkGroundKickMaxUpSpeed", 0.0),
                                  ("fHkTravelGain", 1.0), ("fHkHeaveGain", 1.0),
                                  ("fHkSuspAngularAccel", 120.0),
                                  ("fHkSuspAngularSpeed", 90.0)):
                if abs(number(section, key) - expected) > 0.001:
                    fail(f"Vehicle7:{key} must retain the measured visual envelope")
            if not OLD_RUSTY_CLEARANCE.exists():
                fail("Vehicle7 wheel-well clearance report is missing")
            clearance = json.loads(OLD_RUSTY_CLEARANCE.read_text(encoding="utf-8"))
            if not clearance.get("passed") or not clearance.get("front_cap_passed"):
                fail("Vehicle7 wheel-well clearance report did not pass")
            if abs(float(clearance["recommended_axle_caps"]["front"])
                    - number(section, "WheelTravelUpF")) > 0.001:
                fail("Vehicle7 front travel must match the measured wheel-well cap")
            linkage = clearance.get("reviewed_linkage_envelope") or {}
            if abs(float(linkage.get("compression", -1))
                    - number(section, "WheelTravelUpF")) > 0.001 \
                    or abs(float(linkage.get("droop", -1))
                        - number(section, "WheelTravelDownF")) > 0.001:
                fail("Vehicle7 render limits must match the reviewed linkage envelope")
        if name == "Vehicle2":
            if abs(number(section, "WheelTravelUpF") - 8.0) > 0.001 \
                    or abs(number(section, "WheelTravelUpR") - 8.0) > 0.001 \
                    or abs(number(section, "WheelTravelDownF") - 6.0) > 0.001 \
                    or abs(number(section, "WheelTravelDownR") - 6.0) > 0.001:
                fail("Vehicle2 must retain its reviewed 8-up/6-down visual envelope")
            if abs(number(section, "WheelBumpStartF") - 4.75) > 0.001 \
                    or abs(number(section, "WheelBumpStartR") - 7.0) > 0.001:
                fail("Vehicle2 must retain its measured compression onsets")
            for key in ("springCompressionF", "springCompressionR",
                        "springDroopF", "springDroopR"):
                if abs(number(section, key) - 14.0) > 0.001:
                    fail(f"Vehicle2:{key} must retain the authored physical travel")
            for key, expected in (("fHkTravelGain", 1.0), ("fHkHeaveGain", 1.0),
                                  ("fHkSuspAngularAccel", 120.0),
                                  ("fHkSuspAngularSpeed", 90.0)):
                if abs(number(section, key) - expected) > 0.001:
                    fail(f"Vehicle2:{key} must retain the reviewed suspension value")
        if name == "Vehicle1":
            for key, expected in (("fSuspensionHalfTrackF", 72.86),
                                  ("fSuspensionHalfTrackR", 73.14),
                                  ("WheelTravelUpF", 8.0), ("WheelTravelUpR", 8.0),
                                  ("WheelTravelDownF", 6.0), ("WheelTravelDownR", 6.0),
                                  ("WheelBumpStartF", 8.0), ("WheelBumpStartR", 8.0),
                                  ("springCompressionF", 30.0),
                                  ("springCompressionR", 30.0),
                                  ("springDroopF", 30.0), ("springDroopR", 30.0),
                                  ("fHkTravelGain", 1.0), ("fHkHeaveGain", 1.0),
                                  ("fHkSuspAngularAccel", 120.0),
                                  ("fHkSuspAngularSpeed", 90.0)):
                if abs(number(section, key) - expected) > 0.001:
                    fail(f"Vehicle1:{key} must retain the reviewed open-linkage value")
        fuel_on = number(section, "bFuel")
        fuel_rate = number(section, "fFuelBase")
        if fuel_on not in (0, 1):
            fail(f"{name}:bFuel must be 0 or 1")
        if not fuel_on and fuel_rate != 0:
            fail(f"{name} disables fuel but retains nonzero base consumption")
        if section.get("bReactorCoolant", "0") == "1":
            if not fuel_on or fuel_rate != 0:
                fail(f"{name} coolant maintenance requires fuel enabled with zero combustion draw")
        elif section.get("bFlamerFuel", "0") == "1":
            #fFuelBase is the pilot light's rounds a minute, the burner's own draw is the balloon model's
            if not fuel_on or fuel_rate <= 0 or number(section, "fFuelCap") / fuel_rate < 60:
                fail(f"{name} flamer fuel needs the tank on and an hour of pilot light at least")
        elif fuel_on:
            if fuel_rate <= 0:
                fail(f"{name} enables fuel without positive consumption")
            endurance = number(section, "fFuelCap") * 1000 / (37.5 * fuel_rate) / 60
            maximum_endurance = 180 if section.get("bMonsterTruck", "0") == "1" \
                else (90 if section.get("bFuelCells", "0") == "1" else 50)
            if not 20 <= endurance <= maximum_endurance:
                fail(f"{name} 4500 RPM fuel endurance {endurance:.1f} min is outside 20..{maximum_endurance}")
        pitch_max = 3.0 if section.get("bRigidDeck", "0") == "1" else 2.0
        if not 0.5 <= number(section, "fChassisPitchFrequency") <= pitch_max:
            fail(f"{name} chassis pitch frequency is outside 0.5..{pitch_max:.1f} Hz")
        if not 0.5 <= number(section, "fChassisPitchDamping") <= 1.2:
            fail(f"{name} chassis pitch damping is outside 0.5..1.2")


def validate_vehicle_sounds(parser):
    """Per-vehicle one-shot paths must point at real staged files, 'none' silences a slot."""
    for name in FORMS:
        section = parser[name]
        if "fSndDoorEnterGain" in section and not 0 <= number(section, "fSndDoorEnterGain") <= 1:
            fail(f"{name}:fSndDoorEnterGain must be in [0, 1]")
        for key in sorted(OPTIONAL_SOUND_KEYS & set(section)):
            value = section[key]
            if value.lower() == "none":
                continue
            lowered = value.lower()
            if lowered.startswith("fx\\"):
                continue
            if not lowered.startswith("data\\sound\\"):
                fail(f"{name}:{key}={value} must be a Data\\Sound path, an fx\\ BSA path, or none")
            staged = ROOT / "mod" / value[len("Data\\"):].replace("\\", "/").lower()
            if key in {"sSndSuspensionFolder", "sSndBodyKnockFolder", "sSndChassisCrashFolder"} \
                    and not value.endswith("\\"):
                fail(f"{name}:{key}={value} must end with a backslash")
            #any slot may point at a folder of random variants via a trailing backslash
            if value.endswith("\\"):
                if not staged.is_dir() or not any(staged.glob("*.wav")):
                    fail(f"{name}:{key}={value} has no staged wavs under mod/")
            elif not staged.is_file():
                fail(f"{name}:{key}={value} is not staged under mod/")
        #a voice root stands in for the living horse's folder, the cues sit in its subfolders
        voice = section.get("sMountVoice")
        if voice is not None:
            staged = ROOT / "mod" / voice[len("Data\\"):].replace("\\", "/").lower()
            if not voice.lower().startswith("data\\sound\\") or not voice.endswith("\\"):
                fail(f"{name}:sMountVoice={voice} must be a Data\\Sound folder ending with a backslash")
            elif not staged.is_dir() or not any(staged.rglob("*.wav")):
                fail(f"{name}:sMountVoice={voice} has no staged wavs under mod/")


def validate_destructibles(parser):
    if "Destructibles" not in parser:
        fail("Destructibles section is missing")
    section = parser["Destructibles"]
    missing = REQUIRED_DESTRUCTIBLES - set(section)
    if missing:
        fail(f"shipped destructible definitions are missing: {sorted(missing)}")
    for editor_id, value in section.items():
        parts = [part.strip() for part in value.split(",")]
        if len(parts) not in (2, 3):
            fail(f"Destructibles:{editor_id} must be breakKJ,workKJ with an optional class")
        try:
            break_energy, impact_work = map(float, parts[:2])
        except ValueError:
            fail(f"Destructibles:{editor_id} contains a non-numeric energy")
        if not math.isfinite(break_energy) or not math.isfinite(impact_work):
            fail(f"Destructibles:{editor_id} contains a non-finite energy")
        if not 0 < impact_work <= break_energy:
            fail(f"Destructibles:{editor_id} must satisfy 0 < work <= break")
        if len(parts) == 3 and parts[2].lower() not in IMPACT_CLASSES:
            fail(f"Destructibles:{editor_id} names unknown impact class {parts[2]}")



def impact_folder_ok(path):
    if not path or len(path) > 200:
        return False
    if "/" in path or ".." in path or ":" in path:
        return False
    lowered = path.lower()
    if not (lowered.startswith("data\\") or lowered.startswith("fx\\")):
        return False
    return path.endswith("\\")


def validate_impacts():
    """Model audio/VehicleImpactProfile.cpp exactly, one desk failure per runtime rejection.

    The impacts parser is strict: any rejection invalidates the whole file and the feature
    stays off, so a value this model rejects is a value the game will silently not use.
    """
    if not IMPACTS_INI.exists():
        fail("config/NewVegasDrivablesImpacts.ini is missing")
    parser = configparser.ConfigParser(interpolation=None, strict=True)
    parser.optionxform = str
    try:
        parser.read(IMPACTS_INI, encoding="utf-8")
    except configparser.Error as error:
        fail(f"impacts ini does not parse: {error}")
    for section in parser.sections():
        if section == "General":
            for key, value in parser[section].items():
                if key not in IMPACT_GENERAL:
                    fail(f"impacts General:{key} is not a runtime key")
                minimum, maximum = IMPACT_GENERAL[key]
                try:
                    parsed = float(value)
                except ValueError:
                    fail(f"impacts General:{key}={value} is not numeric")
                if not math.isfinite(parsed) or not minimum <= parsed <= maximum:
                    fail(f"impacts General:{key}={value} is outside [{minimum}, {maximum}]")
        elif section == "MaterialMap":
            for key, value in parser[section].items():
                if not key.isdigit() or int(key) >= 40:
                    fail(f"impacts MaterialMap:{key} is not a raw material index below 40")
                if value.lower() not in IMPACT_CLASSES:
                    fail(f"impacts MaterialMap:{key}={value} is not a known class")
        elif section.startswith("ImpactBank."):
            bank = section[len("ImpactBank."):]
            if bank.isdigit():
                if int(bank) >= 40:
                    fail(f"impacts bank section {section} exceeds the raw material range")
            elif bank.lower() not in IMPACT_CLASSES:
                fail(f"impacts bank section {section} names an unknown class")
            for key, value in parser[section].items():
                if key not in IMPACT_BANK_KEYS:
                    fail(f"impacts {section}:{key} is not a runtime key")
                if key == "fGainDb":
                    try:
                        gain = float(value)
                    except ValueError:
                        fail(f"impacts {section}:fGainDb={value} is not numeric")
                    if not math.isfinite(gain) or not -60.0 <= gain <= 20.0:
                        fail(f"impacts {section}:fGainDb={value} is outside [-60, 20]")
                else:
                    if not impact_folder_ok(value):
                        fail(f"impacts {section}:{key}={value} fails the runtime path shape")
                    if value.lower().startswith("data\\") and DEPLOY_ROOT.exists():
                        relative = value[len("Data\\"):].replace("\\", "/")
                        if not (DEPLOY_ROOT / relative).is_dir():
                            fail(f"impacts {section}:{key}={value} is not staged in the mod folder")
        elif section == "ImpactOverrides":
            for key, value in parser[section].items():
                if len(key) >= 64:
                    fail(f"impacts override {key} exceeds the 63 character editor id limit")
                if value.lower() not in IMPACT_CLASSES:
                    fail(f"impacts override {key}={value} is not a known class")
        else:
            fail(f"impacts section [{section}] is not a runtime section")


def validate_config_keys(parser):
    source = SOURCE.read_text(encoding="utf-8") + CONFIG_KEYS_SOURCE.read_text(encoding="utf-8")
    accepted = set(re.findall(r'key == "([^"]+)"', source))
    #ApplyKey also dispatches through static key to member tables
    accepted.update(re.findall(r'\{\s*"([^"]+)",\s*&Config::\w+', source))
    #ApplyKey hands fBalloon* and fGlider* to their own key tables
    balloon = (ROOT / "dynamics/BalloonDynamics.h").read_text(encoding="utf-8")
    accepted.update(re.findall(r'\{\s*"(fBalloon\w+)",\s*&Params::\w+', balloon))
    glider = (ROOT / "dynamics/GliderDynamics.h").read_text(encoding="utf-8")
    accepted.update(re.findall(r'\{\s*"(fGlider\w+)",\s*&Params::\w+', glider))
    #ApplyPassengerKey dispatches seat fields by prefix, not by a literal compare
    passenger = re.compile(r'^(?:[sf]Passenger\d?(Creature)?'
        r'(IdleID|Skeleton|FwdOffset|SideOffset|ZOffset|YawOffset|CapsuleSideOffset)'
        r'|[sf]Passenger\d?(DoorNode|WeaponID|SecondWeaponID|LookArc|HullCover)'
        r'|bPassenger\d?(Creature)?Enclosed|bPassenger\d?(Door|FirstPerson|Pedals))$')
    #sAudioProfile is optional per vehicle and selects a runtime audio profile by name
    #the heap watch reads its own [Advanced] keys straight from the file
    special = {"iConfigVersion", "sForm", "sDebugSpawnRef", "sAudioProfile", "bHeapWatch", "iHeapWatchBlocks", "bViewAudit", "bViewAuditQuit", "sViewAuditOnly", "bRefQuarantine", "bPackageLoadWatch", "bFixSavedSearchPackages", "sRoadLandTextures", "sRoadMeshes"}
    ini_keys = {
        key for section in parser.sections() if section not in ("Destructibles", "WorldSites")
        for key in parser[section] if not passenger.match(key)
    }
    unknown_ini = sorted(ini_keys - accepted - special)
    if unknown_ini:
        fail(f"INI contains keys ignored by ApplyKey: {', '.join(unknown_ini)}")
    runtime_required_match = re.search(
        r'requiredProfileKeys\[\]\s*=\s*\{(.*?)\n\s*\};', source, re.S
    )
    if not runtime_required_match:
        fail("runtime required-profile key table was not found")
    runtime_required = set(re.findall(r'"([^"]+)"', runtime_required_match.group(1)))
    if runtime_required != PROFILE_KEYS:
        fail(
            "runtime/offline required-profile keys differ: "
            f"runtime-only={sorted(runtime_required - PROFILE_KEYS)}, "
            f"offline-only={sorted(PROFILE_KEYS - runtime_required)}"
        )
    runtime_mount_match = re.search(
        r'requiredLivingMountKeys\[\]\s*=\s*\{(.*?)\n\s*\};', source, re.S
    )
    if not runtime_mount_match:
        fail("runtime required living-mount key table was not found")
    runtime_mount_required = set(re.findall(r'"([^"]+)"', runtime_mount_match.group(1)))
    if runtime_mount_required != LIVING_MOUNT_KEYS:
        fail(
            "runtime/offline living-mount keys differ: "
            f"runtime-only={sorted(runtime_mount_required - LIVING_MOUNT_KEYS)}, "
            f"offline-only={sorted(LIVING_MOUNT_KEYS - runtime_mount_required)}"
        )


def validate_native_menu():
    for name in ("DrivablesNVSE.json", "DrivablesRacing.json"):
        if (ROOT / "mod" / "MCM" / name).exists():
            fail(f"retired MCM registration remains: {name}")

    menu_source = (ROOT / "drivables" / "ConfigMenu.cpp").read_text(encoding="utf-8")
    global_menu_source = menu_source.split("const GlobalSettingDef kGlobalSettings", 1)[1].split("const GlobalSettingDef kWeaponSettings", 1)[0]
    native_paths = {
        f"{section}:{key}" for section, key in re.findall(
            r'&Config::\w+,\s*"([^"]+)",\s*"([^"]+)"', global_menu_source
        )
    }
    expected_native_paths = {
        "Handling:iHandlingPreset", "Handling:fLateralGripScale", "Handling:iJumpAssist", "Handling:bEasyRoads",
        "Handling:bMountViewSteer", "Handling:bRiderLoad", "Handling:bRiderLimbs", "Handling:bFitShortDriver",
        "Keys:bAutoHeadlights", "Keys:bHornNPCReactions",
        "Keys:iKeyLookBack", "Keys:iKeyHandbrake", "Keys:iKeyHorn",
        "Keys:iKeyLights", "Keys:iKeyWeaponToggle", "Keys:iKeyRadioToggle",
        "Keys:iKeyHorseWhistle", "Keys:iKeyLandingGear", "Keys:iKeyPayload", "Keys:iKeyCruise",
        "Keys:iKeyRadioNext", "Keys:iKeyFlip", "Keys:iKeyIgnition",
        "Keys:iKeyConfigMenu", "Keys:iPadConfigMenu", "Camera:iCameraMotion", "Camera:fSpeedFov",
        "Camera:fCamPullback", "Camera:bCameraDirector",
        "Camera:bCameraRoadShake", "Camera:bCameraImpactEffects",
        "Camera:bRememberVehiclePOV",
        "Camera:bCameraDynamicFov", "Camera:bCameraRoll",
        "Camera:bCameraJumpSlowmo", "Camera:fMissileCameraChance", "Camera:bCamMountBehind",
        "Camera:bCamExitKeepsLook", "Display:iSpeedUnits",
        "Display:iRoadDashboardMode", "Display:bDrivingHeadingStrip", "Display:bDrivingNativeCompass", "Audio:bSndRoll", "Audio:bSndPitch",
        "Audio:bSndIdle", "Damage:fRunOverMinSpeed",
        "Damage:fRunOverDamageMinSpeed", "Damage:fRunOverDamageMult",
        "Damage:fRunOverForcePerMS", "Damage:fCrashMinSpeed", "Damage:bVehicleDeformation",
        "Horses:bHorseMapMarker", "Horses:bHorseGreetings", "Horses:bHorseRecoverySounds",
        "Horses:bRiderLanterns", "Horses:bHorseLantern", "Horses:bHorseSaddleGuns",
        "Horses:iHorseAffinityFeedback", "Horses:fHorseAffinityVolume", "Horses:bHorseAffinityReducedMotion",
        "Audio:bStingers", "Audio:fStingerVolume", "Camera:bRaceFlyby", "Keys:iKeyBoost",
        "Keys:iKeyAirLeanForward", "Keys:iKeyAirLeanBack",
        "Display:bRidePopups",
        "Display:bStuntXP",
        "World:bWorldPlacements", "World:bWorldSites", "World:bWorldBicycle", "World:bWorldMotorbike", "World:bWorldPlane",
        "World:bWorldSkateboardNorth", "World:bWorldSkateboardEast", "World:bWorldSkateboardNellis",
        "World:bWorldPogo", "World:bWorldUnicycle",
        "World:bWorldOldRustyCar", "World:bWorldPatrolCar",
        "World:bWorldHotrod", "World:bWorldTruckJunction", "World:bWorldTruckPowder", "World:bWorldDeathCar", "World:bWorldInterceptor", "World:bWorldDeSoto", "World:bWorldPershing",
        "World:bWorldWheelchairClinic", "World:bWorldWheelchairMcCarran", "World:bWorldBicycleMcCarran", "World:bWorldBoat", "World:bWorldGolfCart", "World:bWorldPatrolCarHighway", "World:bWorldVertibird", "World:bWorldCorvega", "World:bWorldB29", "World:bWorldApocalypticBuggy", "World:bWorldType736", "World:bWorldHighwayman", "World:bWorldHopperVault21", "World:bWorldHopperNovac", "World:bWorldHoverBike",
    }
    expected_native_paths.update({
        'Display:bVehicleDust',
        'Display:bGlassRain',
        'World:bJerrycanLoot',
        'World:fJerrycanLootChance',
        'World:fJerrycanValue',
        'World:fFuelUse',
        'Horses:bHorseFeedDrops',
        'Keys:iKeyWork',
        'Keys:iKeyFlare', 'Keys:iKeyThermal',
        'Keys:iKeyTrimToggle', 'Keys:iKeyTrimUp', 'Keys:iKeyTrimDown',
        'Keys:iKeyTrimIn', 'Keys:iKeyTrimOut', 'Keys:iKeyTrimReset',
        'World:bVendorJerryCans',
        'World:bVendorCoolant',
        'World:bCoolantLoot',
        'World:fCoolantLootChance',
        'World:bWorldAlienCraft',
        'Horses:bWildHorses',
        'World:bWorldArmyTrucks',
        'World:bWorldFireTrucks',
        'World:bWorldBucketLoader',
        'World:bWorldCommonwealthTank',
        'World:bWorldMarineAPC',
        'World:bWorldMotorChariot',
        'World:bWorldKhanScramblers',
        'World:bWorldFighterJet',
        'World:bWorldStreetCleaner',
        'World:bWorldTrailerCampGolf',
        'World:bWorldHovercraft',
        'World:bWorldTandem188',
        'World:bWorldFusionFlea',
        'World:bWorldMountsOnly',
        'World:bWorldTrailerForlornHope',
        'World:bWorldVehicleSpawning',
        'World:bWorldWoodenCart188',
        'World:bWorldWoodenCartGrub',
        'Encounters:bEncounterHitSquadNCR',
        'Encounters:bEncounterHitSquadLegion',
        'Encounters:bEncounterHitSquadTalon',
        'Encounters:bEncounterHitSquadRegulator',
        'Encounters:bEncounterHitSquadNCRAir',
        'Encounters:bEncounterDogfightAlien',
        'Encounters:bEncounterBossNCRArmour',
        'Encounters:bEncounterBossFiendWarlord',
        'Encounters:bEncounterBossLegionChariot',
        'Encounters:bEncounterBossRaiderRam',
        'Garage:bAutoStoreParked',
        'Garage:bFreeCustomisation',
        'Garage:bFreeDelivery',
        'Garage:fDeliveryFeeMultiplier',
        'Garage:fPriceMultiplier',
    })
    if native_paths != expected_native_paths:
        fail(
            "native global settings differ from the player-facing contract: "
            f"missing={sorted(expected_native_paths - native_paths)}, "
            f"extra={sorted(native_paths - expected_native_paths)}"
        )


def validate_world_sites(rows):
    """[WorldSites] rows the runtime reads itself: name=worldspace,vehicle,x,y,z,heading, a vehicle a profile names."""
    profile_forms = set()
    for path in (ROOT / "config/NewVegasDrivables.ini",):
        profile_forms.update(re.findall(r"^sForm=New Vegas Drivables\.esm\|([0-9A-Fa-f]+)", path.read_text(encoding="utf-8"), re.M))
    for name, value in rows.items():
        fields = [field.strip() for field in value.split(",")]
        if len(fields) != 6:
            fail(f"WorldSites:{name} needs worldspace,vehicle,x,y,z,heading")
            continue
        if not fields[1].startswith("Drv"):
            fail(f"WorldSites:{name} vehicle {fields[1]} is not a Drivables vehicle editor id")
        try:
            x, y, z, heading = (float(field) for field in fields[2:])
        except ValueError:
            fail(f"WorldSites:{name} has a position or heading that is not a number")
            continue
        if not (0 <= heading < 6.3) or max(abs(x), abs(y)) > 200000:
            fail(f"WorldSites:{name} heading or position is out of range")


def validate_steady_rides(parser):
    """The [Camera] steady lists name only rides the runtime knows."""
    policy = (ROOT / "drivables" / "RideControlsPolicy.h").read_text(encoding="utf-8")
    names = re.search(r"kRideNames\[kRideCount\] = \{(.*?)\};", policy, re.S)
    if not names:
        fail("kRideNames was not found in the runtime source")
    rides = {name.lower() for name in re.findall(r'"([^"]+)"', names.group(1))} | {"none"}
    for key in ("sSteadyRiderRides", "sSteadyCameraRides"):
        value = parser.get("Camera", key, fallback=None)
        if value is None:
            fail(f"Camera:{key} must be present")
        listed = [name.strip().lower() for name in value.split(",") if name.strip()]
        unknown = sorted(set(listed) - rides)
        if unknown:
            fail(f"Camera:{key} names no ride: {', '.join(unknown)}")


def validate_value_shapes(parser):
    """Every INI value must survive ConfigValueValid, which is a shape whitelist.

    A string-valued key that is not listed there parses as a float, fails, and the runtime
    silently keeps the inherited value. That is how sAudioProfile shipped dead once.
    """
    source = CONFIG_KEYS_SOURCE.read_text(encoding="utf-8")
    match = re.search(r"\bbool ConfigValueValid\(.*?\n\t\}", source, re.S)
    if not match:
        fail("ConfigValueValid was not found in the runtime source")
    body = match.group(0)
    head, _, rest = body.partition("UInt32 parsedUInt")
    hex_block, _, _ = rest.partition("key[0] == 'i'")
    string_keys = set(re.findall(r'key == "([^"]+)"', head))
    hex_keys = set(re.findall(r'key == "([^"]+)"', hex_block))
    for section in parser.sections():
        if section == "Destructibles":
            continue
        if section == "WorldSites":
            validate_world_sites(parser[section])
            continue
        for key, value in parser[section].items():
            if key in ("iConfigVersion", "sForm", "sDebugSpawnRef", "sViewAuditOnly", "sRoadLandTextures", "sRoadMeshes"):
                continue
            if re.fullmatch(r"sPassenger[123]?(?:Creature)?Skeleton", key):
                if len(value) >= 128:
                    fail(f"{section}:{key} exceeds the model path capacity")
                continue
            if re.fullmatch(r"sPassenger[123]?DoorNode", key):
                if not value or len(value) >= 32:
                    fail(f"{section}:{key} must name a node within the seat's 31 characters")
                continue
            if re.fullmatch(r"sPassenger[123]?(?:(?:Creature)?Idle|(?:Second)?Weapon)ID", key):
                try:
                    valid = 0 <= int(value, 16) <= 0xFFFFFF
                except ValueError:
                    valid = False
                if not valid:
                    fail(f"{section}:{key} is not a low form id")
                continue
            if key in string_keys:
                if not value:
                    fail(f"{section}:{key} is empty but the runtime requires a non-empty string")
                continue
            if key in hex_keys:
                #a livery list carries several ids
                try:
                    for piece in value.split(","):
                        int(piece, 16)
                except ValueError:
                    fail(f"{section}:{key}={value} is not hexadecimal")
                continue
            if key[:1] in ("i", "b"):
                try:
                    int(value, 0)
                except ValueError:
                    fail(f"{section}:{key}={value} is not an integer")
                continue
            try:
                float(value)
            except ValueError:
                fail(f"{section}:{key}={value} is not numeric and is not a known string key, "
                     "the runtime will discard it")


def validate_fusion_flea():
    folder = ROOT / 'mod/config/NewVegasDrivables/addons/chryslus.flea'
    pack = configparser.ConfigParser(interpolation=None)
    pack.read(folder / 'pack.ini')
    files = pack['Files']
    vehicle = configparser.ConfigParser(interpolation=None)
    vehicle.read([folder / files[key] for key in ('sVehicles', 'sAnimations', 'sParts')])
    car = vehicle['Vehicle restored']
    owner = pack['Pack']['sID']
    assert owner == 'chryslus.flea'
    assert car['sTemplate'] == 'drivables:road-car-v1'
    assert car['sDriverPack'] == owner + ':driver' and not car.get('sDriverIdleID')
    assert car['sParts'] == vehicle['Door canopy']['sParts'] == owner + ':body'
    assert car.getboolean('bAnimatedDoors') and not car.getboolean('bDoorDamage')
    assert car.getboolean('bOneBody') and car.getboolean('bNodeWheels')
    assert car.getboolean('bSupportRide') and car.getboolean('bRollingTyreSupport')
    assert not car.getboolean('bNativeTyreCollision')
    assert car.getfloat('fHkHeaveGain') == 1 and car.getfloat('fHkRoughness') == 0
    assert car.getfloat('fSuspensionHalfTrackF') == 51
    assert 0 < car.getfloat('fSuspensionHalfTrackR') < car.getfloat('wheelHalfWidthUnitR')
    assert car.getfloat('fProbeFrontPosX') == car.getfloat('fDynamicsFrontDistance') == 66
    assert -car.getfloat('fProbeRearPosX') == car.getfloat('fDynamicsRearDistance') == 83
    assert tuple(car.getfloat('fDriverSeat' + axis) for axis in ('Fwd', 'Side', 'Z')) == (0, 0, 40)
    assert car.getint('iNumCompanions') == 0 and car.getboolean('bReactorCoolant')
    driver = vehicle['DriverPack driver']
    clip = ROOT / 'mod/meshes' / driver['sFolder'].replace('\\', '/') / driver['sIdlePath']
    assert clip.is_file() and driver.getfloat('fIdleSeconds') == 600


def main():
    import argparse
    cli = argparse.ArgumentParser()
    flea = "chryslus.flea:restored"
    cli.add_argument("--only", nargs="+", choices=[*FORMS, flea])
    args = cli.parse_args()
    if not args.only or flea in args.only:
        validate_fusion_flea()
        if args.only:
            args.only = [section for section in args.only if section != flea]
            if not args.only:
                print(f"profile validation: PASS ({flea})")
                return
    parser = parse_ini()
    schema = re.search(r"kConfigSchemaVersion = (\d+)", SOURCE.read_text(encoding="utf-8"))
    if not schema:
        fail("kConfigSchemaVersion not found in the runtime source")
    if parser.getint("Config", "iConfigVersion") != int(schema.group(1)):
        fail(f"config schema must be version {schema.group(1)} to match the runtime")
    validate_profiles(parser, args.only)
    validate_profile_route_classes(parser, args.only)
    validate_aircraft_handling(ROOT, parser, args.only)
    validate_vehicle_sounds(parser)
    validate_destructibles(parser)
    validate_value_shapes(parser)
    validate_steady_rides(parser)
    validate_impacts()
    if parser.getint("Handling", "iHandlingPreset") != 1:
        fail("Balanced must remain the shipped default")
    #the shared mount and exit camera rules ship off, a profile opts in
    for key in ("bCamMountBehind", "bCamExitKeepsLook"):
        if parser.get("Camera", key, fallback=None) != "0":
            fail(f"Camera:{key} must ship as 0 so every ride keeps its current mount and exit camera unless its profile opts in")
    grip_scale = number(parser["Handling"], "fLateralGripScale")
    if not 0.5 <= grip_scale <= 1.5:
        fail("Handling:fLateralGripScale is outside the runtime authoring range")
    validate_config_keys(parser)
    validate_native_menu()
    print(f"profile validation: PASS ({len(args.only) if args.only else len(FORMS)} profiles, native settings and racing menu)")


if __name__ == "__main__":
    main()
