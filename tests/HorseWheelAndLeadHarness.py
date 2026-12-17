import pathlib
import re
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent


def extract_function(source: str, signature: str) -> str:
    pos = 0
    while True:
        idx = source.index(signature, pos)
        semi = source.find(";", idx)
        brace = source.find("{", idx)
        if brace != -1 and (semi == -1 or brace < semi):
            break
        pos = idx + len(signature)
    depth = 0
    for i in range(brace, len(source)):
        if source[i] == "{":
            depth += 1
        elif source[i] == "}":
            depth -= 1
            if depth == 0:
                return source[idx : i + 1]
    raise RuntimeError(f"Unclosed function {signature}")


def check_xml_and_wiring() -> None:
    xml_path = ROOT / "mod" / "menus" / "Drivables" / "HorseCommandWheel.xml"
    xml = xml_path.read_text(encoding="utf-8")
    for icon in ("feed_off.dds", "follow_off.dds", "pet_off.dds"):
        assert icon in xml, f"Missing {icon} in HorseCommandWheel.xml"
    for match in re.finditer(r"Interface\\Drivables\\HorseWheel\\([A-Za-z0-9_]+\.dds)", xml):
        dds = ROOT / "mod" / "textures" / "interface" / "drivables" / "horsewheel" / match.group(1)
        assert dds.is_file(), f"Missing icon texture {dds}"
    btn_xml = (ROOT / "mod" / "menus" / "prefabs" / "horse_button_wheel.xml").read_text(encoding="utf-8")
    icon_xml = (ROOT / "mod" / "menus" / "prefabs" / "horse_icon_wheel.xml").read_text(encoding="utf-8")
    assert 'trait="user14"' in btn_xml and 'trait="user14"' in icon_xml

    drivables = (ROOT / "Drivables.cpp").read_text(encoding="utf-8")
    assert "HorseLead::BeforeSave();" not in drivables
    for call in ("BeginLoad()", "Save(ser)", "Load(ser, version, length)", "OnPostLoad(succeeded)"):
        assert f"HorseLead::{call};" in drivables
    assert "type == 'DLHD'" in drivables
    assert "HorseLead::OnWorldReset();" in drivables
    assert "HorseLead::InjectInput(" in drivables
    assert "HorseLead::ApplyMove(" in drivables
    assert "HorseLead::Update(" in drivables
    assert "HorseLead::HitchToPost(" in drivables

    update_living = extract_function(drivables, "static void UpdateLivingMount(")
    assert "HorseTethers::IsPost(crosshair)" in update_living
    assert "HorseTethers::NearestPost(" not in update_living

    crea_act = extract_function(drivables, "static char __fastcall CreatureActivateHook(")
    assert crea_act.index("QueueHorseCommandActivation(mount)") < crea_act.index("HorseOwnership::RequestMount(mount)")

    ownership = (ROOT / "drivables" / "HorseOwnership.cpp").read_text(encoding="utf-8")
    cand = extract_function(ownership, "static StableResult StableCandidate(")
    assert "RideDriverForVehicle" in cand

    rider = (ROOT / "drivables" / "RiderAnim.cpp").read_text(encoding="utf-8")
    assert "HorseLead::OwnsMovement(" in rider
    assert "HorseLead::LimitPlayerStep(" in rider

    lead = (ROOT / "drivables" / "HorseLead.cpp").read_text(encoding="utf-8")
    lead_begin = extract_function(lead, "bool Begin(Actor* horse)")
    starting_pos = lead_begin.index("s_starting = true;")
    assert "BeginReason(" not in lead_begin[starting_pos:], "Begin must not call BeginReason after setting s_starting = true"
    lead_inject = extract_function(lead, "void InjectInput(OSInputGlobals* input)")
    assert "RideControls::Held(" not in lead_inject, "InjectInput must not read RideControls snapshot polluted by ForceControl(Run)"
    assert "SameExteriorSpace(" in lead


def run_cpp_checks() -> None:
    menu_h = (ROOT / "drivables" / "HorseCommandMenu.h").read_text(encoding="utf-8")
    menu_cpp = (ROOT / "drivables" / "HorseCommandMenu.cpp").read_text(encoding="utf-8")
    slots_src = "\n".join(
        extract_function(menu_cpp, sig)
        for sig in (
            "bool HorseCommandWheel::SlotEnabled(UInt32 slot) const",
            "Action HorseCommandWheel::SlotAction(UInt32 slot) const",
            "const char* HorseCommandWheel::SlotLabel(UInt32 slot) const",
            "const char* HorseCommandWheel::SlotContext(UInt32 slot) const",
        )
    )

    body = f'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

using UInt8 = std::uint8_t;
using UInt32 = std::uint32_t;
using SInt32 = std::int32_t;

#include "drivables/HorseLeadPolicy.h"
#include "drivables/HorseCommandMenu.h"

