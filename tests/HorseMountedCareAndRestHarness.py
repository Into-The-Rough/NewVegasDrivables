import pathlib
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


def check_wiring() -> None:
    drivables = (ROOT / "Drivables.cpp").read_text(encoding="utf-8")
    assert "UpdateMountedHorseCareHold(" in drivables
    assert "HorseTetherRest::Update(" in drivables
    assert "HorseTetherRest::StepRiding(" in drivables
    assert "HorseTetherRest::NotifyMountOrUntether(" in drivables
    assert "HorseTetherRest::Forget(" in drivables
    assert "HorseTetherRest::Reset();" in drivables
    assert "HorseCareMountedBlockReason(" in drivables

    stamina = (ROOT / "drivables" / "HorseStaminaRuntime.cpp").read_text(encoding="utf-8")
    assert "frame.drainScale > 0 && frame.drainScale != 1.0f" in stamina

    cmd = (ROOT / "drivables" / "HorseCommandRuntime.cpp").read_text(encoding="utf-8")
    assert "OpenMountedHorseCommandMenu(" in cmd
    assert "HorseTetherRest::IsWellRested(" in cmd
    feed_fn = extract_function(cmd, "static bool UseHorseFeed(")
    assert "RefItemCount(horse, feed)" in feed_fn
    assert "fromSaddlebags" in feed_fn


def run_cpp_checks() -> None:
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

#include "drivables/HorseTetherRestPolicy.h"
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

static void TestTetherRestPolicy()
{{
    using namespace HorseTetherRestPolicy;

    // 1. Safe hitching accrues HP regen, extra stamina seconds, and earns Well-Rested at 25s.
    Entry e;
    float totalHealth = 0, totalExtraStamina = 0;
    bool earned = false;
    for (int i = 0; i < 260; ++i) {{
        auto step = StepHitched(e, 0.1f, 10.0f, true);
        totalHealth += step.healthRestore;
        totalExtraStamina += step.extraStaminaSeconds;
        if (step.newlyEarned) earned = true;
    }}
    assert(earned);
    assert(totalHealth > 75.0f);
    assert(totalExtraStamina > 35.0f);
    assert(std::fabs(DrainScale(e) - kWellRestedDrainScale) < 0.001f);
    assert(TakeAnnouncement(e));
    assert(!TakeAnnouncement(e));

    // 2. Unsafe state (combat) pauses healing and bonus accrual.
    Entry unsafe;
    auto ustep = StepHitched(unsafe, 1.0f, 10.0f, false);
    assert(ustep.healthRestore == 0.0f && ustep.extraStaminaSeconds == 0.0f && !ustep.fullRest);
    assert(DrainScale(unsafe) == 1.0f);

    // 3. Game-time advance >= 1 hour (Wait / Sleep) triggers fullRest & immediate Well-Rested.
    Entry slept;
    auto s1 = StepHitched(slept, 0.1f, 12.0f, true);
    assert(!s1.fullRest);
    auto s2 = StepHitched(slept, 0.1f, 12.0f + (1.0f / 24.0f), true);
    assert(s2.fullRest && s2.newlyEarned);
    assert(std::fabs(DrainScale(slept) - kWellRestedDrainScale) < 0.001f);

    // 4. Negative or absurdly huge game-day jump is ignored safely.
    Entry bad;
    StepHitched(bad, 0.1f, 50.0f, true);
    auto neg = StepHitched(bad, 0.1f, 10.0f, true);
    assert(!neg.fullRest);
    auto huge = StepHitched(bad, 0.1f, 1000.0f, true);
    assert(!huge.fullRest);

    // 5. Riding decays Well-Rested over 180 seconds (clamping large hitch dt to 0.5s) back to 1.0f.
    float scale = StepRiding(slept, 100.0f);
    assert(std::fabs(scale - kWellRestedDrainScale) < 0.001f);
    assert(std::fabs(slept.wellRestedRemaining - (kWellRestedDurationSeconds - 0.5f)) < 0.01f);
    for (int i = 0; i < 358; ++i) {{
        scale = StepRiding(slept, 0.5f);
        assert(std::fabs(scale - kWellRestedDrainScale) < 0.001f);
    }}
    scale = StepRiding(slept, 0.5f);
    assert(std::fabs(scale - 1.0f) < 0.001f);
}}

