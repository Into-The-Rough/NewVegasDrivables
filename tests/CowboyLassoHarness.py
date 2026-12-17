#!/usr/bin/env python3
"""Verify Cowboy Lasso policy, assets (NIF/DDS/WAV/ESM), and runtime wiring."""
import math
import pathlib
import struct
import subprocess
import sys
import tempfile
import wave

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))


def check_assets():
    from PIL import Image, ImageChops
    from pyffi.formats.nif import NifFormat
    from bake_ghoul_sprites import check_dds

    check_dds(ROOT / "mod/textures/drivables/clutter/cowboy_lasso_d.dds", 256, want=b"DXT1")
    check_dds(ROOT / "mod/textures/drivables/clutter/cowboy_lasso_n.dds", 256, want=b"DXT1")
    icon = ROOT / "mod/textures/drivables/interface/icons/cowboy_lasso.dds"
    check_dds(icon, 256, want=b"DXT5")
    with Image.open(icon) as texture, Image.open(ROOT / "assets/source/pipboy-icons/cowboy_lasso.png") as mask:
        assert mask.size == texture.size and mask.mode == "L"
        alpha = texture.getchannel("A")
        x0, y0, x1, y1 = alpha.getbbox()
        assert 108 <= x1 - x0 <= 116 and 114 <= y1 - y0 <= 122
        assert abs(x0 + x1 - 256) <= 2 and abs(y0 + y1 - 256) <= 2
        assert texture.getextrema() == ((255, 255),) * 3 + ((0, 255),)
        # BC3 has eight alpha levels per block
        assert ImageChops.difference(alpha, mask).getextrema()[1] <= 20

    expected_nifs = {
        "cowboy_lasso.nif": (False, 0),
        "cowboy_lasso_loop.nif": (False, 0),
        "cowboy_lasso_rope.nif": (False, 0),
        "cowboy_lasso_cuff.nif": (False, 0),
    }
    for name, (want_skin, want_bones) in expected_nifs.items():
        path = ROOT / "mod/meshes/drivables/clutter" / name
        d = NifFormat.Data()
        with path.open("rb") as f:
            d.read(f)
        assert d.header.version == 0x14020007 and d.header.user_version == 11 and d.header.user_version_2 == 34
        root = d.roots[0]
        shapes = [b for b in root.tree() if isinstance(b, NifFormat.NiTriShape)]
        assert len(shapes) == 1, name
        assert bool(shapes[0].skin_instance) == want_skin, name
        bones = [b for b in root.tree() if isinstance(b, NifFormat.NiNode) and b.name.startswith(b"LassoBone")]
        assert len(bones) == want_bones, (name, len(bones))
        if want_skin:
            assert shapes[0].data.radius >= 3000.0

    for wav_name in ("lasso_whirl.wav", "lasso_throw.wav", "lasso_catch.wav", "lasso_snap.wav", "lasso_hogtie.wav", "lasso_creak.wav", "lasso_heave.wav"):
        path = ROOT / "mod/sound/fx/drivables/actions" / wav_name
        with wave.open(str(path), "rb") as w:
            assert (w.getnchannels(), w.getsampwidth(), w.getframerate()) == (1, 2, 44100), wav_name
            assert w.getnframes() > 8000, wav_name

    subprocess.run([sys.executable, str(ROOT / "tools/add_cowboy_lasso_record.py"), "--check"], check=True)
    from add_cowboy_lasso_record import PICKUPS
    x, y, z, _ = next(pose for _, place, pose in PICKUPS if place == "TradingPost188")
    assert 120 < x - 31691.7 < 170 and abs(y - 32307.6) < 25 and 5471 < z < 5485


