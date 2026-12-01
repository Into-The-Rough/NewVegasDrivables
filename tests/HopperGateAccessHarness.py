"""Exercise production Hopper ride access and its core save/postload boundaries."""
from pathlib import Path
import re
import subprocess
import tempfile


root = Path(__file__).resolve().parents[1]
core = (root / "Drivables.cpp").read_text()


def braced(text, marker):
    start = text.index(marker)
    begin = text.index("{", start)
    depth, end = 1, begin + 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]


access = braced(core, "namespace HopperGateTransitAccess")
save_start = core.index("\t\tHopperGateTransit::Save(ser);")
save_end = core.index("\n\t\tif (s_driving && !s_aiDriving && s_cfg.livingMount", save_start)
save = core[save_start:save_end]
postload = braced(core, "void OnPostLoad(bool succeeded)")
load_start = postload.index("\t\tPlayerCharacter* pc = PlayerCharacter::GetSingleton();")
load_end = postload.index("\n\t\tTESForm* form = LookupForm(resume.vehicleID);", load_start)
load = postload[load_start:load_end]
ride_source = (root / "drivables/PlayerRidePersistence.cpp").read_text()
ride_save = braced(ride_source, "void SaveDriving(")
version = re.search(r"constexpr UInt32 kDrivingStateRecordVersion = \d+;", ride_source).group()
masks = "\n".join(re.findall(r"constexpr UInt8 k(?:Legacy)?DrivingControlMask = 0x[0-9A-Fa-f]+;", core))
masks += "\n" + re.search(r"constexpr UInt8 kExposedRideControlMask = [^;]+;", core).group()
masks += "\n" + braced(core, "static UInt8 ExternalControlFlags()")