namespace Drivables::HorseCommandMenu
{{
    struct HorseCommandWheel
    {{
        View view;
        bool HorseNeedsFeed() const {{ return true; }}
        bool SlotEnabled(UInt32 slot) const;
        Action SlotAction(UInt32 slot) const;
        const char* SlotLabel(UInt32 slot) const;
        const char* SlotContext(UInt32 slot) const;
    }};

{slots_src}
}}

static void TestLeadPolicy()
{{
    using namespace HorseLeadPolicy;

    // 1. Slack deadzone: turning player camera in place must not move the horse.
    State s;
    s.heading = 0.0f;
    Input in;
    in.horseX = 0.0f; in.horseY = 0.0f;
    in.playerX = 0.0f; in.playerY = 95.0f;
    in.playerSpeed = 0.0f;
    for (int i = 0; i < 60; ++i) {{
        in.playerYaw = i * 0.1f;
        Output o = Step(s, in, 1.0f / 60.0f);
        assert(o.broken == BreakReason::None);
        assert(o.gait == Gait::Idle);
        assert(std::fabs(o.speed) < 0.01f);
    }}

    // 2. Pulling forward: horse ramps smoothly into walk and tracks player.
    State walk;
    walk.heading = 0.0f;
    float hx = 0.0f, hy = 0.0f, py = 120.0f;
    bool sawWalk = false;
    for (int i = 0; i < 180; ++i) {{
        py += 115.0f * (1.0f / 60.0f);
        Input wi;
        wi.horseX = hx; wi.horseY = hy;
        wi.playerX = 0.0f; wi.playerY = py;
        wi.playerYaw = 0.0f; wi.playerSpeed = 115.0f;
        Output o = Step(walk, wi, 1.0f / 60.0f);
        assert(o.broken == BreakReason::None);
        hx += o.worldX * (1.0f / 60.0f);
        hy += o.worldY * (1.0f / 60.0f);
        if (o.gait == Gait::Walk) sawWalk = true;
    }}
    assert(sawWalk);
    assert(py - hy > 100.0f && py - hy < 175.0f);

    // 3. Catchup trot when stretched past kTrotStartDistance.
    State trot;
    trot.heading = 0.0f;
    Input ti;
    ti.horseX = 0.0f; ti.horseY = 0.0f;
    ti.playerX = 0.0f; ti.playerY = 230.0f;
    ti.playerSpeed = 120.0f;
    Output to;
    for (int i = 0; i < 90; ++i) to = Step(trot, ti, 1.0f / 60.0f);
    assert(to.broken == BreakReason::None);
    assert(to.gait == Gait::Trot);
    assert(to.speed > kWalkSpeed + 30.0f);

    // 4. Backup yield when player walks into horse chest (< kBackUpDistance).
    State back;
    back.heading = 0.0f;
    Input bi;
    bi.horseX = 0.0f; bi.horseY = 0.0f;
    bi.playerX = 0.0f; bi.playerY = 50.0f;
    Output bo;
    for (int i = 0; i < 30; ++i) bo = Step(back, bi, 1.0f / 60.0f);
    assert(bo.broken == BreakReason::None);
    assert(bo.gait == Gait::Back);
    assert(bo.speed < -10.0f);

    // 5. Stretch break past kBreakDistance.
    State stretched;
    Input si;
    si.horseX = 0.0f; si.horseY = 0.0f;
    si.playerX = 0.0f; si.playerY = kBreakDistance + 5.0f;
    Output so = Step(stretched, si, 1.0f / 60.0f);
    assert(so.broken == BreakReason::Stretched);

    // 6. Obstacle stall break after kStuckSeconds with zero progress.
    State stuck;
    Input sti;
    sti.horseX = 0.0f; sti.horseY = 0.0f;
    sti.playerX = 0.0f; sti.playerY = 200.0f;
    Output sto;
    for (int i = 0; i < 200; ++i) {{
        sto = Step(stuck, sti, 1.0f / 60.0f);
        if (sto.broken != BreakReason::None) break;
    }}
    assert(sto.broken == BreakReason::Blocked);

    // 7. Dynamic rope sag decreases as rope stretches taut.
    assert(RopeSag(kRopeSlackLength) > RopeSag(kRopeTautLength));
    assert(std::fabs(RopeSag(kRopeSlackLength) - kMaxRopeSag) < 0.01f);
    assert(std::fabs(RopeSag(kRopeTautLength) - kMinRopeSag) < 0.01f);

    // 8. Hand-side hysteresis prevents flickering near center.
    int side = ChooseHandSide(1, -10.0f, 90.0f, 0.0f, 0.0f, 0.0f);
    assert(side == 1);
    side = ChooseHandSide(1, -35.0f, 90.0f, 0.0f, 0.0f, 0.0f);
    assert(side == -1);
    side = ChooseHandSide(-1, 10.0f, 90.0f, 0.0f, 0.0f, 0.0f);
    assert(side == -1);

    // 9. Gamepad stick walk clamp preserves direction and caps magnitude.
    std::int16_t lx = 32767, ly = 32767;
    ClampGamepadWalkStick(lx, ly, 16000.0f);
    float mag = std::hypot(static_cast<float>(lx), static_cast<float>(ly));
    assert(mag <= 16002.0f && mag >= 15990.0f);
    assert(std::abs(lx - ly) <= 1);

    // 10. ReleaseGate suppresses already-held bits until released, then fires fresh presses.
    ReleaseGate gate;
    assert(gate.Update(0x5) == 0);
    assert(gate.Update(0x5) == 0);
    assert(gate.Update(0x1) == 0);
    assert(gate.Update(0x5) == 0x4);
    assert(gate.Update(0x7) == 0x6);
}}

