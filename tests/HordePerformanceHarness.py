"""Replay wall-clock timing through the production horde frame recorder."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
windows = r'''
#pragma once
#include <cstdint>
#include <shared_mutex>
struct LARGE_INTEGER { int64_t QuadPart; };
struct SRWLOCK { std::shared_mutex lock; };
#define SRWLOCK_INIT {}
inline void AcquireSRWLockExclusive(SRWLOCK* p) { p->lock.lock(); }
inline void ReleaseSRWLockExclusive(SRWLOCK* p) { p->lock.unlock(); }
inline void AcquireSRWLockShared(SRWLOCK* p) { p->lock.lock_shared(); }
inline void ReleaseSRWLockShared(SRWLOCK* p) { p->lock.unlock_shared(); }
extern int64_t now;
extern thread_local constinit uint32_t threadID;
extern thread_local constinit int64_t workerNow;
inline uint32_t GetCurrentThreadId() { return threadID; }
inline bool QueryPerformanceFrequency(LARGE_INTEGER* p) { p->QuadPart = 1000000; return true; }
inline bool QueryPerformanceCounter(LARGE_INTEGER* p) { p->QuadPart = workerNow ? workerNow : now; return true; }
'''
fixture = r'''
#include "drivables/HordePerformance.h"
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <vector>
#include <thread>
#include <atomic>
int64_t now = 1000000;
thread_local constinit uint32_t threadID = 1;
thread_local constinit int64_t workerNow = 0;
static std::vector<std::string> logs;
static std::vector<std::string> peaks;
void Log(const char* format, ...) {
    char buffer[1024];
    va_list args; va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    if (std::string(buffer).starts_with("horde peak frame:")) peaks.emplace_back(buffer);
    else logs.emplace_back(buffer);
}
namespace Perf = Drivables::HordePerformance;
static void Tick(int64_t interval = 20000) {
    int64_t start = now;
    { Perf::Frame frame(true); now += 1200; }
    now = start + interval;
}
int main() {
    Perf::Reset();
    for (unsigned i = 0; i < 251; ++i) Tick();
    assert(logs.size() == 1);
    assert(logs[0].find("frames 250 interval avg 20.00") != std::string::npos);
    assert(logs[0].find("p99-upper 20.10 max 20.00") != std::string::npos);
    assert(logs[0].find("250/250/0/0 director avg 1.200 max 1.200") != std::string::npos);
    Perf::Reset(); logs.clear();
    for (unsigned i = 0; i < 100; ++i) Tick();
    Perf::Pause(); now += 60000000;
    for (unsigned i = 0; i < 152; ++i) Tick();
    assert(logs.size() == 1 && logs[0].find("max 20.00") != std::string::npos);
    Perf::Reset(); logs.clear();
    Tick();
    { Perf::Frame frame(false); now += 60000000; }
    for (unsigned i = 0; i < 251; ++i) Tick();
    assert(logs.size() == 1 && logs[0].find("max 20.00") != std::string::npos);
    Perf::Reset(); logs.clear();
    { Perf::Frame frame(true); now += 9000000; Perf::Reset(); }
    for (unsigned i = 0; i < 251; ++i) Tick();
    assert(logs.size() == 1 && logs[0].find("director avg 1.200 max 1.200") != std::string::npos);
    //a watched stretch is traced with no horde run on, and stops being traced when the watch ends
    Perf::Reset(); logs.clear();
    Perf::Watch(true);
    assert(logs.size() == 1 && logs[0].starts_with("frame trace: a race is on")); logs.clear();
    for (unsigned i = 0; i < 251; ++i) { int64_t start = now; { Perf::Frame frame(false); now += 1200; } now = start + 20000; }
    assert(logs.size() == 1 && logs[0].find("frames 250 interval avg 20.00") != std::string::npos);
    Perf::Watch(true); assert(logs.size() == 1);
    Perf::Watch(false); assert(logs.size() == 2 && logs[1] == "frame trace: off"); logs.clear();
    for (unsigned i = 0; i < 251; ++i) { int64_t start = now; { Perf::Frame frame(false); now += 1200; } now = start + 20000; }
    assert(logs.empty());
    Perf::Reset(); logs.clear();
    Tick(100000);
    for (unsigned i = 0; i < 50; ++i) Tick(100000);
    assert(logs.size() == 1 && logs[0].find("p99-upper 100.00 max 100.00") != std::string::npos);
    assert(logs[0].find("50/50/50/50") != std::string::npos);
    Perf::Reset(); logs.clear();
    Tick();
    {
        Perf::Scope outer(Perf::Section::Physics);
        now += 100;
        { Perf::Scope nested(Perf::Section::Physics); now += 300; }
        now += 100;
        std::thread worker([] { threadID = 2; Perf::Scope ignored(Perf::Section::Scene); });
        worker.join();
    }
    { Perf::Scope other(Perf::Section::Render); now += 2500; }
    for (unsigned i = 0; i < 251; ++i) Tick();
    assert(logs.size() == 3);
    assert(logs[1] == "horde stage: physics calls 1 wall avg 0.500 max 0.500 ms");
    assert(logs[2] == "horde stage: render calls 1 wall avg 2.500 max 2.500 ms");
    Perf::Reset(); logs.clear();
    Tick();
    {
        Perf::Scope scope(Perf::Section::Physics);
        Perf::Reset();
        Tick();
        { Perf::Scope nested(Perf::Section::Physics); now += 1000; }
    }
    { Perf::Scope scope(Perf::Section::Physics); now += 200; }
    for (unsigned i = 0; i < 251; ++i) Tick();
    assert(logs.size() == 2);
    assert(logs[1] == "horde stage: physics calls 1 wall avg 0.200 max 0.200 ms");
    Perf::Reset(); logs.clear();
    Tick();
    { Perf::Scope scope(Perf::Section::Physics); Perf::Pause(); now += 9000000; }
    { Perf::Scope scope(Perf::Section::Physics); now += 9000000; }
    for (unsigned i = 0; i < 251; ++i) Tick();
    assert(logs.size() == 1);
    Perf::Reset(); logs.clear();
    Tick();
    { Perf::Scope scope(Perf::Section::Plugin); for (unsigned i = 0; i < 251; ++i) Tick(); }
    for (unsigned i = 0; i < 251; ++i) Tick();
    assert(logs.size() == 2);
    for (const auto& line : logs) assert(line.find("horde stage:") == std::string::npos);
    Perf::Reset(); logs.clear(); peaks.clear();
    Tick();
    std::vector<std::thread> workers;
    for (unsigned i = 0; i < 4; ++i) workers.emplace_back([i] {
        threadID = i + 2; workerNow = 1000000;
        for (unsigned j = 0; j < 1000; ++j) {
            Perf::Scope outer(Perf::Section::Physics);
            { Perf::Scope nested(Perf::Section::Physics); workerNow += 1000; }
        }
    });
    for (auto& worker : workers) worker.join();
    for (unsigned i = 0; i < 251; ++i) Tick();
    assert(logs.size() == 2);
    assert(logs[1] == "horde stage: physics calls 4000 wall avg 1.000 max 1.000 ms");
    for (bool pause : {false, true}) {
        Perf::Reset(); logs.clear(); Tick();
        std::atomic<bool> entered{false}, finish{false};
        std::thread worker([&] {
            threadID = 2; workerNow = 1000000;
            Perf::Scope scope(Perf::Section::Physics);
            entered.store(true);
            while (!finish.load()) std::this_thread::yield();
            workerNow += 9000000;
        });
        while (!entered.load()) std::this_thread::yield();
        if (pause) Perf::Pause(); else Perf::Reset();
        Tick(); finish.store(true); worker.join();
        for (unsigned i = 0; i < 251; ++i) Tick();
        assert(logs.size() == 1);
    }
    Perf::Reset(); logs.clear(); Tick();
    {
        Perf::Scope span(Perf::Section::Physics);
        for (unsigned i = 0; i < 251; ++i) Tick();
    }
    for (unsigned i = 0; i < 251; ++i) Tick();
    assert(logs.size() == 2);
    for (const auto& line : logs) assert(line.find("horde stage:") == std::string::npos);
    Perf::Reset(); logs.clear(); peaks.clear();
    { Perf::Frame frame(true); }
    { Perf::Scope scene(Perf::Section::Scene); now += 30000; }
    { Perf::Scope wait(Perf::Section::WorkerWait); now += 4000; }
    now += 6000;
    for (unsigned i = 0; i < 251; ++i) Tick();
    assert(peaks.size() == 1);
    assert(peaks[0].find("interval 40.000") != std::string::npos);
    assert(peaks[0].find("scene-effects 30.000 actor-post 0.000 worker-wait 4.000") != std::string::npos);
    for (unsigned i = 0; i < 251; ++i) Tick();
    assert(peaks.size() == 2);
    assert(peaks[1].find("scene-effects 0.000 actor-post 0.000 worker-wait 0.000") != std::string::npos);
    puts("horde worker timing: contended physics, nesting, pause/reset/window invalidation and matching peak-frame stages passed");
    puts("horde frame timing: thresholds, percentiles, long hitches, pause gaps and reset during update passed");
}
'''
with tempfile.TemporaryDirectory(prefix="horde-performance-") as directory:
    path = Path(directory)
    (path / "windows.h").write_text(windows)
    (path / "test.cpp").write_text(fixture)
    exe = path / "test"
    subprocess.run(["g++", "-std=c++20", "-O2", "-Wall", "-Wextra", "-Werror",
                    "-pthread", "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer", "-no-pie",
                    "-I", str(path), "-I", str(root), str(path / "test.cpp"),
                    str(root / "drivables/HordePerformance.cpp"), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
