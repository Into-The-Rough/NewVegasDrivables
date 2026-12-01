"""Exercise the production pose loader against counted engine cache and Ni ownership."""
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/HordeImpostors.cpp").read_text()


def function(name):
    match = re.search(r"(?m)^\t(?:static )?[^\n]+\b" + name + r"\([^;\n]*\)\s*\n\t\{", source)
    assert match, name
    opening = source.index("{", match.start())
    depth, end = 1, opening + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[match.start():end] + "\n"


names = ("kPoses", "kLevelSuffix", "kGaitNames", "kAttackGait", "kLoadBatch",
         "kLoadBudgetMicros", "s_templates", "s_poseData", "s_loaded", "s_loading",
         "s_loadCursor", "s_loadMicros", "s_squashed", "s_updating", "s_tickRate",
         "kSpritePath", "kElementPath", "kBatchPaths", "kBatchCount", "s_batchTemplates", "s_batchCursor")
state = "\n".join(line for line in source.splitlines() if any(
    re.match(r"\s*(?:static|constexpr)\s+.*\b" + name + r"(?:\b|\[).* = ", line)
    for name in names))
fixture = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <vector>
#include "drivables/HordeImpostors.h"
using UInt8 = uint8_t;
#define __thiscall
struct LARGE_INTEGER { int64_t QuadPart = 0; };
static int64_t ticks = 1000, loadCost = 1200;
static bool timerWorks = true, loaderPresent = true;
static unsigned liveObjects = 0, loadCalls = 0, unloadCalls = 0;
static std::function<void()> onLoad, onUnload, onDestroy;
static std::string failedPath, badShapePath;
static std::vector<std::string> requested;
static bool QueryPerformanceCounter(LARGE_INTEGER* value) {
    if (!timerWorks) return false;
    value->QuadPart = ticks;
    return true;
}
static bool QueryPerformanceFrequency(LARGE_INTEGER* value) {
    if (!timerWorks) return false;
    value->QuadPart = 1000000;
    return true;
}
struct NiRefObject {
    unsigned refs = 1;
    NiRefObject() { ++liveObjects; }
    virtual ~NiRefObject() { --liveObjects; }
};
static void AddRef(NiRefObject* object) { assert(object && object->refs); ++object->refs; }
static void ReleaseRef(NiRefObject* object) {
    assert(object && object->refs);
    if (!--object->refs) delete object;
}
struct NiGeometryData : NiRefObject { unsigned numVertices = 4427; };
struct NiGeometry { NiGeometryData* geometryData = nullptr; };
struct NiAVObject : NiRefObject {
    NiGeometry shape;
    explicit NiAVObject(bool valid) { if (valid) shape.geometryData = new NiGeometryData; }
    ~NiAVObject() { if (shape.geometryData) ReleaseRef(shape.geometryData); }
};
using NiNode = NiAVObject;
struct CachedModel { NiAVObject* root; unsigned holds; };
static std::map<std::string, CachedModel> cache;
static NiGeometry* FirstShape(NiAVObject* object) { return object ? &object->shape : nullptr; }
struct ModelLoader {
    NiAVObject* LoadModel(const char* path, unsigned base, bool bit0, bool bit5, bool dontIncrement) {
        assert(base == 0 && bit0 && !bit5 && !dontIncrement);
        ++loadCalls;
        requested.emplace_back(path);
        auto [entry, added] = cache.emplace(path, CachedModel{});
        if (added && path != failedPath) entry->second.root = new NiAVObject(path != badShapePath);
        ++entry->second.holds;
        NiAVObject* result = entry->second.root;
        ticks += loadCost;
        if (onLoad) { auto callback = onLoad; onLoad = {}; callback(); }
        return result;
    }
} loader;
static ModelLoader* Loader() { return loaderPresent ? &loader : nullptr; }
static void EngineUnload(ModelLoader* self, const char* path, UInt8 remove, int amount) {
    assert(self == &loader && remove == 1 && amount == 1);
    ++unloadCalls;
    auto entry = cache.find(path);
    if (entry != cache.end()) {
        assert(entry->second.holds);
        if (!--entry->second.holds) {
            NiAVObject* object = entry->second.root;
            cache.erase(entry);
            if (object) ReleaseRef(object);
        }
    }
    if (onUnload) { auto callback = onUnload; onUnload = {}; callback(); }
}
static uintptr_t kUnloadFile = reinterpret_cast<uintptr_t>(&EngineUnload);
static void Log(const char*, ...) {}
static NiNode* s_root = nullptr;
static unsigned s_respawnCursor = 0, s_deferredSteers = 0, s_contactCount = 0;
static unsigned s_promoted = 0, s_demoted = 0, s_culled = 0;
static bool s_elementsReady = false;
static std::vector<int> s_impostors;
struct Batch { void Clear() {} } s_sprites, s_elements;
static void Detach();
static void Destroy(int&) {
    if (onDestroy) { auto callback = onDestroy; onDestroy = {}; callback(); }
}
static void Clear(bool keepPoses = false);
'''
tests = r'''
static std::string Path(unsigned level, unsigned gait, unsigned pose) {
    char path[96];
    snprintf(path, sizeof path, "meshes\\drivables\\horde\\ghoul_%s%s_%u.nif",
             kGaitNames[gait], kLevelSuffix[level], pose);
    return path;
}
static void Fresh() {
    onLoad = onUnload = onDestroy = {};
    Clear();
    assert(cache.empty() && !liveObjects);
    assert(!s_loading && !s_clearing && !s_discardPoses);
    assert(!s_loaded && !s_loadFailed && !s_loadCursor && !s_batchCursor);
    ticks = 1000; loadCost = 1200;
    timerWorks = loaderPresent = true;
    s_tickRate = {};
    failedPath.clear(); badShapePath.clear(); requested.clear();
    loadCalls = unloadCalls = 0;
}
static unsigned Finish() {
    unsigned frames = 0;
    do { assert(++frames < 1000); } while (!Prepare());
    return frames;
}
int main() {
    constexpr unsigned totalFiles = kLevels * kGaits * kPoses + kBatchCount;
    Fresh();
    assert(!Prepare() && loadCalls == 2 && !s_loaded);
    assert(Finish() == 95 + kBatchCount && loadCalls == totalFiles && s_loaded && s_attackReady);
    assert(s_loadBatches == 96 && s_loadPeakMicros == 2400 && s_loadMicros == 230400);
    unsigned index = 0;
    for (unsigned level = 0; level < kLevels; ++level) for (unsigned gait = 0; gait < kGaits; ++gait)
        for (unsigned pose = 0; pose < kPoses; ++pose) {
            assert(requested[index++] == Path(level, gait, pose));
            assert(s_templates[level][gait][pose]->refs == 2);
            assert(s_poseData[level][gait][pose]->refs == 2);
        }
    for (unsigned batch = 0; batch < kBatchCount; ++batch) {
        assert(requested[index++] == kBatchPaths[batch]);
        assert(s_batchTemplates[batch]->refs == 2);
    }
    auto* saved = s_templates[0][0][0];
    Clear(true);
    assert(s_loaded && !unloadCalls && s_templates[0][0][0] == saved);
    assert(Prepare() && loadCalls == totalFiles);
    Clear();
    assert(unloadCalls == totalFiles && cache.empty() && !liveObjects);

    Fresh();loadCost = 0;
    assert(!Prepare() && loadCalls == kLoadBatch);
    Clear(true);assert(s_loadCursor == kLoadBatch);
    Finish();assert(loadCalls == totalFiles);
    Fresh();timerWorks = false;
    assert(!Prepare() && loadCalls == kLoadBatch);
    Finish();assert(loadCalls == totalFiles);
    Fresh();loadCost = 10000;
    assert(!Prepare() && loadCalls == 1 && s_loadPeakMicros == 10000);
    Fresh();loaderPresent = false;
    assert(!Prepare() && !loadCalls);loaderPresent = true;
    assert(!Prepare() && loadCalls == 2);

    Fresh();failedPath = Path(0, 0, 5);
    Finish();assert(s_loadFailed && !s_loaded && loadCalls == 6);
    assert(Prepare() && loadCalls == 6);
    Clear();assert(cache.empty() && !liveObjects && unloadCalls == 6);
    Fresh();badShapePath = Path(0, 1, 7);
    Finish();assert(s_loadFailed && !s_loaded && loadCalls == 40);
    Clear();assert(cache.empty() && !liveObjects && unloadCalls == 40);
    Fresh();failedPath = Path(0, kAttackGait, 5);
    Finish();assert(s_loaded && !s_attackReady && loadCalls == 166 + kBatchCount);
    assert(!s_templates[0][kAttackGait][5] && s_templates[1][kAttackGait][31]);
    Clear();assert(cache.empty() && !liveObjects && unloadCalls == 166 + kBatchCount);

    Fresh();loadCost = 0;
    while (!s_loaded) assert(!Prepare());
    assert(loadCalls == totalFiles - kBatchCount && !s_batchCursor);
    for (unsigned batch = 0; batch < kBatchCount; ++batch) {
        unsigned before = loadCalls;
        assert(Prepare() == (batch + 1 == kBatchCount));
        assert(loadCalls == before + 1 && s_batchCursor == batch + 1);
    }
    Fresh();failedPath = kSpritePath;
    Finish();assert(s_loaded && s_batchCursor == kBatchCount && !s_batchTemplates[0] && s_batchTemplates[1]);
    Clear();assert(cache.empty() && !liveObjects && loadCalls == unloadCalls);
    Fresh();loadCost = 0;
    while (!s_loaded) assert(!Prepare());
    onLoad = [](){ assert(!Prepare() && s_loading); Clear(); };
    assert(!Prepare() && !s_batchCursor && !s_loaded && cache.empty() && !liveObjects);
    assert(loadCalls == unloadCalls && !s_loading);

    Fresh();assert(!Prepare());
    onLoad = [](){ assert(!Prepare() && s_loading); Clear(); };
    assert(!Prepare() && !s_loaded && !s_loadCursor && cache.empty() && !liveObjects);
    assert(!s_loading && loadCalls == unloadCalls);
    Finish();assert(s_loaded);
    onUnload = [](){ assert(!Prepare() && s_clearing); Clear(); };
    Clear();assert(cache.empty() && !liveObjects && !s_clearing);
    Fresh();Finish();s_impostors.push_back(1);
    onDestroy = [](){ Clear(); assert(!Prepare()); };
    Clear(true);assert(!s_loaded && !liveObjects && cache.empty());

    Fresh();
    const auto path = Path(0, 0, 0);
    auto* external = loader.LoadModel(path.c_str(), 0, true, false, false);
    AddRef(external);
    Finish();Clear();
    assert(cache.size() == 1 && cache.at(path).holds == 1 && external->refs == 2);
    ReleaseRef(external);EngineUnload(&loader, path.c_str(), 1, 1);
    Fresh();
    Finish();
    auto* attached = loader.LoadModel(kSpritePath, 0, true, false, false);
    AddRef(attached);
    assert(cache.at(kSpritePath).holds == 2);
    Clear();
    assert(cache.size() == 1 && cache.at(kSpritePath).holds == 1 && attached->refs == 2);
    ReleaseRef(attached);EngineUnload(&loader, kSpritePath, 1, 1);
    Fresh();
    puts("horde poses: bounded loading, full pose set, cache holds, partial failure, cancellation, reentry and preservation passed");
}
'''
body = "static void Detach() { s_attached = false; }\n"
body += "\n".join(function(name) for name in ("Unload", "Micros", "Load", "Prepare", "Clear"))
with tempfile.TemporaryDirectory(prefix="horde-pose-loading-") as directory:
    path = Path(directory)
    (path / "test.cpp").write_text(fixture + state + body + tests)
    executable = path / "test"
    subprocess.run(["g++", "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror",
                    "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie",
                    "-I", str(root), str(path / "test.cpp"), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
