#!/usr/bin/env python3
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
adapter = (ROOT / 'tests/BicycleGroundFitAdapter.inl').read_text().split('//PRODUCTION')[0]
adapter = '#include <cstdarg>\n#include <string>\n#include <vector>\n' + adapter
adapter = adapter.replace('uint32_t filterInfo, refID;',
                          'uint32_t filterInfo, refID; float dt = 1.0f / 60;')
adapter = adapter.replace('struct Motion {', '''struct Motion {
        float horizontalSpeed = 3, verticalSpeed = 0, sinHeading = 1, cosHeading = 0;''')
adapter = adapter.replace('namespace Drivables {', '''namespace Drivables {
    uint32_t frameNumber = 1;
    uint32_t DrivablesFrame() { return frameNumber; }
    struct GroundContactTrace {
        NiVector3 normal = {-0.6f, 0, 0.8f};
        uint32_t ownerRefID = 123, ownerBaseID = 456, layer = 1;
    };
    namespace SceneQueries {
        struct Counters { uint32_t rays = 0; } counters;
        uint32_t rejects = 0;
        Counters Stats() { return counters; }
        uint32_t RejectCount() { return rejects; }
        void RestoreTelemetry(Counters before, uint32_t rejected) { counters = before; rejects = rejected; }
    }
    std::vector<std::string> messages;
''', 1)
adapter = adapter.replace('TESObjectREFR*, TESObjectREFR*, void*)',
                          'TESObjectREFR*, TESObjectREFR*, GroundContactTrace*)')
adapter = adapter.replace('++queries;', '++queries; ++SceneQueries::counters.rays;')
adapter = adapter.replace('void Log(const char*, ...) {}', '''void Log(const char* format, ...) {
        char text[2048];
        va_list args;
        va_start(args, format);
        std::vsnprintf(text, sizeof(text), format, args);
        va_end(args);
        messages.emplace_back(text);
    }''')

def production(name):
    return re.sub(r'^#include.*$', '', (ROOT / name).read_text(), flags=re.MULTILINE)

code = adapter + production('drivables/BicycleGroundFit.cpp')
code += '''namespace Drivables::BicycleRenderDiagnostics {
    struct Fit { uint32_t status = 0; float pitch = 0, lift = 0; bool solved = false, applied = false; };
    Fit captured;
    void Capture(const WheelClearance::Scene&, const SuspensionWheelVisualFrame&,
                 const float*, const Fit& fit, bool) { captured = fit; }
}\n'''
code += production('drivables/BicycleGroundDiagnostics.cpp')
code += r'''
int main() {
    using namespace Drivables;
    Config config;
    Form form;
    TESObjectREFR vehicle{&form};
    NiAVObject root, front, rear;
    lean.m_parent = &root;
    front.m_transformWorld.translate = {43.029f, 0, 24.5f};
    rear.m_transformWorld.translate = {-43.029f, 0, 24.5f};
    WheelClearance::Scene scene{&vehicle, nullptr, (uint8_t*)&root, 0, 42};
    WheelClearance::Motion motion;
    SuspensionWheelVisualFrame wheels;
    wheels.node[0] = (uint8_t*)&front;
    wheels.node[2] = (uint8_t*)&rear;
    wheels.hit[0] = wheels.hit[2] = true;
    wheels.support[0] = wheels.support[2] = 1;
    float radius[6] = {24.5f,24.5f,24.5f,24.5f,24.5f,24.5f};
    config.bicycleGroundFit = false;
    { BicycleGroundDiagnostics::Trace trace(config, scene, motion, wheels, radius); }
    assert(queries == 0 && messages.empty());
    config.bicycleGroundFit = true;
    s_cur = &ai;
    { BicycleGroundDiagnostics::Trace trace(config, scene, motion, wheels, radius); }
    assert(queries == 0 && messages.empty());
    s_cur = &s_playerSession;
    WheelClearance::State state;
    uint32_t physicsRays;
    BicycleGroundFit::Fit solved;
    {
        BicycleGroundDiagnostics::Trace trace(config, scene, motion, wheels, radius);
        assert(BicyclePresentation::Correct(state, config, scene, motion, wheels, radius, &trace.result));
        assert(trace.result.fit.after[0] > 0);
        solved = trace.result.fit;
        physicsRays = SceneQueries::counters.rays;
        //the scene stub deliberately leaves the tyre behind despite the solver's predicted lift
    }
    assert(SceneQueries::counters.rays == physicsRays);
    assert(queries - int(physicsRays) <= 80);
    //the render trace is handed the fit this update solved and applied
    const auto& handed = BicycleRenderDiagnostics::captured;
    assert(handed.solved && handed.applied && handed.status == uint32_t(solved.status)
        && handed.pitch == solved.pitch && handed.lift == solved.lift);
    bool measuredBuried = false, slope = false;
    for (auto& line : messages) {
        measuredBuried |= line.find("measured 1 clearance -6.0000") != std::string::npos;
        slope |= line.find("slope 36.870") != std::string::npos;
    }
    assert(measuredBuried && slope);
    auto local = front.m_transformLocal;
    auto world = front.m_transformWorld;
    int probes = queries, writes = updates;
    for (int i = 0; i < 5; ++i) {
        ++frameNumber;
        BicycleGroundDiagnostics::Trace trace(config, scene, motion, wheels, radius);
        trace.result.solved = true;
        trace.result.fit.status = Fit::Status::Gap;
    }
    assert(queries == probes && updates == writes);
    assert(handed.solved && !handed.applied && handed.status == uint32_t(Fit::Status::Gap));
    ++frameNumber;
    scene.dt = 0.1f;
    {
        BicycleGroundDiagnostics::Trace trace(config, scene, motion, wheels, radius);
        trace.result.stage = "support";
        trace.result.wheel = 0;
    }
    bool counted = false;
    for (auto& line : messages) counted |= line.find("updates/fallback/unsolved 6/6/1") != std::string::npos
        && line.find("status 0/0/5/0/0/0/0/0/0") != std::string::npos;
    assert(counted && queries - probes <= 80);
    assert(!std::memcmp(&local, &front.m_transformLocal, sizeof(local)));
    assert(!std::memcmp(&world, &front.m_transformWorld, sizeof(world)));
    missing = true;
    ++frameNumber;
    {
        BicycleGroundDiagnostics::Trace trace(config, scene, motion, wheels, radius);
    }
    bool missed = false;
    for (auto& line : messages) missed |= line.find("measured 0 clearance 999.0000") != std::string::npos;
    assert(missed && SceneQueries::counters.rays == physicsRays);
    puts("PASS bicycle diagnostics: actual-vs-predicted clearance, slope, all-update rejection counts, cadence, 80-ray bound, profile isolation, no pose mutation, query telemetry preserved, fit handed to the render trace");
}
'''
with tempfile.TemporaryDirectory(prefix='bicycle-diagnostics-') as temp:
    source = Path(temp) / 'diagnostics.cpp'
    source.write_text(code)
    for name, flags in [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = Path(temp) / name
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', *flags,
                        '-I', str(ROOT), str(source), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