def check_wiring():
    drivables = (ROOT / "Drivables.cpp").read_text(encoding="utf-8")
    for token in (
        "CowboyLasso::InjectInput",
        "CowboyLasso::Update(",
        "CowboyLasso::ApplyHorseMove",
        "CowboyLasso::TryActivateNpc",
        "CowboyLasso::TryActivateHorse",
        "CowboyLasso::UpdateCrosshairPrompt",
        "CowboyLasso::Forget",
        "CowboyLasso::OnWorldReset",
        "CowboyLasso::Save(ser)",
        "CowboyLasso::LoadCatch(ser, version, length)",
        "CowboyLassoEjectRider",
    ):
        assert token in drivables, f"Missing {token} in Drivables.cpp"

    assert "CowboyLasso::BeforeSave" not in drivables and "type == 'DLRC'" in drivables
    combat = (ROOT / "drivables/VehicleCombat.cpp").read_text(encoding="utf-8")
    assert "CowboyLasso::IsLassoWeapon" in combat and "CowboyLasso::UpdateMounted" in combat
    profiles = (ROOT / "drivables/VehicleProfiles.cpp").read_text(encoding="utf-8")
    assert "CowboyLasso::Bind(" in profiles
    rider_anim = (ROOT / "drivables/RiderAnim.cpp").read_text(encoding="utf-8")
    assert rider_anim.count("CowboyLasso::OwnsHorseMovement") >= 2
    camera = (ROOT / "drivables/DriveCamera.cpp").read_text(encoding="utf-8")
    assert "CowboyLasso::ApplyPoseAndVisuals" in camera
    vcxproj = (ROOT / "DrivablesNVSE.vcxproj").read_text(encoding="utf-8")
    for name in ("CowboyLasso.cpp", "CowboyLassoVisuals.cpp", "CowboyLassoPolicy.h"):
        assert name in vcxproj, f"Missing {name} in vcxproj"


def check_cpp_policy():
    body = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include "drivables/CowboyLassoPolicy.h"