static void TestCommandWheel()
{{
    using namespace Drivables::HorseCommandMenu;

    // 1. Unstabled unowned horse: only Claim (slot 0) and Ride (slot 3) enabled.
    HorseCommandWheel w;
    w.view = View();
    w.view.stabled = false;
    w.view.canClaim = true;
    w.view.requiresTheft = false;
    assert(w.SlotEnabled(0) && w.SlotAction(0) == kActionClaim);
    assert(!std::strcmp(w.SlotLabel(0), "Claim Horse"));
    assert(w.SlotEnabled(3) && w.SlotAction(3) == kActionRide);
    assert(!std::strcmp(w.SlotLabel(3), "Ride"));
    for (UInt32 s : {{1u, 2u, 4u, 5u, 6u, 7u}}) assert(!w.SlotEnabled(s));

    // 2. Unstabled NPC-owned horse: Steal & Claim on slot 0, Steal on slot 3.
    w.view.requiresTheft = true;
    assert(w.SlotEnabled(0) && w.SlotAction(0) == kActionClaim);
    assert(!std::strcmp(w.SlotLabel(0), "Steal & Claim"));
    assert(w.SlotEnabled(3) && w.SlotAction(3) == kActionRide);
    assert(!std::strcmp(w.SlotLabel(3), "Steal"));

    // 3. Active owned stabled horse: Rename on slot 0, Lead on slot 4.
    w.view = View();
    w.view.stabled = true;
    w.view.active = true;
    w.view.stolen = false;
    w.view.canLead = true;
    assert(w.SlotEnabled(0) && w.SlotAction(0) == kActionRename);
    assert(!std::strcmp(w.SlotLabel(0), "Rename"));
    assert(w.SlotEnabled(4) && w.SlotAction(4) == kActionLead);
    assert(!std::strcmp(w.SlotLabel(4), "Lead"));

    // 4. Active stolen horse: Rename disabled.
    w.view.stolen = true;
    assert(!w.SlotEnabled(0));
    assert(std::strstr(w.SlotContext(0), "stolen horse") != nullptr);

    // 5. Inactive stabled horse: Make Active on slot 0.
    w.view.active = false;
    assert(w.SlotEnabled(0) && w.SlotAction(0) == kActionMakeActive);
    assert(!std::strcmp(w.SlotLabel(0), "Make Active"));

    // 6. Slot 4 priority: Cart > Tethered > Leading > Lead.
    w.view.leading = true;
    assert(w.SlotEnabled(4) && w.SlotAction(4) == kActionReleaseLead);
    assert(!std::strcmp(w.SlotLabel(4), "Release Lead"));
    w.view.tethered = true;
    assert(w.SlotEnabled(4) && w.SlotAction(4) == kActionUntether);
    assert(!std::strcmp(w.SlotLabel(4), "Untether"));
    w.view.trailerHitched = true;
    assert(w.SlotEnabled(4) && w.SlotAction(4) == kActionUnhitch);
    assert(!std::strcmp(w.SlotLabel(4), "Unharness Cart"));

    // 7. Action ordering invariant: all horse actions stay below kActionVehicleClose.
    assert(kActionClaim < kActionVehicleClose);
    assert(kActionRename < kActionVehicleClose);
    assert(kActionLead < kActionVehicleClose);
    assert(kActionReleaseLead < kActionVehicleClose);
}}

int main()
{{
    TestLeadPolicy();
    TestCommandWheel();
    std::puts("HorseWheelAndLeadHarness: lead policy, wheel slots, XML icons and wiring passed");
    return 0;
}}
'''

    with tempfile.TemporaryDirectory(prefix="horse-wheel-lead-") as tmp:
        cpp = pathlib.Path(tmp) / "test.cpp"
        cpp.write_text(body, encoding="utf-8")
        for label, flags in (
            ("release", ["-O2"]),
            ("sanitizers", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]),
        ):
            exe = pathlib.Path(tmp) / label
            subprocess.run(
                ["g++", "-std=c++17", *flags, "-I", str(ROOT), str(cpp), "-o", str(exe)],
                check=True,
            )
            subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    check_xml_and_wiring()
    run_cpp_checks()
