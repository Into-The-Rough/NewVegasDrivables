"""Execute the production Hopper gate lifecycle against a deterministic engine adapter."""
from pathlib import Path
import re
import subprocess
import tempfile


root = Path(__file__).resolve().parents[1]
headers = "\n".join((root / "drivables" / name).read_text() for name in (
    "HopperGateTransit.h", "HopperGateTransitAccess.h", "HopperGateWorld.h"))
source = (root / "drivables/HopperGateTransit.cpp").read_text()
production = re.sub(r"^#(?:include|pragma).*\n", "", headers + "\n" + source, flags=re.M)


def braced(text, marker):
    start = text.index(marker)
    begin = text.index("{", start)
    depth = 1
    end = begin + 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]


controller = (root / "drivables/ControllerSupport.h").read_text()
runtime = (root / "drivables/HopperRuntime.cpp").read_text()
production += "\nnamespace Drivables::ControllerSupport {\n" + braced(controller, "struct State") + ";\n}\n"
production += "namespace Drivables::HopperRuntime {\n" + braced(runtime, "bool SettledForGate") + "\n}\n"

prefix = r'''
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <initializer_list>

using UInt32 = uint32_t;
using UInt8 = uint8_t;
struct NiVector3 { float x = 0, y = 0, z = 0; };
#include "drivables/HopperRuntime.h"
struct NVSESerializationInterface
{
    bool (*OpenRecord)(UInt32, UInt32);
    bool (*WriteRecordData)(const void*, UInt32);
    UInt32 (*ReadRecordData)(void*, UInt32);
    bool (*ResolveRefID)(UInt32, UInt32*);
};
static unsigned allocations = 0, logCalls = 0, messageCalls = 0;
void* operator new(std::size_t size)
{
    ++allocations;
    if (void* value = std::malloc(size ? size : 1)) return value;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void* value) noexcept { std::free(value); }
void operator delete[](void* value) noexcept { std::free(value); }
void operator delete(void* value, std::size_t) noexcept { std::free(value); }
void operator delete[](void* value, std::size_t) noexcept { std::free(value); }
void Log(const char*, ...) { ++logCalls; }
void CornerMessage(const char*) { ++messageCalls; }
struct BaseProcess
{
    bool weaponOut = false, wantsWeaponOut = false;
    bool IsWeaponOut() { return weaponOut; }
    void SetWeaponOut(void*, bool out) { weaponOut = out; }
    bool GetWantsWeaponOut() { return wantsWeaponOut; }
};
struct PlayerCharacter
{
    BaseProcess* baseProcess = nullptr;
    void SetWantsWeaponOut(bool out) { if (baseProcess) baseProcess->wantsWeaponOut = out; }
    static PlayerCharacter* GetSingleton();
};
static BaseProcess playerProcess;
static PlayerCharacter player{&playerProcess};
PlayerCharacter* PlayerCharacter::GetSingleton() { return &player; }
static bool playerCulled = false;
namespace Drivables::RideTransitionAccess { void CullPlayer(PlayerCharacter*, bool culled) { playerCulled = culled; } }
static UInt8* HudRootTile() { return nullptr; }
static UInt8* HudTileChild(UInt8*, const char*) { return nullptr; }
static void TileFloat(UInt8*, const char*, float) {}
'''