fixture = r'''
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
using UInt32 = uint32_t;
using UInt8 = uint8_t;
struct NiVector3 { float x = 0, y = 0, z = 0; };
#include "drivables/HopperGateTransitAccess.h"
#include "drivables/PlayerRidePersistence.h"

static int assertions = 0, failures = 0;
static const char* scenario = "setup";
static void Check(bool ok, const char* name)
{
    ++assertions;
    if (!ok) { ++failures; std::printf("FAIL [%s] %s\n", scenario, name); }
}
void Log(const char*, ...) {}
struct PlayerCharacter
{
    enum { kControlFlag_Sneak = 1 << 6 };
    UInt8 pcControlFlags = 0x12;
    bool dead = false, ghost = false, culled = false;
    bool GetDead() const { return dead; }
    static PlayerCharacter* GetSingleton();
};
static PlayerCharacter player;
static bool playerAvailable = true;
PlayerCharacter* PlayerCharacter::GetSingleton() { return playerAvailable ? &player : nullptr; }
struct TESObjectREFR { UInt32 refID = 0x2C000CAD; };
struct Config { bool hopper = true, livingMount = false, exposed = true; };
struct Session { bool driving = true; UInt32 vehRefID = 0x2C000CAD; };
static Session s_playerSession;
static bool& s_driving = s_playerSession.driving;
static UInt32& s_vehRefID = s_playerSession.vehRefID;
static bool s_driveActive = true, s_aiDriving = false, s_mountPhase = false;
static bool s_was3rd = true, s_savedPlayerRotationValid = true, s_prevExitKey = false;
static UInt8 s_savedControlFlags = 0x21;
static NiVector3 s_savedPlayerRotation = {1, 2, 3};
static Config s_cfg;
static TESObjectREFR hull;
static bool hullAvailable = true, profileAvailable = true, bodyReady = true, crosshair = false;
static unsigned starts = 0, stops = 0, gateSaveCalls = 0, controlWrites = 0;
static unsigned ghostWrites = 0, cullWrites = 0, crosshairWrites = 0, companionEnds = 0, normalResumes = 0;
static bool startOK = true, stopOK = true;
static void (*onStart)() = nullptr;
static void (*onStop)() = nullptr;
struct BankScope { explicit BankScope(Session*) {} };
TESObjectREFR* ResolveVehicleRef(UInt32 id) { return hullAvailable && hull.refID == id ? &hull : nullptr; }
Config* ProfileForVehicle(TESObjectREFR*) { return profileAvailable ? &s_cfg : nullptr; }
bool HasExposedRider(const Config& config) { return config.exposed; }
bool CapturesRideInput(const Config& config) { return HasExposedRider(config); }
static bool s_playerCabSeat = false;
bool CapturesPlayerInput(const Config& config) { return CapturesRideInput(config) || s_playerCabSeat; }
void StopDriving(bool manual)
{
    ++stops;
    Check(!manual, "gate suspension uses immediate existing stop without ordinary exit");
    if (stopOK) { s_driving = false; s_driveActive = false; }
    auto callback = onStop; onStop = nullptr;
    if (callback) callback();
}
void StartDriving(TESObjectREFR* reference, bool resume)
{
    ++starts;
    Check(resume && reference == &hull, "resume reuses original reference and skips boarding animation");
    if (startOK) { s_driving = true; s_driveActive = true; s_vehRefID = reference->refID; }
    auto callback = onStart; onStart = nullptr;
    if (callback) callback();
}
void SetPlayerControlFlags(PlayerCharacter* pc, UInt8 flags) { ++controlWrites; pc->pcControlFlags = flags; }
void SetPlayerGhost(PlayerCharacter* pc, bool value) { ++ghostWrites; pc->ghost = value; }
void SetPlayerCulled(PlayerCharacter* pc, bool value) { ++cullWrites; pc->culled = value; }
void SetCrosshairVisible(bool value) { ++crosshairWrites; crosshair = value; }
void EndCompanionRide(bool) { ++companionEnds; }

namespace Disk
{
    static unsigned openCount = 0;
    static UInt32 type = 0, version = 0, size = 0;
    static unsigned char bytes[128];
    static bool Open(UInt32 tag, UInt32 revision)
    {
        ++openCount; type = tag; version = revision; size = 0; return true;
    }
    static bool Write(const void* data, UInt32 length)
    {
        Check(size + length <= sizeof(bytes), "bounded ride record");
        if (size + length > sizeof(bytes)) return false;
        std::memcpy(bytes + size, data, length); size += length; return true;
    }
    static void Write32(UInt32 value) { Write(&value, sizeof(value)); }
    static void Write8(UInt8 value) { Write(&value, sizeof(value)); }
    static void Clear() { openCount = type = version = size = 0; }
}
struct NVSESerializationInterface
{
    bool (*OpenRecord)(UInt32, UInt32) = Disk::Open;
    bool (*WriteRecordData)(const void*, UInt32) = Disk::Write;
    void (*WriteRecord32)(UInt32) = Disk::Write32;
    void (*WriteRecord8)(UInt8) = Disk::Write8;
};
static NVSESerializationInterface api;
namespace Drivables::HopperGateTransit
{
    static bool active = true;
    static unsigned generation = 1;
    bool Active() { return active; }
    unsigned Generation() { return generation; }
    void Save(NVSESerializationInterface*) { ++gateSaveCalls; }
}
namespace Drivables::OneBody { bool ReadyForDrive(UInt32 id) { return bodyReady && id == hull.refID; } }
'''

production = "\nnamespace Drivables::PlayerRidePersistence {\n" + version + "\n" + ride_save + "\n}\n"
production += "namespace Drivables {\n" + masks + "\n" + access
production += "\nvoid SaveGateBoundary(NVSESerializationInterface* ser) {\n" + save + "\n}\n"
production += "void LoadGateBoundary(const PlayerRidePersistence::Resume& resume) {\n" + load
production += "\n++normalResumes;\n}\n}\n"

