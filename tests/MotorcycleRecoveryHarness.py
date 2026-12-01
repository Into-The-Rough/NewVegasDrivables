"""Compile the production tyre-input gate and replay riderless slide/spin states."""

from pathlib import Path
import subprocess
import tempfile


root = Path(__file__).resolve().parents[1]
prefix = r'''
#define main FleetCalibrationMain
#include "tests/FleetCalibration.cpp"
#undef main
#include "dynamics/PatchContactInput.h"
#include <cassert>

static bool s_rollover = false, s_airborne = false;
static HavokBody::PhysicalRolloverState s_hkRollover;
static HavokBody::Frame s_hkFrame;
static bool s_fPhHit[4], s_fWheelGnd[4];
static float s_fWheelSupport[4], s_hkSuspN[4];

static void Sample(FrameInput& input, const Parameters& p, bool measuredSuspensionLoad = true)
{
    PatchContactSetup setup;
    setup.bicycle = p.bicycle;
    setup.motorcycle = p.motorcycle;
    setup.rollover = s_rollover;
    setup.physicalRollover = s_hkRollover.active;
    setup.airborne = s_airborne;
    setup.upDot = s_hkFrame.upDot;
    setup.measuredSuspensionLoad = measuredSuspensionLoad;
    const float friction[4] = {1.15f, 1.15f, 1.15f, 1.15f};
    const float lengths[4] = {};
    PreparePatchContacts(input, setup, {s_fPhHit, s_fWheelGnd, s_fWheelSupport,
        s_hkSuspN, s_hkSuspN, friction, lengths, lengths});
'''
suffix = r'''
}

static float Energy(const State& state, const Parameters& p)
{
    return .5f * p.mass * (state.forward*state.forward + state.left*state.left)
        + .5f * YawInertia(p) * state.yawRate*state.yawRate;
}

static State Replay(const Parameters& p, int hz, bool oldGate, bool spinOnly)
{
    State state;
    Reset(state, p);
    state.forward = spinOnly ? 0 : -.51f;
    state.left = spinOnly ? 0 : -8.8f;
    state.yawRate = 2.459f;
    FrameInput input;
    input.dt = 1.0f/hz;
    input.integrate = input.drivetrain = true;
    input.engineOn = false;
    input.motorcycleHandlingPreset = kHandlingBalanced;
    input.motorcycleLateralG = .45f * .93f;
    input.normalAcceleration = 9.81f;
    for (int w = 0; w < 4; ++w) {
        input.freeRolling[w] = true;
        input.surfaceFriction[w] = 1.15f;
    }
    float initialEnergy = Energy(state, p);
    //the old crash debounce withholds tyre forces for the whole upright window.
    for (int frame = 0; frame < hz*9/10; ++frame) {
        Sample(input, p);
        if (oldGate)
            for (int w = 0; w < 4; ++w) input.supported[w] = false, input.support[w] = 0;
        input.loadTargetLong = state.contactAccelerationLong;
        input.loadTargetLat = state.contactAccelerationLat;
        assert(StepFrame(state, p, input));
        assert(Energy(state, p) <= initialEnergy + .1f);
        assert(state.patch[1].normalLoad == 0 && state.patch[3].normalLoad == 0);
    }
    return state;
}

int main()
{
    Parameters p;
    bool found = false;
    for (const auto& profile : ReadProfiles("config/NewVegasDrivables.ini"))
        if (profile.section == "Vehicle4") p = BuildParameters(profile), found = true;
    assert(found && p.motorcycle && p.bicycle);
    s_hkRollover.active = true;
    s_hkFrame.upDot = .99f;
    for (int w = 0; w < 4; ++w) {
        s_fPhHit[w] = s_fWheelGnd[w] = true;
        s_fWheelSupport[w] = 1;
        s_hkSuspN[w] = 736;
    }
    FrameInput input;
    Sample(input, p);
    assert(input.supported[0] && input.supported[2]);
    assert(!input.supported[1] && !input.supported[3]);
    for (float up : {-1.0f, 0.0f, .6f, .85f, std::numeric_limits<float>::quiet_NaN()}) {
        s_hkFrame.upDot = up; Sample(input, p);
        assert(!input.supported[0] && !input.supported[2]);
    }
    s_hkFrame.upDot = .99f;
    s_airborne = true; Sample(input, p); assert(!input.supported[0]); s_airborne = false;
    s_rollover = true; Sample(input, p); assert(!input.supported[0]); s_rollover = false;
    Sample(input, p, false); assert(!input.supported[0]);
    Parameters car = p; car.motorcycle = car.bicycle = false;
    Sample(input, car); assert(!input.supported[0]);
    Parameters pedal = p; pedal.motorcycle = false;
    Sample(input, pedal); assert(!input.supported[0]);
    s_fPhHit[0] = false; Sample(input, p);
    assert(!input.supported[0] && input.supported[2]); s_fPhHit[0] = true;
    s_fWheelGnd[0] = false; Sample(input, p);
    assert(!input.supported[0] && input.supported[2]); s_fWheelGnd[0] = true;
    s_fWheelSupport[0] = 0; Sample(input, p); assert(!input.supported[0]); s_fWheelSupport[0] = 1;
    for (float load : {0.0f, -1.0f, std::numeric_limits<float>::quiet_NaN()}) {
        s_hkSuspN[0] = load; Sample(input, p);
        assert(!input.supported[0] && input.supported[2]);
    }
    s_hkSuspN[0] = 736;
    s_hkRollover.active = false;
    Sample(input, p); assert(input.supported[0] && input.supported[2]);
    Sample(input, car); assert(input.supported[0] && input.supported[1] && input.supported[2] && input.supported[3]);
    s_hkRollover.active = true;
    for (int hz : {30, 60, 144}) {
        for (bool spin : {false, true}) {
            State old = Replay(p, hz, true, spin), fixed = Replay(p, hz, false, spin);
            std::printf("%d Hz %s: old/fixed energy %.2f/%.2f yaw %.3f/%.3f\n",
                hz, spin ? "spin" : "slide", Energy(old,p), Energy(fixed,p), old.yawRate, fixed.yawRate);
            assert(Energy(fixed,p) < Energy(old,p) * .7f);
            assert(std::fabs(fixed.yawRate) < std::fabs(old.yawRate));
            assert(fixed.sumLoad > 0 && old.sumLoad == 0);
        }
    }
    puts("motorcycle recovery: physical contact, isolation and slide/spin energy checks passed");
}
'''
with tempfile.TemporaryDirectory() as temporary:
    cpp = Path(temporary) / "recovery.cpp"
    binary = Path(temporary) / "recovery"
    cpp.write_text(prefix + suffix)
    subprocess.run(["g++", "-std=c++17", "-O2", "-fsanitize=undefined",
                    "-fno-sanitize-recover=undefined", "-I", str(root), str(cpp),
                    "-o", str(binary)], check=True)
    subprocess.run([str(binary)], cwd=root, check=True)