tests = r'''
namespace Transit = Drivables::HopperGateTransit;
namespace World = Drivables::HopperGateWorld;
namespace Access = Drivables::HopperGateTransitAccess;
using Observation = World::Observation;

static int failures = 0, assertions = 0;
static const char* scenario = "setup";
static void Check(bool result, const char* description)
{
    ++assertions;
    if (!result) {
        ++failures;
        std::printf("FAIL [%s] %s\n", scenario, description);
    }
}

namespace Fake
{
    constexpr UInt32 vehicleID = 0x2C000CAD, doorID = 0x0016A150;
    constexpr UInt32 linkedDoorID = 0x0016A14F, sourceID = 0x100, destinationID = 0x200;
    constexpr UInt32 stripWorldID = 0x0013B308;
    enum Event { Find, Capture, Eligible, Suspend, CurrentRide, Valid, Observe,
        Activate, Clearance, MoveOut, MoveBack, ReadyOut, ReadyBack, PlaceOut, PlaceBack, Resume, Orient };
    struct Entry { Event event; UInt32 id; };
    static Entry events[16384];
    static unsigned count = 0;
    static unsigned engineCallbacks = 0;
    static void Emit(Event event, UInt32 id = vehicleID)
    {
        ++engineCallbacks;
        if (count < sizeof(events) / sizeof(*events)) events[count++] = {event, id};
    }
    static unsigned Count(Event event)
    {
        unsigned result = 0;
        for (unsigned i = 0; i < count; ++i) if (events[i].event == event) ++result;
        return result;
    }
    static int First(Event event)
    {
        for (unsigned i = 0; i < count; ++i) if (events[i].event == event) return int(i);
        return -1;
    }
    struct Persistent
    {
        UInt32 id = vehicleID, cargo = 0x7F123456, owner = 0x12345678;
        float condition = 0.43f;
        UInt32 savedCustomState = 0xABCD1234;
    };
    static Persistent reference;
    static bool sourceLocation = true, physics = true, findable = true, eligible = true;
    static bool valid = true, suspendOK = true, resumeOK = true, cameraReady = true;
    static bool clearance = true, hullReady = true, outboundOK = true, returnOK = true, placeOK = true;
    static bool orientOK = true;
    static bool sameWorld = false;
    static float hullHeading = 0.75f;
    static bool clearanceGranted = false, placementDone = false;
    static bool lastResortFit = false;
    static unsigned searches = 0, lastResortSearches = 0, clearAfterSearches = 0;
    static float grantedClearance = 0;
    static UInt32 ride = vehicleID;
    static Observation observation = Observation::Source;
    static Access::Rider captured = {0xA5, true, true, {1.0f, 2.0f, 3.0f}};
    static void (*onActivate)() = nullptr;
    static void (*onSuspend)() = nullptr;
    static void (*onMove)() = nullptr;
    static void (*onResume)() = nullptr;
    static void (*onPlace)() = nullptr;
    static void (*onReady)() = nullptr;
    static void (*onClearance)() = nullptr;
    static void (*onOrient)() = nullptr;
    static void Invoke(void (*&callback)())
    {
        auto action = callback;
        callback = nullptr;
        if (action) action();
    }
    static bool SameState()
    {
        return reference.id == vehicleID && reference.cargo == 0x7F123456
            && reference.owner == 0x12345678 && reference.condition == 0.43f
            && reference.savedCustomState == 0xABCD1234;
    }
    static World::Gate Gate()
    {
        return {vehicleID, doorID, linkedDoorID, sameWorld ? stripWorldID : sourceID,
            sameWorld ? stripWorldID : destinationID,
            {100, 200, 5}, {1000, 2000, 25}, 0.75f, 40, 220, 15};
    }
    static void Reset(const char* name)
    {
        Transit::Reset("test reset");
        scenario = name;
        count = engineCallbacks = 0;
        reference = {};
        sourceLocation = physics = findable = eligible = valid = true;
        suspendOK = resumeOK = cameraReady = clearance = hullReady = true;
        outboundOK = returnOK = placeOK = orientOK = true;
        sameWorld = false;
        hullHeading = 0.75f;
        clearanceGranted = placementDone = lastResortFit = false;
        searches = lastResortSearches = clearAfterSearches = 0;
        grantedClearance = 0;
        ride = vehicleID;
        observation = Observation::Source;
        onActivate = onSuspend = onMove = onResume = onPlace = onReady = onClearance = onOrient = nullptr;
    }
}

namespace Drivables::HopperGateWorld
{
    bool Find(UInt32 vehicle, UInt32 crosshair, Gate& gate)
    {
        Fake::Emit(Fake::Find, crosshair);
        if (!Fake::findable || vehicle != Fake::vehicleID) return false;
        gate = Fake::Gate();
        return true;
    }
    bool Eligible(const Gate& gate)
    {
        Fake::Emit(Fake::Eligible, gate.doorID);
        return Fake::eligible;
    }
    bool VehicleValid(UInt32 id)
    {
        Fake::Emit(Fake::Valid, id);
        return Fake::valid && id == Fake::vehicleID;
    }
    Observation Observe(const Gate& gate)
    {
        Fake::Emit(Fake::Observe);
        if (Fake::sameWorld) Check(gate.sourceWorldID == Fake::stripWorldID
            && gate.destinationWorldID == Fake::stripWorldID,
            "same-world transit retains both exterior world identities after serialization");
        return Fake::observation;
    }
    bool Activate(const Gate& gate)
    {
        if (!Fake::cameraReady) return false;
        Fake::Emit(Fake::Activate, gate.doorID);
        Check(!Fake::physics && !Fake::ride, "physics and riding released before actual activation");
        Check(gate.doorID == Fake::doorID, "activate the actual selected door");
        Fake::Invoke(Fake::onActivate);
        return true;
    }
    bool FindArrival(const Gate& gate, bool lastResort, Arrival& arrival)
    {
        Fake::Emit(Fake::Clearance);
        Check(Fake::observation == Observation::Destination, "clearance only in expected destination");
        Check(!Fake::lastResortSearches, "nothing searches after the last resort");
        ++Fake::searches;
        if (lastResort) ++Fake::lastResortSearches;
        bool clear = Fake::clearance
            || (Fake::clearAfterSearches && Fake::searches > Fake::clearAfterSearches);
        bool granted = clear || (lastResort && Fake::lastResortFit);
        arrival = {};
        if (granted) {
            arrival.position = {1030, 2060, 28};
            arrival.heading = 1.5f;
            arrival.fit = clear ? ArrivalFit::Clear : ArrivalFit::Support;
            arrival.clearance = clear ? gate.height : 0;
        }
        Fake::clearanceGranted = granted;
        Fake::grantedClearance = arrival.clearance;
        Fake::Invoke(Fake::onClearance);
        return granted;
    }
    bool Move(const Gate& gate, const NiVector3& point, float, bool returning)
    {
        Fake::Emit(returning ? Fake::MoveBack : Fake::MoveOut, gate.vehicleID);
        Check(gate.vehicleID == Fake::reference.id, "move existing persistent reference");
        Check(!Fake::physics, "native physics remains released during reference move");
        if (!returning) {
            Check(Fake::observation == Observation::Destination && Fake::clearanceGranted,
                "outbound move follows expected destination and clearance");
            Check(point.x == 1030 && point.y == 2060 && point.z == 28, "move to cleared arrival point");
        }
        bool success = returning ? Fake::returnOK : Fake::outboundOK;
        if (success) {
            Fake::sourceLocation = returning;
            Fake::hullHeading = returning ? 2.5f : 3.5f;
        }
        Fake::Invoke(Fake::onMove);
        return success;
    }
    bool Ready(const Gate& gate, const NiVector3&, bool returning)
    {
        Fake::Emit(returning ? Fake::ReadyBack : Fake::ReadyOut, gate.vehicleID);
        Fake::Invoke(Fake::onReady);
        return Fake::hullReady && Fake::sourceLocation == returning;
    }
    bool Place(const Gate& gate, const NiVector3&, float heading, bool returning, float clearance)
    {
        Fake::Emit(returning ? Fake::PlaceBack : Fake::PlaceOut, gate.vehicleID);
        Check(clearance == (returning ? gate.height : Fake::grantedClearance),
            "placement verifies the clearance its arrival was found with");
        Check(Fake::hullReady && Fake::sourceLocation == returning, "place only attached ready hull");
        Check(!Fake::physics, "place before restarting physics");
        Fake::placementDone = Fake::placeOK;
        if (Fake::placeOK) Fake::hullHeading = heading;
        Fake::Invoke(Fake::onPlace);
        return Fake::placeOK;
    }
    bool Orient(const Gate& gate, float heading)
    {
        Fake::Emit(Fake::Orient, gate.vehicleID);
        Check(gate.vehicleID == Fake::reference.id, "orient the same persistent reference");
        Check(!Fake::physics && Fake::sourceLocation, "restore heading after successful source return with physics released");
        Check(heading == 0.75f, "restore captured source heading rather than departure door heading");
        if (Fake::orientOK) Fake::hullHeading = heading;
        Fake::Invoke(Fake::onOrient);
        return Fake::orientOK;
    }
}

namespace Drivables::HopperGateTransitAccess
{
    UInt32 CurrentRide() { Fake::Emit(Fake::CurrentRide); return Fake::ride; }
    Rider Capture() { Fake::Emit(Fake::Capture); return Fake::captured; }
    bool Suspend(UInt32 vehicle)
    {
        Fake::Emit(Fake::Suspend, vehicle);
        if (Fake::suspendOK) { Fake::physics = false; Fake::ride = 0; }
        Fake::Invoke(Fake::onSuspend);
        return Fake::suspendOK;
    }
    bool Resume(UInt32 vehicle, const Rider& rider)
    {
        Fake::Emit(Fake::Resume, vehicle);
        Check(Fake::placementDone, "resume follows native ready and placement operations");
        Check(vehicle == Fake::vehicleID, "resume original Hopper reference");
        Check(rider.controlFlags == Fake::captured.controlFlags
            && rider.wasThirdPerson == Fake::captured.wasThirdPerson
            && rider.rotationValid == Fake::captured.rotationValid
            && rider.rotation.x == 1 && rider.rotation.y == 2 && rider.rotation.z == 3,
            "restore captured control, camera and actor rotation state");
        if (Fake::resumeOK) { Fake::ride = vehicle; Fake::physics = true; }
        Fake::Invoke(Fake::onResume);
        return Fake::resumeOK;
    }
}

namespace Disk
{
    static unsigned char data[256];
    static UInt32 size = 0, type = 0, version = 0, missingID = 0, remapFrom = 0, remapTo = 0;
    static unsigned resolves = 0;
    static bool Open(UInt32 value, UInt32 revision)
    {
        type = value;
        version = revision;
        size = 0;
        return true;
    }
    static bool Write(const void* value, UInt32 length)
    {
        Check(length <= sizeof(data), "bounded serialization record");
        if (length > sizeof(data)) return false;
        std::memcpy(data, value, length);
        size = length;
        return true;
    }
    static UInt32 Read(void* value, UInt32 length)
    {
        UInt32 result = size < length ? size : length;
        std::memcpy(value, data, result);
        return result;
    }
    static bool Resolve(UInt32 id, UInt32* out)
    {
        ++resolves;
        *out = id == remapFrom ? remapTo : id;
        return id != missingID;
    }
    static NVSESerializationInterface api = {Open, Write, Read, Resolve};
    static void Save()
    {
        Transit::Save(&api);
        Check(type == UInt32('HGTR') && version == 1 && size == 92,
            "save contains versioned transit record");
    }
    static void Load(bool success = true)
    {
        Transit::Load(&api, version, size);
        Transit::OnPostLoad(success);
    }
    static void SetWord(unsigned offset, UInt32 value) { std::memcpy(data + offset, &value, sizeof(value)); }
    static void SetFloat(unsigned offset, float value) { std::memcpy(data + offset, &value, sizeof(value)); }
    static UInt32 Word(unsigned offset)
    {
        UInt32 value = 0;
        std::memcpy(&value, data + offset, sizeof(value));
        return value;
    }
}

static void Step(unsigned count = 1, bool playable = true)
{
    for (unsigned i = 0; i < count; ++i) Transit::Update(0.1f, playable);
}
static void Begin()
{
    Check(Transit::TryActivate(Fake::vehicleID, Fake::doorID, true), "suitable gate consumes interaction");
    Check(Transit::Active() && Fake::Count(Fake::Suspend) == 0, "queue before suspending active ride");
    Transit::Finish();
    Check(!Fake::physics && !Fake::ride, "finish releases riding and physics");
}
static void Activate() { Begin(); Step(); }
static void Arrive()
{
    Fake::observation = Observation::Destination;
    Step(4);
}
static void Invariants()
{
    Check(Fake::SameState(), "reference, cargo, condition, owner and saved custom state preserved");
    Check(Transit::Active() || !playerCulled, "an idle gate never leaves the rider culled");
}
static void Reenter()
{
    unsigned before = Fake::engineCallbacks;
    Transit::Update(0.1f, true);
    Transit::Finish();
    Check(Transit::TryActivate(Fake::vehicleID, Fake::doorID, true), "recursive interaction consumed");
    Check(Fake::engineCallbacks == before, "callback guard spans update, finish and activation");
}
static void Cancel() { Transit::Reset("callback cancellation"); }
static unsigned replacementGeneration = 0;
static void ReloadSameID()
{
    Disk::Save();
    Disk::Load();
    replacementGeneration = Transit::Generation();
}
static void SaveOnly() { Disk::Save(); }

static void TestSettled()
{
    scenario = "settled Hopper gate eligibility";
    using Drivables::HopperRuntime::SettledForGate;
    Drivables::HopperRuntime::State state;
    Drivables::ControllerSupport::State jump;
    state.contact = true;
    state.bounce.groundedTime = HopperDynamics::kGroundSettleTime;
    Check(SettledForGate(state, jump, 0, 0, 0, false, false), "resting upright contacted Hopper may cross");
    state.contact = false;
    Check(!SettledForGate(state, jump, 0, 0, 0, false, false), "unsupported Hopper cannot cross");
    state.contact = true;
    Check(!SettledForGate(state, jump, 0, 0, 0, true, false), "airborne Hopper cannot cross");
    Check(!SettledForGate(state, jump, 0, 0, 0, false, true), "rolled Hopper cannot cross");
    state.bounce.flightActive = true;
    Check(!SettledForGate(state, jump, 0, 0, 0, false, false), "active flight cannot cross despite contact");
    state.bounce.flightActive = false;
    state.bounce.commanded = true;
    Check(!SettledForGate(state, jump, 0, 0, 0, false, false), "held hop input cannot cross");
    state.bounce.commanded = false;
    state.bounce.groundedTime = HopperDynamics::kGroundSettleTime * 0.5f;
    Check(!SettledForGate(state, jump, 0, 0, 0, false, false), "fresh contact must settle first");
    state.bounce.groundedTime = HopperDynamics::kGroundSettleTime;
    state.bounce.cooldown = 3;
    Check(SettledForGate(state, jump, 0, 0, 0, false, false), "hop cooldown alone does not prevent settled gate use");
    state.charge = 0.01f;
    Check(!SettledForGate(state, jump, 0, 0, 0, false, false), "charged launch cannot cross");
    state.charge = 0;
    jump.launchMS = 0.01f;
    Check(!SettledForGate(state, jump, 0, 0, 0, false, false), "queued launch cannot cross");
    jump.launchMS = 0;
    jump.jumpGrace = 0.01f;
    Check(!SettledForGate(state, jump, 0, 0, 0, false, false), "postlaunch grace cannot cross");
    jump.jumpGrace = 0;
    Check(SettledForGate(state, jump, 0.5f, 0, 0.75f, false, false), "half metre horizontal and three-quarter vertical bounds accepted");
    Check(SettledForGate(state, jump, -0.3f, -0.4f, -0.75f, false, false), "combined horizontal speed uses vector magnitude");
    Check(!SettledForGate(state, jump, 0.501f, 0, 0, false, false), "horizontal speed over bound blocks travel");
    Check(!SettledForGate(state, jump, 0.4f, 0.4f, 0, false, false), "combined diagonal speed over bound blocks travel");
    Check(!SettledForGate(state, jump, 0, 0, 0.751f, false, false), "upward bounce over bound blocks travel");
    Check(!SettledForGate(state, jump, 0, 0, -0.751f, false, false), "downward bounce over bound blocks travel");
    for (float value : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
                       -std::numeric_limits<float>::infinity()}) {
        Check(!SettledForGate(state, jump, value, 0, 0, false, false), "nonfinite forward speed blocks travel");
        Check(!SettledForGate(state, jump, 0, value, 0, false, false), "nonfinite lateral speed blocks travel");
        Check(!SettledForGate(state, jump, 0, 0, value, false, false), "nonfinite vertical speed blocks travel");
    }
}

int main()
{
    TestSettled();
    Fake::Reset("normal gate transfer");
    Activate();
    Check(Fake::First(Fake::Suspend) < Fake::First(Fake::Activate), "stop physics before actual door activation");
    Fake::observation = Observation::DoorRequest;
    Step(4);
    Check(!Fake::Count(Fake::MoveOut), "queued request does not move Hopper early");
    Fake::observation = Observation::DoorFade;
    Step(4);
    Fake::observation = Observation::Loading;
    Step(4, false);
    Check(!Fake::Count(Fake::MoveOut) && Transit::Active(), "loading retains original reference at departure");
    Arrive();
    Check(Fake::Count(Fake::MoveOut) == 1 && !Fake::Count(Fake::Resume), "move precedes ready/resume on later frame");
    Step();
    Check(!Transit::Active() && Fake::ride == Fake::vehicleID && !Fake::sourceLocation, "arrival resumes riding");
    Check(Fake::hullHeading == 1.5f, "destination placement applies selected arrival heading");
    Check(Fake::First(Fake::Clearance) < Fake::First(Fake::MoveOut)
        && Fake::First(Fake::MoveOut) < Fake::First(Fake::ReadyOut)
        && Fake::First(Fake::ReadyOut) < Fake::First(Fake::PlaceOut)
        && Fake::First(Fake::PlaceOut) < Fake::First(Fake::Resume), "clearance, move, ready, placement, resume order");
    Invariants();

    Fake::Reset("scope and settled interaction");
    Fake::findable = false;
    Check(!Transit::TryActivate(Fake::vehicleID, Fake::doorID, true), "unsuitable gate leaves normal exit available");
    Fake::findable = true;
    Check(Transit::TryActivate(Fake::vehicleID, Fake::doorID, false) && !Transit::Active(), "unsettled Hopper waits without dismount");
    Check(!Fake::Count(Fake::Suspend) && !Fake::Count(Fake::Activate), "unsettled interaction cannot activate");

    Fake::Reset("refused native door activation");
    Activate();
    Step(40);
    Check(!Transit::Active() && Fake::ride == Fake::vehicleID && Fake::sourceLocation, "refused door reseats departure Hopper");
    Check(Fake::Count(Fake::Activate) == 1 && !Fake::Count(Fake::MoveOut) && !Fake::Count(Fake::MoveBack), "refusal never forces travel");
    Check(Fake::hullHeading == 0.75f && !Fake::Count(Fake::Orient), "refusal preserves source heading without relocating");
    Invariants();

    Fake::Reset("camera switch delays activation");
    Fake::cameraReady = false;
    Begin();
    Step(20);
    Check(Transit::Active() && !Fake::Count(Fake::Activate), "wait for camera readiness before native activation");
    Fake::cameraReady = true;
    Step();
    Check(Fake::Count(Fake::Activate) == 1, "activate once camera is ready");
    Arrive(); Step(); Invariants();

    Fake::Reset("camera never ready");
    Fake::cameraReady = false;
    Begin(); Step(45);
    Check(!Transit::Active() && Fake::ride == Fake::vehicleID && !Fake::Count(Fake::Activate), "camera timeout restores departure ride");

    Fake::Reset("blocked arrival");
    Activate(); Fake::clearance = false; Arrive();
    Check(Transit::Active() && !Fake::Count(Fake::MoveOut), "a blocked arrival keeps searching");
    Step(50);
    Check(!Transit::Active() && Fake::sourceLocation && !Fake::ride, "blocked arrival leaves Hopper safely at departure");
    Check(!Fake::Count(Fake::MoveOut) && !Fake::Count(Fake::Resume), "blocked arrival never moves or remounts");
    Check(Fake::searches >= 8 && Fake::searches <= 10 && Fake::lastResortSearches == 1,
        "retries are paced and end in one last resort search");
    Invariants();

    Fake::Reset("arrival clears on retry");
    Activate(); Fake::clearance = false; Fake::clearAfterSearches = 3; Arrive(); Step(20);
    Check(!Transit::Active() && Fake::ride == Fake::vehicleID && !Fake::sourceLocation,
        "a later search places and resumes the ride");
    Check(Fake::searches == 4 && !Fake::lastResortSearches && Fake::Count(Fake::MoveOut) == 1,
        "the first clear retry is taken without a last resort");
    Invariants();

    Fake::Reset("last resort arrival");
    Activate(); Fake::clearance = false; Fake::lastResortFit = true; Arrive(); Step(30);
    Check(Transit::Active() && !Fake::Count(Fake::MoveOut), "partial fits wait out the retry window");
    Step(30);
    Check(!Transit::Active() && Fake::ride == Fake::vehicleID && !Fake::sourceLocation,
        "the best partial fit beats leaving the Hopper in the other world");
    Check(Fake::lastResortSearches == 1 && Fake::Count(Fake::PlaceOut) >= 1, "placed once on the partial fit");
    Invariants();

    for (auto observation : {Observation::ForeignRequest, Observation::Elsewhere, Observation::Dead}) {
        Fake::Reset("interrupted before moving");
        Activate(); Fake::observation = observation; Step();
        Check(!Transit::Active() && Fake::sourceLocation && !Fake::ride, "interruption/death cancels with original at departure");
        Check(!Fake::Count(Fake::MoveOut) && !Fake::Count(Fake::Resume), "interruption/death cannot force travel");
        Invariants();
    }
    for (auto observation : {Observation::ForeignRequest, Observation::Elsewhere, Observation::Dead, Observation::Source}) {
        Fake::Reset("interrupted after moving");
        Activate(); Arrive(); Fake::observation = observation; Step();
        Check(!Transit::Active() && Fake::sourceLocation && !Fake::ride, "interruption returns moved reference to source");
        Check(Fake::Count(Fake::MoveBack) == 1 && !Fake::Count(Fake::Resume), "interruption does not resume player");
        Check(Fake::Count(Fake::Orient) == 1 && Fake::First(Fake::MoveBack) < Fake::First(Fake::Orient)
            && Fake::hullHeading == 0.75f, "source return restores departure heading after native move");
        Invariants();
    }

    Fake::Reset("return move fails");
    Activate(); Arrive(); Fake::returnOK = false; Fake::observation = Observation::Elsewhere; Step();
    Check(!Transit::Active() && !Fake::sourceLocation && !Fake::ride, "failed return keeps existing reference at last successful placement");
    Check(Fake::Count(Fake::MoveOut) == 1 && Fake::Count(Fake::MoveBack) == 1, "failed return makes no replacement reference");
    Check(!Fake::Count(Fake::Orient) && Fake::hullHeading == 3.5f, "failed source move never changes surviving destination orientation");
    Invariants();

    for (int callback = 0; callback < 3; ++callback) {
        Fake::Reset("source orientation callback");
        Activate(); Arrive();
        Fake::observation = Observation::Elsewhere;
        if (callback == 0) Fake::onOrient = Reenter;
        if (callback == 1) Fake::onOrient = Cancel;
        if (callback == 2) Fake::onOrient = ReloadSameID;
        unsigned messages = messageCalls;
        Step();
        Check(Fake::Count(Fake::Orient) == 1 && Fake::hullHeading == 0.75f,
            "orientation callback runs only after same-reference source return");
        if (callback == 0) Check(!Transit::Active(), "orientation recursion completes one cancellation");
        if (callback == 1) Check(!Transit::Active() && messages == messageCalls,
            "orientation reset prevents stale completion message");
        if (callback == 2) Check(Transit::Active() && Transit::Generation() == replacementGeneration
            && messages == messageCalls, "orientation callback reload preserves newer same-ID transaction");
        Invariants();
    }

    Fake::Reset("return move reset precedes orientation");
    Activate(); Arrive(); Fake::onMove = Cancel; Fake::observation = Observation::Elsewhere; Step();
    Check(!Transit::Active() && Fake::sourceLocation && !Fake::Count(Fake::Orient),
        "reset within source move prevents stale rotation write");
    Invariants();

    Fake::Reset("source orientation refuses");
    Activate(); Arrive(); Fake::orientOK = false; Fake::observation = Observation::Elsewhere; Step();
    Check(!Transit::Active() && Fake::sourceLocation && !Fake::ride && Fake::Count(Fake::Orient) == 1,
        "orientation failure parks existing returned reference without retry or duplication");
    Invariants();

    Fake::Reset("outbound move refuses");
    Activate(); Fake::outboundOK = false; Arrive();
    Check(!Transit::Active() && Fake::sourceLocation && !Fake::ride, "failed outbound move retains departure reference");
    Invariants();

    Fake::Reset("destination hull never ready");
    Activate(); Arrive(); Fake::hullReady = false; Step(70);
    Check(!Transit::Active() && Fake::sourceLocation && !Fake::ride, "hull timeout returns original reference to departure");
    Check(!Fake::Count(Fake::PlaceOut) && !Fake::Count(Fake::Resume), "unready hull never placed or ridden");
    Invariants();

    Fake::Reset("queued request never finishes");
    Activate(); Fake::observation = Observation::DoorRequest; Step(620);
    Check(!Transit::Active() && Fake::sourceLocation, "persistent door request eventually cancels");

    for (auto observation : {Observation::Loading, Observation::Missing}) {
        Fake::Reset("world never becomes ready");
        Activate(); Fake::observation = observation; Step(620);
        Check(!Transit::Active() && Fake::sourceLocation, "persistent no-ready observation eventually cancels");
        Invariants();
    }

    Fake::Reset("paused time does not expire");
    Activate(); Step(700, false);
    Check(Transit::Active() && Fake::Count(Fake::Activate) == 1, "menu pause does not expire usable transfer");
    Arrive(); Step();

    Fake::Reset("another ride intervenes");
    Activate(); Fake::ride = 0xFF010101; Step();
    Check(!Transit::Active() && Fake::ride == 0xFF010101 && !Fake::Count(Fake::Resume), "new ride owns rider state");
    Invariants();

    Fake::Reset("gate changes before suspension");
    Transit::TryActivate(Fake::vehicleID, Fake::doorID, true);
    Fake::eligible = false; Transit::Finish();
    Check(!Transit::Active() && Fake::ride == Fake::vehicleID && !Fake::Count(Fake::Suspend), "invalidated pending gate preserves original ride");

    Fake::Reset("gate changes before activation");
    Begin(); Fake::eligible = false; Step(3);
    Check(!Transit::Active() && Fake::ride == Fake::vehicleID && !Fake::Count(Fake::Activate), "invalidated gate restores suspended ride");

    for (int callback = 0; callback < 5; ++callback) {
        Fake::Reset("recursive update and finish");
        if (callback == 0) Fake::onSuspend = Reenter;
        if (callback == 1) Fake::onActivate = Reenter;
        if (callback == 2) Fake::onMove = Reenter;
        if (callback == 3) Fake::onResume = Reenter;
        if (callback == 4) Fake::onPlace = Reenter;
        Activate(); Arrive(); Step();
        Check(!Transit::Active() && Fake::Count(Fake::Activate) == 1
            && Fake::Count(Fake::MoveOut) == 1 && Fake::Count(Fake::Resume) == 1,
            "callback recursion cannot double activate, move or resume");
        Invariants();
    }
    for (int callback = 0; callback < 5; ++callback) {
        Fake::Reset("callback reset invalidates continuation");
        if (callback == 0) Fake::onSuspend = Cancel;
        if (callback == 1) Fake::onActivate = Cancel;
        if (callback == 2) Fake::onMove = Cancel;
        if (callback == 3) Fake::onResume = Cancel;
        if (callback == 4) Fake::onPlace = Cancel;
        Begin();
        Step();
        if (callback >= 2) Arrive();
        if (callback >= 3) Step();
        unsigned before = Fake::engineCallbacks;
        Step(); Transit::Finish();
        Check(!Transit::Active() && before == Fake::engineCallbacks, "reset callback leaves no stale pending continuation");
        Invariants();
    }

    for (int callback = 0; callback < 3; ++callback) {
        Fake::Reset("same reference reload changes generation");
        if (callback == 0) Fake::onActivate = ReloadSameID;
        if (callback == 1) Fake::onMove = ReloadSameID;
        if (callback == 2) Fake::onResume = ReloadSameID;
        Activate();
        if (callback >= 1) Arrive();
        if (callback >= 2) Step();
        Check(Transit::Active() && Transit::Generation() == replacementGeneration,
            "older callback cannot clear newer transit with the same reference ID");
        Invariants();
    }

    Fake::Reset("save from activation callback");
    Fake::onActivate = SaveOnly;
    Activate();
    Transit::Reset("preload"); Disk::Load(); Step(2);
    Check(!Transit::Active() && Fake::ride == Fake::vehicleID && Fake::Count(Fake::Activate) == 1,
        "saved activation recovers source without replaying door script");
    Invariants();

    Fake::Reset("save during deferred activation");
    Begin(); Disk::Save(); Transit::Reset("preload"); Disk::Load(); Step(2);
    Check(!Transit::Active() && Fake::ride == Fake::vehicleID && !Fake::Count(Fake::Activate),
        "source load restores ride without activating door");

    for (bool moved : {false, true}) {
        Fake::Reset("save/load destination");
        Activate();
        Fake::observation = Observation::Destination;
        if (moved) Step(4);
        Disk::Save(); Transit::Reset("preload"); Disk::Load(); Step(7);
        Check(!Transit::Active() && Fake::ride == Fake::vehicleID && !Fake::sourceLocation,
            "destination load restores same reference and riding state");
        Check(Fake::Count(Fake::Activate) == 1, "destination load never repeats door activation");
        Invariants();
    }

    Fake::Reset("load waits for postload completion");
    Activate(); Disk::Save(); Transit::Load(&Disk::api, Disk::version, Disk::size);
    unsigned before = Fake::engineCallbacks; Step(20);
    Check(Transit::Active() && before == Fake::engineCallbacks, "serialization load cannot touch unavailable world");
    Transit::OnPostLoad(false);
    Check(!Transit::Active(), "failed game load discards transit recovery");

    for (int malformed = 0; malformed < 11; ++malformed) {
        Fake::Reset("malformed saved record");
        Activate(); Disk::Save();
        UInt32 version = Disk::version, length = Disk::size;
        Disk::missingID = 0;
        if (malformed == 0) ++version;
        if (malformed == 1) --length;
        if (malformed == 2) --Disk::size;
        if (malformed == 3) Disk::missingID = Fake::vehicleID;
        if (malformed == 4) Disk::SetWord(4, 0);
        if (malformed == 5) Disk::SetFloat(20, std::numeric_limits<float>::quiet_NaN());
        if (malformed == 6) Disk::SetFloat(48, 1.0f);
        if (malformed == 7) Disk::SetFloat(52, 2048.0f);
        if (malformed == 8) Disk::SetWord(88, 0x80000000);
        if (malformed == 9) Disk::SetWord(16, 0);
        if (malformed == 10) Disk::SetWord(8, Fake::doorID);
        unsigned calls = Fake::engineCallbacks;
        Transit::Load(&Disk::api, version, length); Transit::OnPostLoad(true); Step();
        Check(!Transit::Active() && calls == Fake::engineCallbacks, "malformed or unresolved record cannot mutate world");
        Invariants();
    }
    Disk::missingID = 0;

    Fake::Reset("save IDs resolve through serialization");
    Activate(); Disk::Save(); Disk::resolves = 0;
    Disk::remapFrom = Fake::sourceID; Disk::remapTo = Fake::destinationID;
    Transit::Load(&Disk::api, Disk::version, Disk::size);
    Check(Disk::resolves == 5 && Transit::Active(), "all five identities resolve and matching exterior worlds remain valid");
    Disk::Save();
    Check(Disk::Word(12) == Fake::destinationID && Disk::Word(16) == Fake::destinationID,
        "resolved same-world identities persist without restoring stale pre-remap IDs");
    Disk::remapFrom = Disk::remapTo = 0;

    for (bool sameWorld : {false, true}) {
        Fake::Reset("destination observation before native activation"); Fake::sameWorld = sameWorld;
        Begin(); Fake::observation = Observation::Destination; Step();
        Check(!Transit::Active() && Fake::sourceLocation && !Fake::ride,
            "preactivation movement cancels with original Hopper at departure");
        Check(!Fake::Count(Fake::Activate) && !Fake::Count(Fake::MoveOut)
            && !Fake::Count(Fake::MoveBack) && !Fake::Count(Fake::Resume),
            "dismount near a short linked gate cannot impersonate native door travel");
        Invariants();
    }

    Fake::Reset("same-world refused activation"); Fake::sameWorld = true;
    Activate(); Step(40);
    Check(!Transit::Active() && Fake::ride == Fake::vehicleID && Fake::sourceLocation,
        "same-world refusal restores departure ride without treating matching world as arrival");
    Check(Fake::Count(Fake::Activate) == 1 && !Fake::Count(Fake::MoveOut)
        && !Fake::Count(Fake::MoveBack), "same-world refusal never moves original reference");
    Invariants();

    Fake::Reset("same-world save/load at source after activation"); Fake::sameWorld = true;
    Activate(); Disk::Save();
    Check(Disk::Word(12) == Fake::stripWorldID && Disk::Word(16) == Fake::stripWorldID,
        "Strip transit record stores the shared exterior world on both sides");
    Transit::Reset("preload"); Disk::Load();
    Check(Transit::Active(), "same-world source recovery record accepted");
    Step(2);
    Check(!Transit::Active() && Fake::ride == Fake::vehicleID && Fake::sourceLocation
        && !Fake::Count(Fake::MoveOut), "same-world source load restores departure reference");
    Check(Fake::Count(Fake::Activate) == 1, "same-world source load does not repeat door scripts");
    Invariants();

    for (bool moved : {false, true}) {
        Fake::Reset("same-world save/load at destination"); Fake::sameWorld = true;
        Activate(); Fake::observation = Observation::Destination;
        if (moved) Step(4);
        Disk::Save(); Transit::Reset("preload"); Disk::Load();
        Check(Transit::Active(), "same-world destination recovery record accepted");
        Step(7);
        Check(!Transit::Active() && Fake::ride == Fake::vehicleID && !Fake::sourceLocation,
            "same-world destination load restores riding on original Hopper");
        Check(Fake::Count(Fake::Activate) == 1 && !Fake::Count(Fake::MoveBack),
            "same-world destination recovery neither reactivates gate nor returns to source");
        Invariants();
    }

    Fake::Reset("same-world pending save before suspension"); Fake::sameWorld = true;
    Transit::TryActivate(Fake::vehicleID, Fake::doorID, true); Disk::Save();
    Check(Fake::ride == Fake::vehicleID && !Fake::Count(Fake::Suspend),
        "pending same-world save retains existing ride until deferred suspension");
    Transit::Reset("preload"); Fake::ride = 0; Fake::physics = false; Disk::Load(); Step(2);
    Check(!Transit::Active() && Fake::ride == Fake::vehicleID && Fake::sourceLocation
        && !Fake::Count(Fake::Activate) && !Fake::Count(Fake::MoveOut),
        "pending same-world load restores departure ride without issuing travel");
    Invariants();

    for (bool destination : {false, true}) {
        Fake::Reset("same-world activation callback save"); Fake::sameWorld = true;
        Fake::onActivate = SaveOnly; Activate();
        Transit::Reset("preload");
        Fake::observation = destination ? Observation::Destination : Observation::Source;
        Disk::Load(); Step(7);
        Check(!Transit::Active() && Fake::ride == Fake::vehicleID
            && Fake::sourceLocation == !destination,
            "same-world callback save recovers according to actual arrival side");
        Check(Fake::Count(Fake::Activate) == 1 && Fake::Count(Fake::MoveOut) == (destination ? 1u : 0u),
            "same-world callback save never repeats activation or moves on refused source side");
        Invariants();
    }

    Fake::Reset("save pending gate while still riding");
    Transit::TryActivate(Fake::vehicleID, Fake::doorID, true);
    Disk::Save();
    Check(Transit::Active() && Fake::ride == Fake::vehicleID, "pending gate record survives active original ride");

    Fake::Reset("save after another ride intervenes");
    Activate(); Fake::ride = 0xFF010101;
    Disk::size = Disk::type = Disk::version = 0;
    Transit::Save(&Disk::api);
    Check(Disk::size == 0 && Disk::type == 0, "stale gate transaction cannot supersede another saved ride");
    Invariants();

    Fake::Reset("idle frame cost");
    unsigned allocs = allocations, logs = logCalls, messages = messageCalls;
    for (int i = 0; i < 100000; ++i) { Transit::Update(0.1f, true); Transit::Finish(); }
    Check(Fake::engineCallbacks == 0 && allocations == allocs && logCalls == logs && messageCalls == messages,
        "idle update and finish perform no allocations, engine calls or logging");

    std::printf("Hopper gate lifecycle: %d assertions, %d failures\n", assertions, failures);
    return failures ? 1 : 0;
}
'''

with tempfile.TemporaryDirectory(prefix="hopper-gate-transit-") as directory:
    build = Path(directory)
    unit = build / "HopperGateTransitHarness.cpp"
    unit.write_text(prefix + production + tests)
    results = []
    for name, flags in (
        ("optimized", ["-O2"]),
        ("sanitized", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"]),
    ):
        executable = build / name
        subprocess.run(["g++", "-std=c++17", "-I" + str(root), "-Wno-multichar", *flags,
                        str(unit), "-o", str(executable)], check=True)
        print(f"Running {name} production Hopper lifecycle", flush=True)
        results.append(subprocess.run([str(executable)]).returncode)
    raise SystemExit(1 if any(results) else 0)
