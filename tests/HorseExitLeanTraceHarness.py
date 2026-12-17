"""Exercise dismount posture sampling against a rider whose rendered heading can differ from the actor's."""
import csv
import math
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include "drivables/RideControlsPolicy.h"

using UInt32 = unsigned;
struct NiVector3 { float x = 0, y = 0, z = 0; };
struct NiFixedString {
    const char* name;
    static NiFixedString Intern(const char* name) { return {name}; }
};
struct NiAVObject {
    struct Transform { NiVector3 translate; } m_transformWorld;
};
struct NiNode : NiAVObject {
    std::map<std::string, NiAVObject> bones;
    unsigned reads = 0;
    NiAVObject* GetObjectByName(NiFixedString* name) {
        ++reads;
        auto bone = bones.find(name->name);
        return bone == bones.end() ? nullptr : &bone->second;
    }
};

struct RiderRig {
    NiNode root;
    void Pose(float yaw, float dx, float dz) {
        const NiVector3 pelvis{350.f, -620.f, 8250.f};
        auto place = [&](const char* name, float side, float forward, float height) {
            root.bones[name].m_transformWorld.translate = {
                pelvis.x + std::cos(yaw)*side + std::sin(yaw)*forward,
                pelvis.y - std::sin(yaw)*side + std::cos(yaw)*forward, pelvis.z + height};
        };
        place("Bip01 Pelvis", 0, 0, 0);
        place("Bip01 L Thigh", -6, 0, -3);
        place("Bip01 R Thigh", 6, 0, -3);
        place("Bip01 Spine2", 0, dx*.75f, dz*.75f);
        place("Bip01 Neck", 0, dx, dz);
        place("Bip01 Head", 0, dx*1.2f, dz*1.2f);
        place("Bip01 L Foot", -6, 0, -50);
        place("Bip01 R Foot", 6, 0, -50);
        place("Bip01 L Toe0", -6, 5, -52);
        place("Bip01 R Toe0", 6, 5, -52);
    }
};
'''
fixture += r'''
using DWORD = std::uint32_t;
static DWORD now = 7000;
DWORD GetTickCount() { return now; }
struct PlayerCharacter {
    NiNode* root;
    bool third = true;
    NiVector3 rotation{0, 0, 2.f};
    bool IsThirdPerson() const { return third; }
    NiNode* GetRefNiNode() const { return root; }
};
namespace Drivables {
    unsigned ride = 0; unsigned GetPlayerVehicle() { return ride; }
    namespace VehicleProfiles {std::uint64_t epoch = 3; std::uint64_t LifetimeGeneration() { return epoch; }}
}
namespace Drivables::RideControls {
    constexpr std::uint8_t horseKey = 0x2A, onFootKey = 0x38;
    bool boost = false;
    unsigned downKey = 0;
    PadState pad{};
    bool Held(Action action) { return ride && action == Action::Boost && boost; }
    std::uint8_t KeyFor(Action) { return ride ? horseKey : onFootKey; }
    std::uint8_t PadCode(Action) { return ride ? kPadRB : kPadA; }
    bool KeyHeldRaw(unsigned key) { return downKey == key; }
    const PadState& Pad(bool = false) { return pad; }
}
void Log(const char*, ...) {}
'''

driver = r'''
int main(int argc, char** argv) {
    assert(argc == 2);
    using namespace Drivables;
    namespace Trace = HorseExitLeanTrace;
    RiderRig rig;
    PlayerCharacter player{&rig.root};
    auto sample = [&](unsigned ms, unsigned frame) { now = ms; Trace::Sample(&player, frame); };
    constexpr unsigned horse = 0xABCD;
    std::string scenario = argv[1];
    if (scenario == "ride") {
        rig.Pose(0, -20, 40);
        ride = horse;
        Trace::Begin(horse, false);
        sample(7000, 301);
        Trace::Clip("dismountLeft");
        rig.Pose(0, -20, 40);
        sample(7016, 302);
        rig.Pose(0, 10, 40);
        sample(7016, 302);
        rig.Pose(1.57079633f, -20, 40);
        RideControls::boost = true;
        RideControls::downKey = RideControls::horseKey;
        sample(7032, 303);
        Trace::Released(horse);
        ride = 0;
        rig.Pose(-1.57079633f, 20, 40);
        sample(7048, 304);
        RideControls::downKey = RideControls::onFootKey;
        RideControls::pad.buttons = RideControls::PadMask(RideControls::kPadA);
        rig.Pose(0, 0, 40);
        sample(7064, 305);
        RideControls::downKey = 0;
        RideControls::pad.buttons = RideControls::PadMask(RideControls::kPadRB);
        rig.root.bones.erase("Bip01 Pelvis");
        sample(7080, 306);
        RideControls::pad.buttons = 0;
        rig.Pose(0, 0, 0);
        sample(7096, 307);
        rig.Pose(0, 10, 40);
        rig.root.bones["Bip01 R Thigh"] = rig.root.bones["Bip01 L Thigh"];
        sample(7112, 308);
        rig.Pose(0, 10, 40);
        sample(7816, 309);
        sample(7848, 310);
        rig.Pose(0, -10, 40);
        sample(7848, 310);
        sample(7864, 311);
        sample(7880, 312);
        Trace::Cancel();
    } else if (scenario == "cancel") {
        rig.Pose(0, -10, 40);
        ride = horse;
        Trace::Begin(horse, true);
        sample(7000, 500);
        Trace::Cancel();
        Trace::Released(horse);
        Trace::Clip("stale");
        sample(7010, 501);
        ride = horse + 1;
        Trace::Begin(horse+1, false);
        Trace::Clip("quickRight");
        rig.Pose(0, 10, 40);
        sample(7030, 600);
        Trace::Released(horse);
        sample(7045, 601);
        Trace::Cancel();
    } else if (scenario == "world" || scenario == "remount") {
        ride = horse;
        rig.Pose(0, -20, 40);
        Trace::Begin(horse, false);
        Trace::Clip("jogLeft");
        sample(7000, 750);
        if (scenario == "world") {
            ++VehicleProfiles::epoch;
        } else {
            Trace::Released(horse);
            ride = horse + 1;
        }
        sample(7016, 751);
        sample(7032, 752);
        Trace::Cancel();
    } else if (scenario == "missing") {
        ride = horse;
        rig.Pose(0, -20, 40);
        Trace::Begin(horse, false);
        player.third = false;
        sample(7000, 800);
        assert(!rig.root.reads);
        player.third = true;
        player.root = nullptr;
        sample(7016, 801);
        player.root = &rig.root;
        sample(7032, 802);
        Trace::Cancel();
    } else if (scenario == "superseded") {
        rig.Pose(0, -20, 40);
        ride = horse;
        Trace::Begin(horse, true);
        sample(7000, 850);
        ride = horse + 1;
        Trace::Begin(horse+1, false);
        Trace::Clip("quick, \"right\"");
        sample(7016, 851);
        Trace::Clip("ordinaryRight");
        sample(7032, 852);
        sample(22100, 853);
        Trace::Cancel();
    } else return 2;
#if DRIVABLES_BUILD_MODE != 0
    assert(rig.root.reads == 0);
#endif
}
'''

def read_rows(path):
    with path.open() as stream:
        return list(csv.DictReader(line for line in stream if not line.startswith("#")))


def near(row, expected):
    value = float(row["forward_deg"])
    assert row["valid"] == "1" and abs(value - expected) < .02, (row, expected)


def check_ride(directory):
    paths = list(directory.glob("drivables_horse_exit_lean_*.csv"))
    assert len(paths) == 1, paths
    rows = read_rows(paths[0])
    by_frame = {int(r["frame"]): r for r in rows}
    assert list(by_frame) == list(range(301, 311)) and len(by_frame) == len(rows), list(by_frame)
    for frame in by_frame:
        stage = "request" if frame == 301 else "clip" if frame < 304 else "released"
        assert by_frame[frame]["stage"] == stage, by_frame[frame]
    assert by_frame[302]["clip"] == "dismountLeft" and int(by_frame[302]["passes"]) == 2
    assert by_frame[302]["boost_held"] == "0" and by_frame[303]["boost_held"] == "1"
    assert [(by_frame[n]["boost_held"], by_frame[n]["horse_boost_down"]) for n in range(302, 308)] == [
        ("0", "0"), ("1", "1"), ("0", "1"), ("0", "0"), ("0", "1"), ("0", "0")]
    assert int(by_frame[303]["since_release_ms"]) < 0
    assert int(by_frame[304]["since_release_ms"]) == 16
    angle = lambda dy: math.degrees(math.atan2(dy, 40))
    near(by_frame[301], angle(-20))
    near(by_frame[302], angle(10))
    near(by_frame[303], angle(-20))
    near(by_frame[304], angle(20))
    near(by_frame[305], 0)
    for frame in (306, 307, 308):
        assert by_frame[frame]["valid"] == "0", by_frame[frame]
    near(by_frame[310], angle(-10))
    assert int(by_frame[310]["passes"]) == 2


def check_cancel(directory):
    paths = list(directory.glob("drivables_horse_exit_lean_*.csv"))
    assert len(paths) == 2, paths
    rows = sorted((row for path in paths for row in read_rows(path)), key=lambda row: int(row["frame"]))
    assert [(int(r["frame"]),r["stage"]) for r in rows] == [(500,"request"),(600,"clip"),(601,"clip")], rows
    assert all(row["clip"] == "quickRight" for row in rows[1:])


def run():
    production = (root / "drivables/HorseExitLeanTrace.cpp").read_text()
    production = re.sub(r'^#include "[^"]+"', '', production, flags=re.MULTILINE)
    with TemporaryDirectory() as temp:
        work = Path(temp)
        source = work / "lean.cpp"
        source.write_text(fixture + '\n#include "drivables/HorseExitLeanTrace.h"\n' + production + driver)
        for mode in (0, 1, 2):
            exe = work / f"lean-{mode}"
            subprocess.run(["g++", "-std=c++17", "-Wall", "-Werror", f"-DDRIVABLES_BUILD_MODE={mode}",
                            "-I", str(root), str(source), "-o", str(exe)], check=True)
            for scenario in ("ride", "cancel", "world", "remount", "missing", "superseded"):
                directory = work / f"{mode}-{scenario}"
                directory.mkdir()
                subprocess.run([str(exe), scenario], cwd=directory, check=True)
                if mode == 0:
                    if scenario == "ride":
                        check_ride(directory)
                    elif scenario == "cancel":
                        check_cancel(directory)
                    elif scenario in ("world", "remount"):
                        files = list(directory.glob("drivables_horse_exit_lean_*.csv"))
                        assert len(files) == 1
                        rows = read_rows(files[0])
                        assert [int(row["frame"]) for row in rows] == [750], rows
                        reason = "world reset" if scenario == "world" else "remounted"
                        assert f"#end,{reason}\n" in files[0].read_text()
                    elif scenario == "missing":
                        file, = directory.glob("drivables_horse_exit_lean_*.csv")
                        rows = read_rows(file)
                        assert [(r["third_person"], r["valid"]) for r in rows] == [("0","0"),("1","0"),("1","1")]
                        assert all(math.isnan(float(r["forward_deg"])) for r in rows[:2])
                        near(rows[-1], math.degrees(math.atan2(-20, 40)))
                    else:
                        first, second = sorted(directory.glob("drivables_horse_exit_lean_*.csv"))
                        assert "#end,superseded\n" in first.read_text() and "#request_boost,1\n" in first.read_text()
                        assert [r["frame"] for r in read_rows(first)] == ["850"]
                        assert "#end,timeout\n" in second.read_text() and "#request_boost,0\n" in second.read_text()
                        rows = read_rows(second)
                        assert [(r["frame"], r["clip"],r["clip_attempt"]) for r in rows] == [
                            ("851", 'quick, "right"', "1"), ("852", "ordinaryRight", "2")]

                else:
                    assert not list(directory.iterdir())


if __name__ == "__main__":
    run()
    print("Horse exit lean trace: rendered rider sign, frame ownership, missing poses, cancellation and build modes passed")