int main()
{
    using namespace CowboyLassoPolicy;

    // 1. Charge curve & spin progression
    float charge = 0, spin = 0;
    for (int i = 0; i < 100; ++i) StepCharge(charge, spin, 0.01f);
    assert(std::fabs(charge - kChargeFullSeconds) < 0.001f);
    assert(std::fabs(ComputeThrowSpeed(0.0f) - kMinThrowSpeed) < 0.1f);
    assert(std::fabs(ComputeThrowSpeed(1.0f) - kMaxThrowSpeed) < 0.1f);

    // 2. Ballistic flight drops under gravity and times out cleanly
    Vec3 p{0, 0, 100}, v{0, 1000, 120};
    float elapsed = 0, fspin = 0;
    int steps = 0;
    while (StepFlight(p, v, fspin, elapsed, 0.02f)) ++steps;
    assert(steps > 40 && p.y > 900.0f && v.z < 0.0f);

    // 3. Target classification
    assert(ClassifyTarget(true, true, false, false, false, 1.0f) == TargetKind::WildHorse);
    assert(ClassifyTarget(true, false, false, false, false, 1.0f) == TargetKind::OwnedHorse);
    assert(ClassifyTarget(false, false, true, true, false, 1.0f) == TargetKind::MountedRider);
    assert(ClassifyTarget(false, false, false, true, false, 1.0f) == TargetKind::Humanoid);
    assert(ClassifyTarget(false, false, false, false, false, 0.9f) == TargetKind::Creature);
    assert(ClassifyTarget(false, false, false, false, true, 1.0f) == TargetKind::HeavyBeast);
    assert(ClassifyTarget(false, false, false, false, false, 1.5f) == TargetKind::HeavyBeast);

    // 4. RDR2 drag lethality: walk/trot safe, gallop deals escalating damage
    assert(DragDamageRate(0.0f) == 0.0f);
    assert(DragDamageRate(200.0f) == 0.0f);
    assert(DragDamageRate(kDragDamageStartSpeed) == 0.0f);
    assert(DragDamageRate(380.0f) > 1.0f);
    assert(DragDamageRate(540.0f) >= kDragDamagePerSecondMax);

    // 5. Rope reeling & snap timer
    float len = 350.0f;
    for (int i = 0; i < 20; ++i) len = StepRopeLength(len, len, true, false, 0.05f);
    assert(len < 200.0f && len >= kMinRopeLength);
    float over = 0;
    assert(!ShouldSnap(400.0f, 300.0f, over, 0.1f));
    assert(!ShouldSnap(700.0f, 300.0f, over, 0.1f));
    assert(ShouldSnap(700.0f, 300.0f, over, 0.25f));

    // 6. Wild horse calming & pull steering
    float calm = 0;
    bool calmed = false;
    for (int i = 0; i < 40; ++i)
        if (StepWildHorseCalm(calm, true, true, 0.1f)) calmed = true;
    assert(calmed && calm >= 1.0f);

    HorsePullStep hstep = ComputeHorsePullMove({0, 400, 0}, {0, 0, 0}, 0.0f, 200.0f, true, true, 0.5f, 0.05f);
    assert(hstep.taut && hstep.vy > 100.0f && hstep.gait >= HorseGait::Walk);

    // 7. Verlet rope simulation (sag, ground clamp, retract) & anatomical arm IK clamp
    RopeSim sim;
    InitRopeSim(sim, {0, 0, 100}, {0, 200, 100});
    for (int i = 0; i < 40; ++i)
        StepRopeSim(sim, {0, 0, 100}, {0, 200, 100}, 280.0f, 50.0f, 620.0f, 0.96f, 0.016f);
    assert(std::fabs(sim.pos[0].y) < 0.01f && std::fabs(sim.pos[7].y - 200.0f) < 0.01f);
    assert(sim.pos[3].z < 98.0f && sim.pos[3].z >= 50.0f);

    // Retract settles briefly then reels back to hand cleanly
    Vec3 rpos{0, 400, 10};
    float relapsed = 0;
    int rsteps = 0;
    while (StepRetract(rpos, {0, 0, 100}, 0.0f, relapsed, 0.02f)) ++rsteps;
    assert(rsteps > 10 && Dist3(rpos, {0, 0, 100}) <= kRetractDoneDist + 25.0f);

    //a committed throw coils and swings before the loop leaves the hand, and an idle wind never releases
    float wind = 0, windSpin = 0;
    int windSteps = 1;
    while (!StepThrowWind(wind, windSpin, 0.5f, 1.0f / 60.0f)) ++windSteps;
    assert(wind >= kThrowWindSeconds + kThrowSwingSeconds && windSteps >= 8 && windSteps <= 10);
    float noWind = -1.0f;
    assert(!StepThrowWind(noWind, windSpin, 0.5f, 0.016f) && noWind == -1.0f);

    //the throwing hand's path never jumps: weights sum to one and move a little per millisecond through every beat
    float lastW[5] = {1, 0, 0, 0, 0};
    float releaseAt = kThrowWindSeconds + kThrowSwingSeconds;
    for (float t = 0; t < 0.7f; t += 0.001f) {
        ThrowPath tp = t < releaseAt ? ThrowPathAt(t, -1.0f) : ThrowPathAt(releaseAt, t - releaseAt);
        float w[5] = {tp.from, tp.back, tp.release, tp.through, tp.rest};
        float sum = 0, moved = 0;
        for (int k = 0; k < 5; ++k) {
            assert(w[k] > -1e-5f && w[k] < 1.0f + 1e-5f);
            sum += w[k];
            moved += std::fabs(w[k] - lastW[k]);
            lastW[k] = w[k];
        }
        assert(std::fabs(sum - 1.0f) < 1e-4f && moved < 0.09f);
    }
    assert(ThrowPathAt(0, -1.0f).from == 1.0f && ThrowPathAt(kThrowWindSeconds, -1.0f).back == 1.0f);
    assert(ThrowPathAt(releaseAt, 0).release == 1.0f && ThrowPathAt(releaseAt, 5.0f).rest == 1.0f);

    //a follower never takes a goal jump in one frame, arrives, and gives the same motion at any frame rate
    for (float fdt : {1.0f / 30.0f, 1.0f / 60.0f, 1.0f / 144.0f}) {
        Follow fol;
        assert(StepFollow(fol, 0.0f, 48.0f, fdt) == 0.0f);
        assert(StepFollow(fol, 20.0f, 48.0f, fdt) < 12.5f);
        for (float t = fdt; t < 0.3f; t += fdt) StepFollow(fol, 20.0f, 48.0f, fdt);
        assert(std::fabs(fol.pos - 20.0f) < 0.05f);
    }
    Follow coarse, fine;
    StepFollow(coarse, 0.0f, 48.0f, 0.1f);
    StepFollow(fine, 0.0f, 48.0f, 0.1f);
    StepFollow(coarse, 10.0f, 48.0f, 0.1f);
    for (int k = 0; k < 10; ++k) StepFollow(fine, 10.0f, 48.0f, 0.01f);
    assert(std::fabs(coarse.pos - fine.pos) < 1e-3f);

    // Braced hand stays in forward/right cone even when target is directly behind the player
    Vec3 sh{0, 0, 100}, fwd{0, 1, 0}, right{1, 0, 0};
    Vec3 behindTarget{0, -300, 60};
    Vec3 braced = ComputeBracedHandTarget(sh, fwd, right, behindTarget, false);
    assert(braced.y > sh.y); //never twists backward behind torso
    Vec3 tw = ComputeTwirlHandTarget(sh, fwd, right, 1.2f, 0.7f);
    assert(std::isfinite(tw.x) && tw.z > 115.0f && tw.y > sh.y);

    // 8. Dumpster recognition & aim-based disarm geometry
    assert(IsDumpsterText("Clutter\\Dumpster\\dumpster02.nif"));
    assert(IsDumpsterText("Clutter\\Dumpster\\DumpsterAltStorage03.NIF"));
    assert(IsDumpsterText("Dumpster"));
    assert(!IsDumpsterText("Clutter\\Dumpster\\DumpsterLid.nif"));
    assert(!IsDumpsterText("Clutter\\Dumpster\\Dumpster_01_LID.NIF"));
    assert(!IsDumpsterText("Clutter\\Dumpster\\Debris.nif"));
    CatchHandoff handoff;
    handoff.Step(true, true, false, false);
    for (int i=0; i<600; ++i) handoff.Step(true, false, true, false);
    handoff.Step(true, false, false, false);
    assert(handoff.keepCatch);
    for (int i=0; i<600; ++i) handoff.Step(true, false, false, false);
    assert(handoff.keepCatch);
    handoff.Step(false, false, false, false);
    assert(!handoff.keepCatch);
    handoff.Step(true, true, false, false);
    handoff.Step(true, false, false, false);
    assert(handoff.keepCatch);
    handoff.Step(true, false, false, true);
    handoff.Step(true, false, false, false);
    assert(!handoff.keepCatch);
    assert(!IsDumpsterText("Clutter\\Footlocker\\Footlocker01.nif"));
    assert(!IsDumpsterText(nullptr));

    Vec3 camO{0, 0, 100}, camD{0, 1, 0};
    Vec3 chestAt{0, 300, 90}, wepRight{26, 300, 92};
    assert(!AimSelectsDisarm(camO, camD, wepRight, chestAt, kMaxThrowRange)); //aimed at chest -> normal lasso
    Vec3 aimWep{26.0f / 301.12f, 300.0f / 301.12f, -8.0f / 301.12f};
    assert(AimSelectsDisarm(camO, aimWep, wepRight, chestAt, kMaxThrowRange)); //aimed at weapon -> disarm
    assert(!AimSelectsDisarm(camO, aimWep, {26, 900, 92}, {0, 900, 90}, kMaxThrowRange)); //out of range
    Vec3 hatPos{0, 300, 128};
    Vec3 aimHat{0, 300.0f / 301.30f, 28.0f / 301.30f};
    assert(!AimSelectsHat(camO, camD, hatPos, chestAt, kMaxThrowRange)); //aimed at chest -> normal lasso
    assert(AimSelectsHat(camO, aimHat, hatPos, chestAt, kMaxThrowRange)); //aimed at hat -> knock hat off
    Vec3 yank = ComputeDisarmYankVel(wepRight, {0, 0, 100});
    assert(yank.y < -3.0f && yank.z >= 1.8f && yank.z <= 4.2f);

    // 9. Target resistance rules (robots, monsters, Power Armor, braced heavy armor, alert STR, bypasses)
    {
        LassoResistInput base{};
        assert(EvaluateLassoResist(base) == ResistReason::None);

        // Robots, Super Mutants, Abominations, and large creatures snap free
        LassoResistInput robot = base;
        robot.isHumanoid = false;
        robot.creatureType = 6;
        assert(EvaluateLassoResist(robot) == ResistReason::Robot);

        LassoResistInput deathclaw = base;
        deathclaw.isHumanoid = false;
        deathclaw.creatureType = 3;
        assert(EvaluateLassoResist(deathclaw) == ResistReason::HeavyOrMassive);

        LassoResistInput mutant = base;
        mutant.isHumanoid = false;
        mutant.creatureType = 4;
        assert(EvaluateLassoResist(mutant) == ResistReason::HeavyOrMassive);

        LassoResistInput dog = base;
        dog.isHumanoid = false;
        dog.creatureType = 0;
        dog.targetStrength = 5.0f;
        assert(EvaluateLassoResist(dog) == ResistReason::None);

        // Power Armor always resists while alive, never blocks corpses or horses
        LassoResistInput pa = base;
        pa.wearingPowerArmor = true;
        pa.playerStrength = 10.0f;
        assert(EvaluateLassoResist(pa) == ResistReason::PowerArmor);
        pa.isDead = true;
        assert(EvaluateLassoResist(pa) == ResistReason::None);

        // Heavy armor: alert facing resists below effStr 7, bypassed by STR 7+, horseback, flanking, or low HP
        LassoResistInput ha = base;
        ha.wearingHeavyArmor = true;
        ha.alertedFacingPlayer = true;
        ha.playerStrength = 5.0f;
        assert(EvaluateLassoResist(ha) == ResistReason::HeavyArmorBraced);
        ha.playerStrength = 7.0f;
        assert(EvaluateLassoResist(ha) == ResistReason::None);
        ha.playerStrength = 5.0f;
        ha.playerMounted = true; //+2 mounted STR bonus -> 7
        assert(EvaluateLassoResist(ha) == ResistReason::None);
        ha.playerMounted = false;
        ha.alertedFacingPlayer = false; //flanked / unaware
        assert(EvaluateLassoResist(ha) == ResistReason::None);
        ha.alertedFacingPlayer = true;
        ha.targetHealthFrac = 0.40f; //weakened below 50% HP
        assert(EvaluateLassoResist(ha) == ResistReason::None);

        // Alert stronger opponent resists on foot, bypassed on horseback / flank / wounded
        LassoResistInput brute = base;
        brute.alertedFacingPlayer = true;
        brute.playerStrength = 5.0f;
        brute.targetStrength = 7.0f;
        assert(EvaluateLassoResist(brute) == ResistReason::AlertTooStrong);
        brute.survival = 39;
        assert(EvaluateLassoResist(brute) == ResistReason::AlertTooStrong);
        brute.survival = 40;
        assert(EvaluateLassoResist(brute) == ResistReason::None);
        brute.targetStrength = 8;
        brute.survival = 74;
        assert(EvaluateLassoResist(brute) == ResistReason::AlertTooStrong);
        brute.survival = 75;
        assert(EvaluateLassoResist(brute) == ResistReason::None);
        brute.survival = 0;
        brute.targetStrength = 7;
        brute.playerMounted = true; //effStr 7 >= tgtStr - 1
        assert(EvaluateLassoResist(brute) == ResistReason::None);
        brute.playerMounted = false;
        brute.alertedFacingPlayer = false;
        assert(EvaluateLassoResist(brute) == ResistReason::None);

        // Extreme strength gap resists even unaware while healthy
        LassoResistInput weakThrower = base;
        weakThrower.playerStrength = 2.0f;
        weakThrower.targetStrength = 8.0f;
        assert(EvaluateLassoResist(weakThrower) == ResistReason::OverpoweredStr);
        weakThrower.targetHealthFrac = 0.35f;
        assert(EvaluateLassoResist(weakThrower) == ResistReason::None);

        // Horses, mounted riders, and already-hogtied captives are never blocked by humanoid brace/STR rules
        LassoResistInput rider = base;
        rider.isMountedRider = true;
        rider.alertedFacingPlayer = true;
        rider.wearingHeavyArmor = true;
        rider.targetStrength = 9.0f;
        assert(EvaluateLassoResist(rider) == ResistReason::None);

        LassoResistInput tied = base;
        tied.isAlreadyHogtied = true;
        tied.wearingPowerArmor = true;
        assert(EvaluateLassoResist(tied) == ResistReason::None);

        assert(ResistMessage(ResistReason::Robot)[0] != '\0');
        assert(ResistMessage(ResistReason::PowerArmor)[0] != '\0');
        assert(ResistMessage(ResistReason::HeavyArmorBraced)[0] != '\0');
        assert(ResistMessage(ResistReason::AlertTooStrong)[0] != '\0');
        assert(ResistMessage(ResistReason::OverpoweredStr)[0] != '\0');
        assert(ResistMessage(ResistReason::HeavyOrMassive)[0] != '\0');
    }

    // 10. Released captives go back to the life state they were taken in
    {
        assert(CapturedLifeState(kLifeAlive) == kLifeAlive);
        assert(CapturedLifeState(kLifeRestrained) == kLifeRestrained);
        assert(CapturedLifeState(3) == kLifeAlive); //unconscious is never recorded as a restraint
        std::uint8_t to = 0xFF;
        assert(ReleaseLifeState(kLifeRestrained, kLifeAlive, to) && to == kLifeAlive);
        assert(!ReleaseLifeState(kLifeRestrained, kLifeRestrained, to)); //scripted restraint is kept
        assert(ReleaseLifeState(kLifeAlive, kLifeRestrained, to) && to == kLifeRestrained); //re-roped then untied
        assert(!ReleaseLifeState(kLifeAlive, kLifeAlive, to));
        assert(!ReleaseLifeState(3, kLifeAlive, to)); //unconscious is left alone
        assert(!ReleaseLifeState(1, kLifeRestrained, to)); //dying is left alone
        assert(ReleaseLifeState(kLifeRestrained, 0xEE, to) && to == kLifeAlive); //unknown saved byte reads as alive
        assert(ReleaseProvokes(kLifeAlive) && !ReleaseProvokes(kLifeRestrained));
    }

    // 11. A full pool gives up a corpse before a live captive, and never the one on the shoulder
    {
        HogtieSlotFacts slots[8];
        assert(PickHogtieSlot(slots, 8, 1000) == 0);
        for (unsigned i = 0; i < 8; ++i) {
            slots[i].used = true;
            slots[i].tiedAtTick = 500 + i * 10;
        }
        slots[5].used = false;
        assert(PickHogtieSlot(slots, 8, 1000) == 5); //free slot first
        slots[5].used = true;
        assert(PickHogtieSlot(slots, 8, 1000) == 0); //oldest live captive
        slots[6].corpse = true;
        slots[3].corpse = true;
        assert(PickHogtieSlot(slots, 8, 1000) == 3); //oldest corpse beats any live captive
        slots[3].corpse = false;
        assert(PickHogtieSlot(slots, 8, 1000) == 6);
        slots[6].corpse = false;
        slots[0].carried = true;
        assert(PickHogtieSlot(slots, 8, 1000) == 1); //the carried captive is passed over
        slots[2].tiedAtTick = 0; //loaded from a save, tick unknown
        assert(PickHogtieSlot(slots, 8, 1000) == 2);

        HogtieSlotFacts wrap[2];
        wrap[0].used = wrap[1].used = true;
        wrap[0].tiedAtTick = 0x00000005u; //tied after the tick counter wrapped
        wrap[1].tiedAtTick = 0xFFFFFF00u; //tied before it
        assert(PickHogtieSlot(wrap, 2, 0x10u) == 1);
    }

    std::puts("CowboyLassoHarness: policy, assets, ESM and wiring passed");
    {
        //a lifted body starts and ends where it is asked to and swings out past both on the way
        Vec3 ground{0, 40, 12}, via{-23, 38, 112}, onShoulder{-13.5f, -6, 111.5f};
        Vec3 a = HoistPoint(ground, via, onShoulder, 0.0f), b = HoistPoint(ground, via, onShoulder, 1.0f);
        assert(Dist3(a, ground) < 0.001f && Dist3(b, onShoulder) < 0.001f);
        Vec3 mid = HoistPoint(ground, via, onShoulder, 0.5f);
        assert(mid.x < -14.0f && mid.y > 25.0f && mid.z > 80.0f);
        //it lies across the carrier until it is well up, then turns in
        assert(HoistTurn(0.0f) == 0.0f && HoistTurn(kHoistTurnFrom) == 0.0f && HoistTurn(1.0f) == 1.0f);
        assert(HoistTurn(0.7f) > 0.4f && HoistTurn(0.7f) < 0.6f);
        //a hand goal inside the trunk comes straight out to its skin, one outside is left alone
        Vec3 hips{0, 0, 60}, neck{0, 0, 100}, forward{0, 1, 0};
        Vec3 in = ClearOfTrunk({3, 4, 80}, hips, neck, forward);
        assert(std::fabs(std::sqrt(in.x * in.x + in.y * in.y) - kTrunkKeepOut) < 0.001f && std::fabs(in.z - 80.0f) < 0.001f);
        assert(std::fabs(in.x / in.y - 0.75f) < 0.001f);
        Vec3 out = ClearOfTrunk({0, 20, 80}, hips, neck, forward);
        assert(out.x == 0.0f && out.y == 20.0f && out.z == 80.0f);
        Vec3 centre = ClearOfTrunk({0, 0, 80}, hips, neck, forward);
        assert(std::fabs(centre.y - kTrunkKeepOut) < 0.001f && centre.x == 0.0f);
        Vec3 below = ClearOfTrunk({0, 2, 55}, hips, neck, forward);
        assert(Dist3(below, hips) >= kTrunkKeepOut - 0.001f);
    }
    return 0;
}
'''
    with tempfile.TemporaryDirectory(prefix="cowboy-lasso-") as tmp:
        cpp = pathlib.Path(tmp) / "test.cpp"
        cpp.write_text(body, encoding="utf-8")
        for label, flags in (
            ("release", ["-O2"]),
            ("sanitizers", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]),
        ):
            exe = pathlib.Path(tmp) / label
            subprocess.run(["g++", "-std=c++17", *flags, "-I", str(ROOT), str(cpp), "-o", str(exe)], check=True)
            subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    check_assets()
    check_wiring()
    check_cpp_policy()