static void TestMountedWheel()
{{
    using namespace Drivables::HorseCommandMenu;

    // 1. Mounted stabled active horse at stop/walk near a rail.
    HorseCommandWheel w;
    w.view = View();
    w.view.mounted = true;
    w.view.stabled = true;
    w.view.active = true;
    w.view.canFeed = true;
    w.view.feedCount = 3;
    w.view.canInventory = true;
    w.view.canStimpak = true;
    w.view.stimpakCount = 2;
    w.view.needsStimpak = true;
    w.view.canPet = true;
    w.view.canHitch = true;

    assert(w.SlotEnabled(0) && w.SlotAction(0) == kActionRename);
    assert(w.SlotEnabled(1) && w.SlotAction(1) == kActionFeed);
    assert(!w.SlotEnabled(2));
    assert(w.SlotEnabled(3) && w.SlotAction(3) == kActionDismount && !std::strcmp(w.SlotLabel(3), "Dismount"));
    assert(w.SlotEnabled(4) && w.SlotAction(4) == kActionHitch && !std::strcmp(w.SlotLabel(4), "Hitch at Rail"));
    assert(w.SlotEnabled(5) && w.SlotAction(5) == kActionPet && !std::strcmp(w.SlotLabel(5), "Pat / Calm"));
    assert(w.SlotEnabled(6) && w.SlotAction(6) == kActionInventory);
    assert(w.SlotEnabled(7) && w.SlotAction(7) == kActionStimpak);

    // 2. Galloping blocks Feed, Stimpak, Saddlebags with clear context.
    w.view.canFeed = false;
    w.view.canStimpak = false;
    w.view.canInventory = false;
    w.view.canHitch = false;
    std::strcpy(w.view.feedContext, "Slow to a trot or stop first.");
    w.view.canInventory = true;
    std::strcpy(w.view.inventoryContext, "Rider + bags 120 / 1200 lb");
    assert(std::strstr(w.SlotContext(6), "120 / 1200"));
    w.view.mounted = false;
    assert(std::strstr(w.SlotContext(6), "120 / 1200"));
    w.view.mounted = true;
    w.view.canInventory = false;
    std::strcpy(w.view.inventoryContext, "Slow to a walk or stop to reach the saddlebags.");
    assert(!w.SlotEnabled(1) && std::strstr(w.SlotContext(1), "trot") != nullptr);
    assert(!w.SlotEnabled(4));
    assert(!w.SlotEnabled(6) && std::strstr(w.SlotContext(6), "walk") != nullptr);
    assert(!w.SlotEnabled(7));

    // 3. Mounted unstabled horse: Claim (0), Dismount (3), Pat/Calm (5) enabled; care/bags disabled.
    HorseCommandWheel u;
    u.view = View();
    u.view.mounted = true;
    u.view.stabled = false;
    u.view.canClaim = true;
    u.view.canPet = true;
    assert(u.SlotEnabled(0) && u.SlotAction(0) == kActionClaim);
    assert(u.SlotEnabled(3) && u.SlotAction(3) == kActionDismount);
    assert(u.SlotEnabled(5) && u.SlotAction(5) == kActionPet);
    for (UInt32 s : {{1u, 2u, 4u, 6u, 7u}}) assert(!u.SlotEnabled(s));

    // 4. Action ordering invariant below kActionVehicleClose.
    assert(kActionDismount < kActionVehicleClose);
    assert(kActionHitch < kActionVehicleClose);
}}

int main()
{{
    TestTetherRestPolicy();
    TestMountedWheel();
    std::puts("HorseMountedCareAndRestHarness: tether rest policy, mounted wheel slots and wiring passed");
    return 0;
}}
'''

    with tempfile.TemporaryDirectory(prefix="horse-mounted-care-") as tmp:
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
    check_wiring()
    run_cpp_checks()