tests = r'''
namespace Access = Drivables::HopperGateTransitAccess;
namespace Transit = Drivables::HopperGateTransit;
using Resume = Drivables::PlayerRidePersistence::Resume;
static void Reset(const char* label)
{
    scenario = label;
    player = {};
    playerAvailable = true;
    s_playerSession = {};
    s_driveActive = s_was3rd = s_savedPlayerRotationValid = true;
    s_aiDriving = s_mountPhase = s_prevExitKey = false;
    s_savedControlFlags = 0x21;
    s_savedPlayerRotation = {1, 2, 3};
    s_cfg = {};
    hullAvailable = profileAvailable = bodyReady = true;
    crosshair = false;
    starts = stops = gateSaveCalls = controlWrites = ghostWrites = cullWrites = crosshairWrites = 0;
    companionEnds = normalResumes = 0;
    startOK = stopOK = true;
    onStart = onStop = nullptr;
    Transit::active = true;
    ++Transit::generation;
    Disk::Clear();
}
static void CheckRideSave()
{
    Check(Disk::openCount == 1 && Disk::type == UInt32('DRVS') && Disk::version == 4 && Disk::size == 18,
        "active driving state retains ordinary cleanup ownership record alongside transit");
    UInt32 savedID = 0;
    std::memcpy(&savedID, Disk::bytes, sizeof(savedID));
    Check(savedID == s_vehRefID && Disk::bytes[4] == player.pcControlFlags,
        "exposed Hopper record preserves actual reference and external control locks");
}
static void SaveDuringResume() { Drivables::SaveGateBoundary(&api); CheckRideSave(); }
static void ResetDuringResume() { ++Transit::generation; Transit::active = false; }
static void ReplaceRideDuringResume() { s_vehRefID = 0xFF000123; }

int main()
{
    Reset("capture exposed rider state");
    auto rider = Access::Capture();
    Check(rider.controlFlags == player.pcControlFlags && rider.wasThirdPerson && rider.rotationValid
        && rider.rotation.x == 1 && rider.rotation.y == 2 && rider.rotation.z == 3,
        "capture current external locks and original player camera/rotation");
    Check(Access::CurrentRide() == hull.refID, "current ride reads player session");
    playerAvailable = false;
    Check(Access::Capture().controlFlags == s_savedControlFlags, "capture fallback without player is safe");
    playerAvailable = true;
    Reset("capture with the ride's own sneak hold");
    player.pcControlFlags = 0x52;
    Check(Access::Capture().controlFlags == 0x12, "the ride's sneak hold is not captured as an external lock");
    s_savedControlFlags = 0x61;
    Check(Access::Capture().controlFlags == 0x52, "a sneak lock held before the ride is kept");

    for (int reject = 0; reject < 6; ++reject) {
        Reset("suspend eligibility");
        if (reject == 0) s_driving = false;
        if (reject == 1) s_driveActive = false;
        if (reject == 2) s_cfg.hopper = false;
        if (reject == 3) s_cfg.livingMount = true;
        if (reject == 4) s_vehRefID = 0xFF000123;
        if (reject == 5) s_mountPhase = true;
        Check(!Access::Suspend(hull.refID) && !stops, "ineligible suspension cannot stop another ride or mount animation");
    }
    Reset("suspend existing Hopper");
    Check(Access::Suspend(hull.refID) && stops == 1 && !Access::CurrentRide(), "settled Hopper releases active physics through existing stop");
    Reset("stop refuses");
    stopOK = false;
    Check(!Access::Suspend(hull.refID) && s_driving, "failed stop cannot authorize gate activation");

    for (int reject = 0; reject < 8; ++reject) {
        Reset("resume eligibility"); s_driving = false;
        if (reject == 0) s_driving = true;
        if (reject == 1) playerAvailable = false;
        if (reject == 2) player.dead = true;
        if (reject == 3) hullAvailable = false;
        if (reject == 4) profileAvailable = false;
        if (reject == 5) s_cfg.hopper = false;
        if (reject == 6) s_cfg.livingMount = true;
        if (reject == 7) bodyReady = false;
        Check(!Access::Resume(hull.refID, rider) && !starts, "invalid resume cannot seize or create ride");
    }
    Reset("resume state restoration"); s_driving = false;
    Check(Access::Resume(hull.refID, rider) && starts == 1 && s_driving && s_prevExitKey,
        "resume original ride and latch exit until release");
    Check(s_savedControlFlags == rider.controlFlags && !controlWrites && player.pcControlFlags == rider.controlFlags,
        "exposed resume preserves externally owned control flags without writes");
    Check(s_savedPlayerRotationValid && s_savedPlayerRotation.x == rider.rotation.x && s_was3rd == rider.wasThirdPerson,
        "restore captured saved rotation and camera");

    for (int action = 0; action < 3; ++action) {
        Reset("resume callback invalidation"); s_driving = false;
        if (action == 0) onStart = ResetDuringResume;
        if (action == 1) onStart = ReplaceRideDuringResume;
        if (action == 2) startOK = false;
        Check(!Access::Resume(hull.refID, rider) && !s_prevExitKey && s_savedControlFlags == 0x21,
            "stale or failed resume cannot overwrite newer riding state");
    }

    Reset("save pending active ride");
    Drivables::SaveGateBoundary(&api); CheckRideSave();
    Check(gateSaveCalls == 1, "gate serializer runs alongside ordinary ride serializer");
    Reset("save inside resume callback"); s_driving = false; onStart = SaveDuringResume;
    Check(Access::Resume(hull.refID, rider), "save callback does not invalidate valid ride resume");
    for (bool ai : {false, true}) {
        Reset("suspended or AI save");
        if (ai) s_aiDriving = true; else s_driving = false;
        Drivables::SaveGateBoundary(&api);
        Check(!Disk::openCount, "no ordinary player ride record when player no longer rides");
    }

    for (bool active : {false, true}) {
        Reset("postload presentation cleanup");
        Transit::active = active;
        player.ghost = player.culled = true;
        player.pcControlFlags = 0x12;
        Resume saved;
        saved.vehicleID = hull.refID;
        saved.controlFlags = player.pcControlFlags;
        Drivables::LoadGateBoundary(saved);
        Check(!player.ghost && !player.culled && crosshair && ghostWrites == 1 && cullWrites == 1,
            "saved pending/resuming ride clears baked ghost and cull even when HGTR is rejected");
        Check(player.pcControlFlags == 0x12, "cleanup preserves exposed external control locks");
        Check(normalResumes == (active ? 0u : 1u), "valid gate transit alone owns resume; rejected transit falls back to ordinary save");
    }
    Reset("postload suspended gate");
    Drivables::LoadGateBoundary({});
    Check(!ghostWrites && !cullWrites && !controlWrites && !normalResumes,
        "suspended transit without saved ride cannot take unrelated presentation ownership");
    Reset("postload missing player"); playerAvailable = false;
    Resume saved; saved.vehicleID = hull.refID;
    Drivables::LoadGateBoundary(saved);
    Check(!ghostWrites && !cullWrites && !normalResumes, "missing player prevents postload dereference");

    std::printf("Hopper gate core access: %d assertions, %d failures\n", assertions, failures);
    return failures ? 1 : 0;
}
'''

with tempfile.TemporaryDirectory(prefix="hopper-gate-access-") as directory:
    build = Path(directory)
    unit = build / "HopperGateAccessHarness.cpp"
    unit.write_text(fixture + production + tests)
    results = []
    for name, flags in (
        ("optimized", ["-O2"]),
        ("sanitized", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"]),
    ):
        executable = build / name
        subprocess.run(["g++", "-std=c++17", "-I" + str(root), "-Wno-multichar", *flags,
                        str(unit), "-o", str(executable)], check=True)
        print(f"Running {name} production Hopper core access", flush=True)
        results.append(subprocess.run([str(executable)]).returncode)
    raise SystemExit(1 if any(results) else 0)
